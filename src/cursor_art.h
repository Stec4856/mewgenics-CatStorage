/* Load the player's own cursor art at runtime. Never ship game textures. */
#include <objidl.h>
typedef struct {UINT version;void *debug;BOOL no_thread,no_codecs;} CursorStartup;
__declspec(dllimport) int WINAPI GdiplusStartup(ULONG_PTR*,const CursorStartup*,void*);
__declspec(dllimport) int WINAPI GdipCreateBitmapFromStream(IStream*,void**);
__declspec(dllimport) int WINAPI GdipDisposeImage(void*);
__declspec(dllimport) int WINAPI GdipBitmapGetPixel(void*,int,int,DWORD*);
static DWORD pointers[2][128*128];
static int pointer_ready;
static int load_pointer(FILE *f,int64_t pos,DWORD size,int i){
    if(size<24||size>262144||_fseeki64(f,pos,SEEK_SET))return 0;
    HGLOBAL mem=GlobalAlloc(GMEM_MOVEABLE,size);if(!mem)return 0;
    void *buf=GlobalLock(mem);int ok=buf&&fread(buf,1,size,f)==size;
    GlobalUnlock(mem);IStream *stream=NULL;
    if(!ok||FAILED(CreateStreamOnHGlobal(mem,TRUE,&stream))){GlobalFree(mem);return 0;}
    void *bitmap=NULL;ok=GdipCreateBitmapFromStream(stream,&bitmap)==0;
    if(ok){
        for(int j=0;j<128*128;j++)if(GdipBitmapGetPixel(bitmap,j%128,j/128,&pointers[i][j])){ok=0;break;}
        GdipDisposeImage(bitmap);
    }
    stream->lpVtbl->Release(stream);return ok;
}
static void load_pointers(void){
    char path[MAX_PATH];if(_snprintf(path,MAX_PATH,"%s\\resources.gpak",g_dir)<0)return;
    FILE *f=fopen(path,"rb");if(!f)return;
    DWORD count=0,sizes[5]={0};int64_t start=0,offsets[5]={0};
    if(fread(&count,4,1,f)!=1||count>1000000)goto end;
    for(DWORD j=0;j<count;j++){
        WORD n;char name[1024];DWORD size;
        if(fread(&n,2,1,f)!=1||n>=sizeof name||fread(name,1,n,f)!=n||fread(&size,4,1,f)!=1)goto end;
        name[n]=0;
        int which=!strcmp(name,"data/text/combined.csv")?4:!strcmp(name,"swfs/ui.swf")?3:!strcmp(name,"swfs/fonts.swf")?2:!strcmp(name,"textures/cursor/btn_over.png")?1:!strcmp(name,"textures/cursor/default.png")?0:-1;
        if(which>=0){offsets[which]=start;sizes[which]=size;}
        start+=size;
    }
    if(sizes[0]&&sizes[1]){
        int64_t base=_ftelli64(f);static ULONG_PTR token;CursorStartup opt={1,NULL,FALSE,FALSE};
        load_skill_names(f,base+offsets[4],sizes[4]);
        journal_load(f,base+offsets[2],base+offsets[3],sizes[2],sizes[3]);
        load_close(f,base+offsets[2],sizes[2]);
        if(!GdiplusStartup(&token,&opt,NULL))pointer_ready=load_pointer(f,base+offsets[0],sizes[0],0)&&load_pointer(f,base+offsets[1],sizes[1],1);
    }
end:fclose(f);
}
static void draw_pointer(DWORD *pixels,int w,int h,int x,int y,int hand){
    int size=min(w*9/16,h)*90/1080;if(size<36)size=36;
    x-=size*34/128;y-=size*7/128;
    for(int j=0;j<size;j++)for(int i=0;i<size;i++){
        if(x+i<0||y+j<0||x+i>=w||y+j>=h)continue;
        DWORD p=pointers[hand][(128*j/size)*128+128*i/size],a=p>>24;if(!a)continue;
        DWORD *dst=pixels+(y+j)*w+x+i,old=*dst,out=(a+((old>>24)*(255-a)+127)/255)<<24;
        for(int b=0;b<=16;b+=8)out|=((((p>>b)&255)*a+((old>>b)&255)*(255-a)+127)/255)<<b;
        *dst=out;
    }
}
