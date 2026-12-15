// Query only disposable copies; never open a live game database with SQLite.
//
// The save file is chosen by (owner, active_slot): both are detected live in
// session.h, so every snapshot automatically follows the Steam account and
// the campaign slot the game currently holds open. One refresh cycle copies
// the file exactly once (snapshot_open_copy) and answers every question from
// that single copy; write verification in move_cat copies again before and
// after the game mutates state, which is the intended pre/post-write check.
static int (*sql_open)(const char*,void**,int,const char*);
static int (*sql_prepare)(void*,const char*,int,void**,const char**);
static int (*sql_step)(void*),(*sql_finish)(void*),(*sql_close)(void*),(*sql_size)(void*,int);
static const unsigned char *(*sql_data)(void*,int);
static int init_sql(void){
    HMODULE self=NULL;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,(LPCWSTR)&init_sql,&self))return 0;
    wchar_t lib[MAX_PATH];DWORD len=GetModuleFileNameW(self,lib,MAX_PATH);
    if(!len||len>=MAX_PATH-18)return 0;
    wchar_t *base=wcsrchr(lib,L'\\');if(!base)return 0;
    wcscpy(base,L"\\CatStorage_sqlite.dll");
    HMODULE m=LoadLibraryExW(lib,NULL,LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);if(!m)return 0;
#define BIND(v,s) if(!(v=(void*)GetProcAddress(m,"sqlite3_" s)))return 0
    BIND(sql_open,"open_v2");BIND(sql_prepare,"prepare_v2");BIND(sql_step,"step");BIND(sql_finish,"finalize");BIND(sql_close,"close");BIND(sql_size,"column_bytes");BIND(sql_data,"column_blob");
    int (*initialize)(void);
    BIND(initialize,"initialize");
#undef BIND
    return initialize()==0;
}
static uint64_t get64(const unsigned char *p){uint64_t v;memcpy(&v,p,8);return v;}
static inline int membership(const unsigned char *p,int n,int64_t id,int require_room){
    if(!p||n<8||cryo_get32(p)!=0)return -1;
    unsigned count=cryo_get32(p+4);int found=0;
    p+=8;n-=8;
    while(count--){
        if(n<40)return -1;
        uint64_t l=get64(p+8);if(l>(unsigned)n-40)return -1;
        if(get64(p)==(uint64_t)id){if(require_room&&(!l||!p[16]))return -1;found++;}
        n-=40+(int)l;p+=40+l;
    }
    return n||found>1?-1:found;
}
// Only decode the short prefix needed for the UTF-16 display name.
static void read_name(const unsigned char *p,int n,wchar_t *name){
    if(!p||n<6)return;
    unsigned char b[144];int out=0,i=4;
    while(i<n&&out<144){
        int token=p[i++];
        for(int pass=0;pass<2;pass++){
            int off=0,len=pass?(token&15):(token>>4);
            if(pass){if(i+2>n)return;off=p[i]+256*p[i+1];i+=2;if(!off||off>out)return;}
            if(len==15){int t;do{if(i>=n||len>1000000)return;t=p[i++];len+=t;}while(t==255);}
            if(pass)len+=4;
            while(len--&&out<144){if(!pass&&i>=n)return;b[out]=pass?b[out-off]:p[i++];out++;}
            if(out>=20){uint64_t k=get64(b+12);if(!k||k>56)return;
                if(out>=20+2*k){for(unsigned j=0;j<k;j++)if(b[20+2*j]<32&&!b[21+2*j])return;
                    memcpy(name,b+20,2*k);name[k]=0;return;}}
        }
    }
}
static void *query_one(void *db,const char *sql){
    void *st=NULL;if(!sql_prepare(db,sql,-1,&st,NULL)&&sql_step(st)==100)return st;
    if(st)sql_finish(st);return NULL;
}

/* ---------------- one copy per refresh cycle ---------------- */

/* Copy the save file of the currently detected (owner, active_slot) into the
 * CatStorage directory and open that copy read-only. Returns the db handle or
 * NULL; the copy file is deleted by snapshot_close_copy. */
