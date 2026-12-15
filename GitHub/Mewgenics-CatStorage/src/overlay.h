#include <windowsx.h>
#include <wchar.h>
#include "cryo_pixels.h"
static BYTE art_alpha=255;
static void cryo_icon(HDC dc,int x,int y,int size,int freeze){
    static HDC src[4]; int i=freeze;
    if(!src[i]){
        BITMAPINFO info={0}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=112; info.bmiHeader.biHeight=-112;
        info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
        void *p=NULL; HBITMAP bm=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&p,NULL,0);
        if(!bm)return;
        src[i]=CreateCompatibleDC(dc); if(!src[i]){DeleteObject(bm);return;}
        memcpy(p,art_pixels[i],sizeof art_pixels[i]); SelectObject(src[i],bm);
    }
    BLENDFUNCTION b={AC_SRC_OVER,0,art_alpha,AC_SRC_ALPHA};
    AlphaBlend(dc,x,y,size,size,src[i],0,0,112,112,b);
}
static SRWLOCK gate=SRWLOCK_INIT;
typedef struct {int64_t id; int frozen; wchar_t name[80];int locked;int day,stats[7],active_count,passive_count,known;} CatRow;
static CatRow ui_rows[2048],published[2048];
static wchar_t ui_status[160],notice[160];
static int ui_count,row_count;
static int64_t ui_current,ui_detail,published_detail;
static int ui_current_locked,ui_hide_entry,published_hidden;
static HWND game;
static ULONGLONG seen;
static uintptr_t current_scene;
static unsigned epoch,view_epoch;
static struct {int freeze,n,done,detail;int64_t ids[2048];} job;
static int from_detail;
static void ui_submit(int freeze,const int64_t *ids,int count){
    if(!TryAcquireSRWLockExclusive(&gate))return;
    if(job.n) wcscpy(notice,L"正在处理，请稍候");
    else if(view_epoch!=epoch || !seen || GetTickCount64()-seen>900 || count<1 || count>2048) wcscpy(notice,L"请重新选择家园中的猫咪");
    else {
        memcpy(job.ids,ids,sizeof *ids*count);job.n=count;job.done=0;job.freeze=freeze;job.detail=from_detail;
        wcscpy(notice,L"等待家园确认…");
    }
    ReleaseSRWLockExclusive(&gate);
}
#include "return_art.h"
#include "journal_art.h"
#include "profile.h"
#include "cryo_ui.h"
static BOOL CALLBACK game_window(HWND win,LPARAM arg){
    DWORD pid=0;GetWindowThreadProcessId(win,&pid);RECT r;
    if(pid==GetCurrentProcessId() && IsWindowVisible(win) && !GetWindow(win,GW_OWNER) && GetClientRect(win,&r) && r.right>=640 && r.bottom>=360){game=win;return FALSE;}
    return TRUE;
}
#include "game_input.h"
