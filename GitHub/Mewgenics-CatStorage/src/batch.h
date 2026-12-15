/* Write-ahead recovery record: keep the before-image and every requested transform.
 * Recovery follows verified disk membership, never replays game actions. */
typedef struct {DiskCat cat;int day;} TimedCat;
typedef struct {
    uint64_t magic,steam;int slot,freeze,day,before,count;unsigned crc;
    TimedCat old[2048],plan[2048];
} CryoJournal;
static CryoJournal tx;
static struct {int live,phase,stop;uintptr_t scene,director;ULONGLONG deadline,check_at;
    uintptr_t entity[2048];uint64_t generation[2048];} batch;
static int64_t dates_id[2048];static int dates_day[2048],ndates;
static int date_of(int64_t id){for(int i=0;i<ndates;i++)if(dates_id[i]==id)return dates_day[i];return -1;}
static int journal_file(wchar_t *out){return swprintf(out,512,L"%ls\\%llu_%d.pending",storage,(unsigned long long)owner,active_slot)>0;}
static int journal_valid(void){
    if(tx.magic!=0x3148435441424343ULL||tx.steam!=owner||tx.slot!=active_slot||tx.before<0||tx.before>2048||tx.count<1||tx.count>2048||tx.day<0||(tx.freeze!=0&&tx.freeze!=1))return 0;
    unsigned crc=tx.crc;tx.crc=0;unsigned check=cryo_crc32(&tx,sizeof tx);tx.crc=crc;
    if(crc!=check)return 0;
    for(int i=0;i<tx.before+tx.count;i++){
        TimedCat *v=i<tx.before?tx.old+i:tx.plan+i-tx.before;
        if(v->cat.id<=0||!isfinite(v->cat.x)||!isfinite(v->cat.y)||!isfinite(v->cat.w)||v->day< -1)return 0;
    }
    return 1;
}
static int journal_begin(void){
    wchar_t dest[512],tmp[520];if(!journal_file(dest))return 0;
    swprintf(tmp,520,L"%ls.tmp",dest);
    HANDLE h=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);if(h==INVALID_HANDLE_VALUE)return 0;
    tx.crc=0;tx.crc=cryo_crc32(&tx,sizeof tx);DWORD wrote=0;
    int ok=WriteFile(h,&tx,sizeof tx,&wrote,NULL)&&wrote==sizeof tx&&FlushFileBuffers(h);CloseHandle(h);
    if(ok&&MoveFileExW(tmp,dest,MOVEFILE_WRITE_THROUGH))return 1;
    DeleteFileW(tmp);return 0;
}
static int journal_read(void){
    wchar_t path[512];if(!journal_file(path))return -1;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(h==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND?0:-1;
    DWORD got=0;int ok=GetFileSize(h,NULL)==sizeof tx&&ReadFile(h,&tx,sizeof tx,&got,NULL)&&got==sizeof tx;CloseHandle(h);
    return ok&&journal_valid()?1:-1;
}
static int read_roster(void *db,int64_t *ids){
    void *st=query_one(db,"SELECT data FROM files WHERE key='house_state'");if(!st)return -1;
    int n=roster_build(sql_data(st,0),sql_size(st,0),ids,2048);sql_finish(st);return n;
}
static int archive_exists(void *db,int64_t id){
    char q[100];snprintf(q,sizeof q,"SELECT length(data) FROM cats WHERE key=%lld AND length(data)>6",(long long)id);
    void *st=query_one(db,q);if(!st)return 0;sql_finish(st);return 1;
}
static int make_ledger(const int64_t *ids,int n){
    int m=0;ndates=0;
    for(int i=0;i<tx.before+(tx.freeze?tx.count:0);i++){
        TimedCat *v=i<tx.before?tx.old+i:tx.plan+i-tx.before;
        if(roster_has(ids,n,v->cat.id)){
            if(i<tx.before){int expected=0;if(!tx.freeze)for(int j=0;j<tx.count;j++)if(tx.plan[j].cat.id==v->cat.id)expected=1;
                if(!expected)return 0;}
            continue;
        }
        if(m>=2048)return 0;
        ledger[m++]=v->cat;
        if(v->day>=0){dates_id[ndates]=v->cat.id;dates_day[ndates++]=v->day;}
    }
    stored=m;return 1;
}
static int journal_finish(int recovery){
    static int64_t ids[2048];wchar_t tmp[MAX_PATH],path[512];
    void *db=snapshot_open_copy(tmp,MAX_PATH);if(!db)return 0;
    int n=read_roster(db,ids),ok=n>=0;
    for(int j=0;ok&&j<tx.count;j++){
        int64_t id=tx.plan[j].cat.id;
        if(!recovery&&roster_has(ids,n,id)!=(j<job.done?!tx.freeze:tx.freeze))ok=0;
        if(ok&&!archive_exists(db,id))ok=0;
    }
    snapshot_close_copy(db,tmp);
    if(!ok||!make_ledger(ids,n))return 0;
    if(!persist(stored)||!cryo_age_store(storage,owner,active_slot,dates_id,dates_day,ndates))return 0;
    return journal_file(path)&&DeleteFileW(path);
}
static int load_session(void){
    int pending=journal_read();if(pending<0)return 0;
    if(pending&&!journal_finish(1))return 0;
    if(!reload_ledger())return 0;
    ndates=cryo_age_load(storage,owner,active_slot,dates_id,dates_day,2048);return ndates>=0;
}
static int valid_target(uintptr_t hc,int64_t id,uint64_t gen){
    return hc&&rdu(hc-8)==gen&&rd(hc+0x20)==batch.scene&&is_type(hc,".?AVHouseCat@glaiel@@")&&
        (int64_t)rdu(hc+HC_ID)==id&&owned_cat(batch.director,id,hc)&&writable(hc+HC_EXISTS,1)&&writable(hc+HC_DEPARTED,1);
}
static int batch_begin(uintptr_t scene){
    if(!job.n||job.n>2048||!g_autosave||!g_destroy||!g_remove_cat||!g_create_entity||!g_create_housecat)return 0;
    if((job.freeze&&job.n>2048-stored)||(!job.freeze&&job.n>stored))return 0;
    memset(&batch,0,sizeof batch);memset(&tx,0,sizeof tx);
    batch.scene=scene;batch.director=rd(g_base+RVA_DIRECTOR);if(!batch.director)return 0;
    tx.magic=0x3148435441424343ULL;tx.steam=owner;tx.slot=active_slot;tx.freeze=!!job.freeze;tx.day=(int)rdw(batch.director+0x580);tx.before=stored;tx.count=job.n;
    if(tx.day<0||tx.day>1000000)return 0;
    for(int i=0;i<stored;i++){tx.old[i].cat=ledger[i];tx.old[i].day=date_of(ledger[i].id);}
    for(int j=0;j<job.n;j++){
        int64_t id=job.ids[j];int i=0;while(i<row_count&&published[i].id!=id)i++;
        if(id<=0||i==row_count||published[i].locked||published[i].frozen==tx.freeze)return 0;
        for(int k=0;k<j;k++)if(job.ids[k]==id)return 0;
        int idx=index_of(id);TimedCat *v=tx.plan+j;
        if(tx.freeze){
            if(idx>=0)return 0;
            uintptr_t hc=entity_index[i];batch.entity[j]=hc;batch.generation[j]=rdu(hc-8);
            if(!valid_target(hc,id,batch.generation[j]))return 0;
            uintptr_t tr=rd(hc+0x40);if(!tr||!readable(tr+0x80,24))return 0;
            v->cat.id=id;memcpy(&v->cat.x,(void*)(tr+0x80),24);v->day=tx.day;
            if(!isfinite(v->cat.x)||!isfinite(v->cat.y)||!isfinite(v->cat.w))return 0;
        }else{
            if(idx<0||entity_index[i]||tx.old[idx].day>tx.day)return 0;
            *v=tx.old[idx];
        }
    }
    if(!journal_begin())return 0;
    batch.live=1;return 1;
}
static int batch_step(int j){
    TimedCat *v=tx.plan+j;int64_t id=v->cat.id;
    if(tx.freeze){
        uintptr_t hc=batch.entity[j];if(!valid_target(hc,id,batch.generation[j]))return 0;
        if(published_detail==id){
            uintptr_t drawer=detail_find_component(batch.scene,".?AVCatStatsDrawer@glaiel@@");
            uintptr_t ui=detail_find_component(batch.scene,".?AVHouseDrawerUI@glaiel@@");
            uintptr_t panel=rd(drawer+0x38);
            if(!panel||rd(ui+0x58)!=panel||detail_cat(batch.scene)!=id||!readable(panel,0x38))return 0;
            ((void(__fastcall*)(void*))(g_base+0x2048D0u))((void*)panel);
            if(rd(ui+0x58)!=0||!valid_target(hc,id,batch.generation[j]))return 0;
            published_detail=0;
        }
        uintptr_t loc=rd(hc+HC_LOCATION);if(loc)g_remove_cat((void*)loc,(void*)hc);
        wdb(hc+HC_EXISTS,0);wdb(hc+HC_DEPARTED,1);g_destroy((void*)hc);
    }else{
        if(!rebuild_one(batch.scene,id,v->cat.x,v->cat.y,v->cat.w))return 0;
        if(!age_shift(batch.director,id,v->day,tx.day))lg("age unavailable #%lld",(long long)id);
    }
    return 1;
}
static int batch_tick(uintptr_t scene,ULONGLONG now){
    if(scene!=batch.scene||rd(g_base+RVA_DIRECTOR)!=batch.director||rdw(batch.director+0x580)!=(uint32_t)tx.day||active_slot!=tx.slot||owner!=tx.steam)return -1;
    if(!batch.phase){
        for(int budget=8;budget&&!batch.stop&&job.done<job.n;budget--){
            if(!batch_step(job.done)){batch.stop=1;break;}
            job.done++;
        }
        swprintf(notice,160,L"%ls  %d / %d",tx.freeze?L"冷冻中":L"解冻中",job.done,job.n);
        if(!batch.stop&&job.done<job.n)return 0;
        batch.phase=1;batch.deadline=now+4000;batch.check_at=now+70;
        g_autosave((void*)batch.director);return 0;
    }
    if(now<batch.check_at)return 0;
    int slot=-1;if(live_owner(&slot)!=owner||slot!=active_slot)return -1;
    batch.check_at=now+350;
    if(!journal_finish(0))return now>=batch.deadline?-1:0;
    swprintf(notice,160,L"%ls  %d / %d",batch.stop?L"批次停止，已完成":tx.freeze?L"已冷冻":L"已解冻",job.done,job.n);
    return 1;
}
