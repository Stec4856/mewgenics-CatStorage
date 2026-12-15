/* Read-only preview. Never build an entity to inspect a stored cat. */
typedef struct {int stats[7];char skills[8][64];int valid;} Profile;
static Profile shown_profile;
static int64_t card_id,inspect_request,inspect_result;
static volatile LONG panel_wanted;
static Profile result_profile;
static unsigned inspect_epoch;
static struct {char key[96];wchar_t label[64];} names_zh[8192];
static int zh_count;
static void load_skill_names(FILE *f,int64_t base,DWORD len){
    if(!len||len>32000000||_fseeki64(f,base,SEEK_SET))return;
    char *buf=malloc(len+1);if(!buf)return;
    if(fread(buf,1,len,f)!=len){free(buf);return;}buf[len]=0;
    char *p=buf,*end=buf+len;
    while(p<end&&zh_count<8192){
        char *key=p,*last=p;int quoted=0,cols=1;
        while(p<end){char ch=*p++;if(ch=='"')quoted=!quoted;
            if(!quoted&&ch==','){if(cols==1)p[-1]=0;cols++;last=p;}
            if(!quoted&&ch=='\n')break;}
        if(cols!=12||(!strstr(key,"ABILITY_")&&!strstr(key,"PASSIVE_")&&!strstr(key,"DISORDER_")))continue;
        size_t k=strlen(key);if(k<6||k>=96||strcmp(key+k-5,"_NAME"))continue;
        char *z=p;while(z>last&&(z[-1]=='\r'||z[-1]=='\n'||z[-1]=='"'))z--;
        if(*last=='"')last++;if(z<=last)continue;
        int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,last,(int)(z-last),names_zh[zh_count].label,63);
        if(n){names_zh[zh_count].label[n]=0;strcpy(names_zh[zh_count++].key,key);}
    }
    free(buf);
}
static void skill_text(wchar_t *out,const char *id,int slot){
    if(!*id||!_stricmp(id,"none")){wcscpy(out,L"—");return;}
    char key[96];const char *prefix=slot<4?"ABILITY":slot<6?"PASSIVE":"DISORDER";
    snprintf(key,sizeof key,"%s_%s_NAME",prefix,id);
    for(int plus=0;plus<2;plus++){
        for(int j=0;j<zh_count;j++)if(!_stricmp(key,names_zh[j].key)){
            swprintf(out,80,L"%ls%ls",names_zh[j].label,plus?L" +":L"");return;}
        size_t n=strlen(id);if(!n||id[n-1]!='2')break;
        snprintf(key,sizeof key,"%s_%.*s_NAME",prefix,(int)n-1,id);
    }
    if(!MultiByteToWideChar(CP_UTF8,0,id,-1,out,80))wcscpy(out,L"?");
}
#if !defined(PANEL_TEST) || defined(SLOT_TEST)
static int profile_decode(Profile *out,const unsigned char *blob,int bytes){
    unsigned char b[16384];int n=0,i=4;memset(out,0,sizeof *out);
    if(!blob||bytes<10)return 0;
    unsigned target=0;memcpy(&target,blob,4);if(target>sizeof b||target<200)return 0;
    while(i<bytes){int token=blob[i++];for(int pass=0;pass<2;pass++){
        int len=pass?(token&15):(token>>4),offset=0;
        if(pass){if(i==bytes)break;if(i+2>bytes)return 0;offset=blob[i]+256*blob[i+1];i+=2;if(!offset||offset>n)return 0;}
        if(len==15){int v;do{if(i>=bytes||len>16384)return 0;v=blob[i++];len+=v;}while(v==255);}
        if(pass)len+=4;if(n+len>target||(!pass&&len>bytes-i))return 0;
        while(len-->0){b[n]=pass?b[n-offset]:blob[i++];n++;}
    }}
    if(n!=target)return 0;
    for(int p=160;p+11<n;p++){
        if(memcmp(b+p,"DefaultMove",11))continue;
        int at=0;
        for(int j=p-60;j<p-21;j++){
            uint64_t z;memcpy(&z,b+j-8,8);if(z!=(uint64_t)(p-22-j))continue;
            int ok=1;for(int k=j;k<p-22;k++)if(!((b[k]>='a'&&b[k]<='z')||(b[k]>='A'&&b[k]<='Z')))ok=0;
            if(ok){at=j-92;break;}
        }
        if(!at)return 0;
        memcpy(out->stats,b+at,28);for(int k=0;k<7;k++)if(out->stats[k]<0||out->stats[k]>100)return 0;
        int pos=p-8;
        for(int j=0;j<14;j++){
            if(pos+8>n)return 0;uint64_t len;memcpy(&len,b+pos,8);pos+=8;
            if(len>=64||len>(uint64_t)(n-pos))return 0;
            int slot=j>=2&&j<6?j-2:j>=10?j-6:-1;
            if(slot>=0){for(unsigned k=0;k<len;k++)if(b[pos+k]<32||b[pos+k]>126)return 0;memcpy(out->skills[slot],b+pos,len);}
            pos+=(int)len+(j>=10?4:0);
        }
        out->valid=1;return 1;
    }
    return 0;
}
#endif