static void *snapshot_open_copy(wchar_t *tmp_out,size_t tmp_cap){
    wchar_t path[512];char utf[1024];void *db=NULL;
    if(!owner||active_slot<1||active_slot>99)return NULL;
    swprintf(path,512,L"%ls\\%llu\\saves\\steamcampaign%02d.sav",saves,(unsigned long long)owner,active_slot);
    if(!GetTempFileNameW(storage,L"cry",0,tmp_out))return NULL;
    if(!CopyFileW(path,tmp_out,FALSE))goto fail;
    if(!WideCharToMultiByte(CP_UTF8,0,tmp_out,-1,utf,sizeof utf,NULL,NULL))goto fail;
    if(sql_open(utf,&db,1,NULL))goto fail;
    if(!db)goto fail;
    (void)tmp_cap;
    return db;
fail:if(db)sql_close(db);DeleteFileW(tmp_out);return NULL;
}
static void snapshot_close_copy(void *db,const wchar_t *tmp){
    if(db)sql_close(db);
    DeleteFileW(tmp);
}

/* ---------------- house membership roster ---------------- */
/* The roster is parsed once per cycle from the single copy; every live cat is
 * then checked against it in memory, so the save file is never re-copied. */
static int cmp_i64(const void *a,const void *b){
    int64_t x=*(const int64_t*)a,y=*(const int64_t*)b;
    return (x>y)-(x<y);
}
/* Sorted id array in out_ids (caller-provided, cap entries). Returns the
 * member count, or -1 on malformed data. */
static int64_t indoor_ids[2048];
static int indoor_count;
static int roster_build(const unsigned char *p,int n,int64_t *out,int cap){
    if(!p||n<8||cryo_get32(p)!=0)return -1;
    unsigned count=cryo_get32(p+4);int used=0;indoor_count=0;
    p+=8;n-=8;
    while(count--){
        if(n<40)return -1;
        uint64_t l=get64(p+8);if(l>(unsigned)n-40)return -1;
        if(l&&p[16]&&indoor_count<2048)indoor_ids[indoor_count++]=(int64_t)get64(p);
        if(used<cap)out[used++]=(int64_t)get64(p);
        else return -1;
        n-=40+(int)l;p+=40+l;
    }
    if(n)return -1;
    qsort(indoor_ids,(size_t)indoor_count,sizeof(int64_t),cmp_i64);
    qsort(out,(size_t)used,sizeof(int64_t),cmp_i64);
    for(int i=1;i<used;i++)if(out[i]==out[i-1])return -1;
    return used;
}
static int roster_has(const int64_t *ids,int n,int64_t id){
    int lo=0,hi=n;
    while(lo<hi){
        int mid=(lo+hi)/2;
        if(ids[mid]<id)lo=mid+1;else hi=mid;
    }
    return lo<n&&ids[lo]==id;
}

/* Fill rows[i].name for every row from the cats table of an already open copy.
 * Names that fail to decode keep the caller's fallback text. */
static void snapshot_read_names(void *db,CatRow *rows,int n){
    char q[128];
    for(int i=0;i<n;i++){
        wchar_t name[80]={0};
        snprintf(q,sizeof q,"SELECT data FROM cats WHERE key=%lld",(long long)rows[i].id);
        void *st=query_one(db,q);
        if(st){
            if(sql_size(st,0)>=6)read_name(sql_data(st,0),sql_size(st,0),name);
            if(rows[i].frozen){
                Profile profile;
                rows[i].known=profile_decode(&profile,sql_data(st,0),sql_size(st,0));
                if(rows[i].known){
                    memcpy(rows[i].stats,profile.stats,sizeof profile.stats);
                    rows[i].active_count=rows[i].passive_count=0;
                    for(int j=0;j<6;j++)if(profile.skills[j][0]&&_stricmp(profile.skills[j],"None")){
                        if(j<4)rows[i].active_count++;else rows[i].passive_count++;
                    }
                }
            }
            sql_finish(st);
        }
        if(name[0])wcscpy(rows[i].name,name);
    }
}

