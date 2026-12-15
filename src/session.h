#include "cryo_disk.h"
#include "cryo_age.h"
#include "overlay.h"
#include <math.h>
static wchar_t storage[MAX_PATH],saves[MAX_PATH];
static uint64_t owner;
static int active_slot;
static DiskCat ledger[2048];
static int stored;
#include "snapshot.h"

/* Persistent display-name cache, keyed by cat id and refreshed from the single
 * per-cycle copy of the save file; ids keep their last known name across
 * cycles so the list never flickers back to placeholders. */
static CatRow cache[2048];
static int cached;
static int cache_index(int64_t id){
    for(int i=0;i<cached;i++)if(cache[i].id==id)return i;
    return -1;
}

static int owns_file(const wchar_t *path){
    typedef LONG (NTAPI *Query)(HANDLE,void*,void*,ULONG,int);
    Query query=(Query)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationFile");
    if(!query)return 0;
    HANDLE h=CreateFileW(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    if(h==INVALID_HANDLE_VALUE)return 0;
    ULONG_PTR info[128]={0},io[2]={0};
    LONG status=query(h,io,info,sizeof info,47);CloseHandle(h);
    if(status!=0 || info[0]>=128)return 0;
    for(unsigned i=1;i<=info[0];i++)if(info[i]==GetCurrentProcessId())return 1;
    return 0;
}

/* Detect the live identity from the OS file owner of the campaign saves, for
 * every Steam account directory and every slot number — no account or slot
 * whitelist. Returns the Steam id and the slot of the one campaign file the
 * game currently holds open; ambiguous or absent handles yield 0/-1, which
 * parks the session instead of guessing. */
static uint64_t live_owner(int *slot_out){
    wchar_t mask[512],path[512];WIN32_FIND_DATAW data;
    swprintf(mask,512,L"%ls\\*",saves);
    HANDLE f=FindFirstFileW(mask,&data);if(f==INVALID_HANDLE_VALUE)return 0;
    uint64_t found=0;int found_slot=-1,ambiguous=0;
    do{
        if(!(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)||wcslen(data.cFileName)!=17||wcsspn(data.cFileName,L"0123456789")!=17)continue;
        WIN32_FIND_DATAW entry;
        swprintf(path,512,L"%ls\\%ls\\saves\\steamcampaign??.sav",saves,data.cFileName);
        HANDLE list=FindFirstFileW(path,&entry);if(list==INVALID_HANDLE_VALUE)continue;
        do{
            int slot=0;wchar_t exact[40];
            if(swscanf(entry.cFileName,L"steamcampaign%2d.sav",&slot)!=1||slot<1||slot>99)continue;
            swprintf(exact,40,L"steamcampaign%02d.sav",slot);
            if(wcscmp(entry.cFileName,exact))continue;
            swprintf(path,512,L"%ls\\%ls\\saves\\%ls",saves,data.cFileName,exact);
            if(!owns_file(path))continue;
            if(found){ambiguous=1;break;}
            found=wcstoull(data.cFileName,0,10);found_slot=slot;
        }while(FindNextFileW(list,&entry));
        FindClose(list);
        if(ambiguous){found=0;found_slot=-1;break;}
    }while(FindNextFileW(f,&data));
    FindClose(f);
    if(slot_out)*slot_out=found_slot;
    return found;
}

static int init_paths(void){
    DWORD n=GetEnvironmentVariableW(L"APPDATA",saves,MAX_PATH);
    if(!n||n>=MAX_PATH-32)return 0;
    wcscat(saves,L"\\Glaiel Games\\Mewgenics");
    n=GetModuleFileNameW(NULL,storage,MAX_PATH);if(!n||n>=MAX_PATH-32)return 0;
    wchar_t *end=wcsrchr(storage,L'\\');if(!end)return 0;
    wcscpy(end,L"\\Mewtator");
    if(!CreateDirectoryW(storage,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    wcscat(storage,L"\\CatStorage");return CreateDirectoryW(storage,NULL)||GetLastError()==ERROR_ALREADY_EXISTS;
}
static int index_of(int64_t id){for(int i=0;i<stored;i++)if(ledger[i].id==id)return i;return -1;}
static int reload_ledger(void){
    if(!disk_load(storage,owner,active_slot,ledger,&stored))return 0;
    for(int i=0;i<stored;i++)if(ledger[i].id<=0||!isfinite(ledger[i].x)||!isfinite(ledger[i].y)||!isfinite(ledger[i].w))return 0;
    return 1;
}
static int persist(int n){return disk_save(storage,owner,active_slot,ledger,n);}
static void publish_cat(int64_t id,int frozen,int locked){
    if(row_count>=2048)return;
    CatRow *r=published+row_count++;
    memset(r,0,sizeof *r);r->day=-1;r->id=id;r->frozen=frozen;r->locked=locked;r->name[0]=0;
    int ci=cache_index(id);
    if(ci>=0&&cache[ci].name[0]){*r=cache[ci];r->locked=locked;r->frozen=frozen;}
    else swprintf(r->name,80,L"猫咪 #%lld",(long long)id);
}
/* Refresh the name cache in place from rows that just received fresh names. */
static void cache_names(const CatRow *rows,int n){
    for(int i=0;i<n;i++){
        if(!rows[i].name[0])continue;
        int ci=cache_index(rows[i].id);
        if(ci>=0){cache[ci]=rows[i];continue;}
        if(cached>=2048)continue;
        cache[cached]=rows[i];
        cached++;
    }
}
static void slot_notice(void){
    swprintf(notice,160,L"%02d号档",(unsigned)active_slot);
}
/* Build 25143593: verify the runtime record, not the room pointer.
 * Membership alone includes unclaimed strays. Do not persist unknown ids. */
static int owned_record(uintptr_t data,int64_t id,int in_room,int saved_room){
    if(id<=0||!data||!readable(data,0xc50))return 0;
    uint64_t flags=rdu(data+0xbf8);
    return (int64_t)rdu(data+0xc48)==id && rdu(data+0xc40)==UINT64_MAX &&
           !(flags&0x4000) && ((flags&1)!=0 || (in_room && saved_room));
}
static int owned_cat(uintptr_t director,int64_t id,uintptr_t hc){
    if(!director||!hc||!rdb(hc+HC_EXISTS)||rdb(hc+HC_DEPARTED))return 0;
    return owned_record(cryo_age_find_catdata(director,id),id,rd(hc+HC_LOCATION)!=0,roster_has(indoor_ids,indoor_count,id));
}
static uintptr_t entity_index[2048];
#include "batch.h"
static int refresh_rows(uintptr_t scene){
    CompList cl;row_count=0;
    if(!scene_components(scene,&cl))return 0;
    static FILETIME stamp;
    static int64_t roster[2048];static int nr=-1;
    wchar_t tmp[MAX_PATH],path[512];void *db=NULL;
    swprintf(path,512,L"%ls\\%llu\\saves\\steamcampaign%02d.sav",saves,(unsigned long long)owner,active_slot);
    WIN32_FILE_ATTRIBUTE_DATA attr;
    if(!GetFileAttributesExW(path,GetFileExInfoStandard,&attr))return 0;
    if(!cached||job.n||nr<0||CompareFileTime(&stamp,&attr.ftLastWriteTime)){
        db=snapshot_open_copy(tmp,MAX_PATH);if(!db)return 0;
        nr=-1;void *st=query_one(db,"SELECT data FROM files WHERE key='house_state'");
        if(st){nr=roster_build(sql_data(st,0),sql_size(st,0),roster,2048);sql_finish(st);}
        if(nr<0){snapshot_close_copy(db,tmp);return 0;}
        stamp=attr.ftLastWriteTime;
    }
    int ok=1;
    memset(entity_index,0,sizeof entity_index);
    for(int i=0;i<stored;i++){publish_cat(ledger[i].id,1,0);published[i].day=date_of(ledger[i].id);}
    for(unsigned i=0;i<cl.size;i++){
        uintptr_t c=((uintptr_t*)cl.data)[i];
        if(!c||!is_type(c,".?AVHouseCat@glaiel@@"))continue;
        int64_t id=(int64_t)rdu(c+HC_ID);
        int slot=index_of(id);
        if(!rdb(c+HC_EXISTS)){if(slot>=0)entity_index[slot]=c;continue;}
        if(slot>=0){ok=0;break;}
        if(rdb(c+HC_DEPARTED))continue;  // donated/departed: gone, not freezable
        if(!owned_cat(rd(g_base+RVA_DIRECTOR),id,c))continue;
        if(row_count>=2048){ok=0;break;}
        for(int z=stored;z<row_count;z++)if(published[z].id==id)ok=0;
        if(!ok)break;
        entity_index[row_count]=c;
        publish_cat(id,0,roster_has(roster,nr,id)?0:2);
    }
    if(!ok){row_count=0;if(db)snapshot_close_copy(db,tmp);return 0;}
    if(db&&row_count){
        snapshot_read_names(db,published,row_count);
        if(job.n)for(int j=0;j<job.n;j++)if(!archive_exists(db,job.ids[j])||roster_has(roster,nr,job.ids[j])!=!!job.freeze){snapshot_close_copy(db,tmp);return 0;}
        cache_names(published,row_count);
    }
    if(db)snapshot_close_copy(db,tmp);
    return 1;
}
static void read_profile_request(void){
    int64_t id=inspect_request;inspect_request=0;
    if(!id||inspect_epoch!=epoch)return;
    int i=0;while(i<row_count&&published[i].id!=id)i++;if(i==row_count)return;
    wchar_t tmp[MAX_PATH];void *db=snapshot_open_copy(tmp,MAX_PATH);int ok=0;
    memset(&result_profile,0,sizeof result_profile);
    if(db){char q[120];snprintf(q,sizeof q,"SELECT data FROM cats WHERE key=%lld",(long long)id);
        void *st=query_one(db,q);if(st){ok=profile_decode(&result_profile,sql_data(st,0),sql_size(st,0));sql_finish(st);}
        snapshot_close_copy(db,tmp);
    }
    if(!ok)result_profile.valid=-1;inspect_result=id;
}
/* PauseMenu is a persistent scene. Its idle shell has only five components. */
static int home_blocked(uintptr_t home){
    uintptr_t root=rd(rd(g_base+RVA_DIRECTOR)+0x28),first=rd(root),end=rd(root+8);
    if(!first||end<=first||end-first>512||(end-first)%8)return 1;
    int found=0;
    for(uintptr_t p=first;p<end;p+=8){
        uintptr_t scene=rd(p);if(scene==home){found=1;continue;}
        uintptr_t text=scene+0x4b8;size_t n=rd(text+16);if(n==0||n>63)return 1;
        if(rd(text+24)>=16)text=rd(text);if(!readable(text,n))return 1;
        char name[64];memcpy(name,(void*)text,n);name[n]=0;
        if(!strcmp(name,"PauseMenu")||!strcmp(name,"Transition")||!strcmp(name,"Tutorial")){
            CompList cl;if(!scene_components(scene,&cl)||cl.size>(!strcmp(name,"Tutorial")?12:5))return 1;
        }else if(strcmp(name,"Shared")&&strcmp(name,"Base")&&strcmp(name,"ToolTip")&&strcmp(name,"PostProcess")&&strcmp(name,"DebugOverlay"))return 1;
    }
    return !found;
}
static void session_tick(uintptr_t scene){
    static int prev_open,blocked,loaded,prev_hide;static ULONGLONG next_lookup;
    ULONGLONG now=GetTickCount64();if(!TryAcquireSRWLockExclusive(&gate))return;
    int open=InterlockedCompareExchange(&panel_wanted,0,0)!=0;
    int entered=scene!=current_scene||!seen||now-seen>1200;
    static ULONGLONG check_layers;static int modal;
    int64_t selected=detail_cat(scene);
    if(entered||now>=check_layers||job.n||open!=prev_open){modal=home_blocked(scene);check_layers=now+80;}
    if(modal)selected=0;
    published_hidden=modal||drawer_busy;
    int changed=entered||(open&&!prev_open)||selected!=published_detail||published_hidden!=prev_hide;
    prev_open=open;prev_hide=published_hidden;published_detail=selected;
    if(entered){
        if(batch.live)blocked=1;
        batch.live=0;job.n=0;inspect_request=0;row_count=0;cached=0;loaded=0;epoch++;
        if(current_scene!=scene)blocked=0;
    }
    if(!batch.live && (entered||job.n||inspect_request||(!loaded&&!blocked)||(changed&&(open||selected)))){
        if(!seen&&now<next_lookup)goto end;
        int slot=-1;uint64_t who=live_owner(&slot);
        if(!who){seen=0;next_lookup=now+500;job.n=0;row_count=0;inspect_request=0;epoch++;goto end;}
        if(owner!=who||slot!=active_slot||scene!=current_scene){
            cached=0;loaded=0;blocked=0;owner=who;active_slot=slot;current_scene=scene;epoch++;job.n=0;inspect_request=0;row_count=0;slot_notice();
        }
        if(!loaded&&!blocked){loaded=load_session();if(!loaded)blocked=1;}
    }
    seen=now;
    if(blocked){job.n=0;row_count=0;wcscpy(notice,L"操作已暂停，保留恢复记录，请重进存档核对");goto end;}
    if(batch.live){
        if(modal||published_hidden)batch.stop=1;
        goto pump;
    }
    if(modal||(drawer_busy&&!selected)){job.n=0;inspect_request=0;goto end;}
    if(inspect_request&&!job.n&&inspect_epoch==epoch){read_profile_request();goto end;}
    inspect_request=0;
    if(!job.n&&(!changed||(!open&&!selected)))goto end;
    if(!loaded||!refresh_rows(scene)){
        wcscpy(notice,L"请核对存档和冷冻记录，操作已暂停");row_count=0;job.n=0;epoch++;goto end;
    }
    if(!job.n)goto end;
    if((job.detail&&(job.ids[0]!=selected||job.n!=1))||(!job.detail&&drawer_busy)||!batch_begin(scene)){
        job.n=0;wcscpy(notice,L"目标或档案已变化，请重新选择");goto end;
    }
pump:;
    int result=batch_tick(scene,now);
    if(result){
        lg("batch slot=%d freeze=%d done=%d/%d verified=%d",active_slot,job.freeze,job.done,job.n,result);
        job.n=0;batch.live=0;cached=0;epoch++;inspect_request=0;
        if(result<0){blocked=1;row_count=0;wcscpy(notice,L"保存未确认，保留恢复记录，请重新进入存档");}
        else if(!refresh_rows(scene)){row_count=0;wcscpy(notice,L"已保存，请重新打开列表");}
    }
end:ReleaseSRWLockExclusive(&gate);
}
