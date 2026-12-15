/* Window messages stay on the game window; no additional focus owner. */
#include "cursor_art.h"
static WNDPROC previous;
static SRWLOCK panel_lock=SRWLOCK_INIT;
static ULONGLONG last_draw;
static unsigned native_revision;
#define CRYO_DIRTY_REGION 1
static RECT dirty_rect,old_cursor;
static DWORD cursor_under[384*384];
static unsigned input_revision;
static int captured,pressed;
static void to_view(POINT *p,HWND win,int width,int height){
    RECT r;if(!GetClientRect(win,&r)||!r.right||!r.bottom)return;
    if(width>0&&height>0){p->x=MulDiv(p->x,width,r.right);p->y=MulDiv(p->y,height,r.bottom);}
}
static int over_ui(int x,int y){
    if(x<0||y<0||x>=ui_w||y>=ui_h)return 0;
    if(card_id)return ui_pt(card_close(),x,y)?2:1;
    if(!ui_hit(x,y))return 0;
    int c=-1,r=-1,part=ui_hit_id(x,y,&c,&r);
    if(part==UI_ID_ICE&&ui_current_locked)return 1;
    if(c>=0){int filter[2048],n=ui_filter(c,filter,2048),at=r+ui_scroll[c];
        if(at<0||at>=n||ui_rows[filter[at]].locked)return 1;}
    return part==UI_ID_PANEL?1:2;
}
static LRESULT CALLBACK game_proc(HWND win,UINT msg,WPARAM wp,LPARAM lp){
    if(!previous)return DefWindowProcW(win,msg,wp,lp);
    if(msg==WM_KILLFOCUS){AcquireSRWLockExclusive(&panel_lock);ui_focus=0;pressed=captured=0;ReleaseSRWLockExclusive(&panel_lock);}
    if((msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST)||msg==WM_SETCURSOR||msg==WM_CHAR||msg==WM_KEYDOWN||msg==WM_KEYUP){
        AcquireSRWLockExclusive(&panel_lock);
        int consume=0,park=0;
        if(msg==WM_LBUTTONUP&&pressed){pressed=0;consume=1;}
        if(last_draw&&GetTickCount64()-last_draw<300){
            if(msg!=WM_MOUSEMOVE&&msg!=WM_SETCURSOR)input_revision++;
            if(msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST){
                POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                if(msg==WM_MOUSEWHEEL||msg==WM_MOUSEHWHEEL)ScreenToClient(win,&p);
                to_view(&p,win,ui_w,ui_h);
                ui_mx=p.x;ui_my=p.y;
                int hit=over_ui(p.x,p.y);
                if(msg==WM_MOUSEMOVE){park=hit&&pointer_ready;captured=park;}
                else if(hit){
                    if(msg==WM_RBUTTONDOWN)profile_click(p.x,p.y);
                    else if(card_id){if(msg==WM_LBUTTONDOWN){pressed=1;if(ui_pt(card_close(),p.x,p.y))card_id=0;}}
                    else if(msg==WM_LBUTTONDOWN){pressed=1;ui_msg(msg,wp,MAKELPARAM(p.x,p.y));}
                    if(!card_id&&msg==WM_MOUSEWHEEL)ui_msg(msg,wp,MAKELPARAM(p.x,p.y));
                    consume=1;
                }else if(msg==WM_LBUTTONDOWN)ui_focus=0;
            }else if(msg==WM_SETCURSOR&&LOWORD(lp)==HTCLIENT&&captured){SetCursor(NULL);consume=1;}
            else if(ui_open&&msg==WM_KEYDOWN&&wp==VK_ESCAPE){if(card_id)card_id=0;else if(sort_menu)sort_menu=0;else ui_open=ui_focus=0;consume=1;}
            else if(card_id&&(msg==WM_CHAR||msg==WM_KEYDOWN||msg==WM_KEYUP))consume=1;
            else if(ui_open&&ui_focus&&(msg==WM_CHAR||msg==WM_KEYDOWN||msg==WM_KEYUP)){
                if(msg==WM_CHAR)ui_msg(msg,wp,lp);
                consume=1;
            }
        }
        ReleaseSRWLockExclusive(&panel_lock);
        if(consume)return msg==WM_SETCURSOR?TRUE:0;
        if(park)lp=MAKELPARAM((WORD)-16000,(WORD)-16000);
    }
    return CallWindowProcW(previous,win,msg,wp,lp);
}
static HDC canvas;
static HBITMAP canvas_bitmap;
static DWORD *canvas_data;
static int canvas_w,canvas_h;
static void cursor_patch(int w,int h,int x,int y,int hit){
    RECT r={max(0,x-128),max(0,y-128),min(w,x+256),min(h,y+256)};
    for(int j=old_cursor.top;j<old_cursor.bottom;j++)memcpy(canvas_data+j*w+old_cursor.left,cursor_under+(j-old_cursor.top)*384,4*(old_cursor.right-old_cursor.left));
    for(int j=r.top;j<r.bottom;j++)memcpy(cursor_under+(j-r.top)*384,canvas_data+j*w+r.left,4*(r.right-r.left));
    UnionRect(&dirty_rect,&old_cursor,&r);old_cursor=r;
    draw_pointer(canvas_data,w,h,x,y,hit==2);
}
static int prepare_canvas(int w,int h){
    if(w==canvas_w&&h==canvas_h&&canvas_data)return 1;
    if(!canvas)canvas=CreateCompatibleDC(NULL);
    BITMAPINFO bi={0};bi.bmiHeader.biSize=40;bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;
    bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    void *data=NULL;HBITMAP next=CreateDIBSection(canvas,&bi,DIB_RGB_COLORS,&data,NULL,0);
    if(!canvas||!next||!data)return 0;
    SelectObject(canvas,next);if(canvas_bitmap)DeleteObject(canvas_bitmap);
    canvas_bitmap=next;canvas_data=data;canvas_w=w;canvas_h=h;return 1;
}
static const unsigned char *native_pixels(int width,int height){
    if(!game||width<480||height<360||width>8192||height>8192||GetForegroundWindow()!=game)return NULL;
    RECT r;if(!GetClientRect(game,&r)||!r.right||!r.bottom)return NULL;
    AcquireSRWLockExclusive(&panel_lock);
    InterlockedExchange(&panel_wanted,ui_open);
    if(TryAcquireSRWLockShared(&gate)){
        if(!seen||GetTickCount64()-seen>1000){
            card_id=0;last_draw=0;ui_open=ui_focus=0;ui_current=ui_detail=0;captured=0;
            ReleaseSRWLockShared(&gate);ReleaseSRWLockExclusive(&panel_lock);return NULL;
        }
        if(ui_hide_entry!=published_hidden){ui_hide_entry=published_hidden;input_revision++;}
        if(ui_hide_entry){sort_menu=0;ui_open=ui_focus=0;card_id=0;}
        if(view_epoch!=epoch){card_id=0;ui_sel_n=0;ui_current=0;ui_owned=0;input_revision++;}
        if(card_id&&inspect_result==card_id&&!shown_profile.valid){shown_profile=result_profile;input_revision++;}
        ui_detail=published_detail;view_epoch=epoch;ui_count=row_count;
        memcpy(ui_rows,published,row_count*sizeof(CatRow));wcscpy(ui_status,notice);
        ReleaseSRWLockShared(&gate);
    }else if(!last_draw){ReleaseSRWLockExclusive(&panel_lock);return NULL;}
    static int old_x,old_y,old_hit;static int64_t old_detail;static unsigned old_rev;static ULONGLONG changed,drawn;
    POINT p;if(GetCursorPos(&p)&&ScreenToClient(game,&p)){to_view(&p,game,width,height);ui_mx=p.x;ui_my=p.y;}
    ULONGLONG now=GetTickCount64();int hover=over_ui(ui_mx,ui_my);
    if(hover!=old_hit||old_detail!=ui_detail||old_rev!=input_revision||width!=canvas_w||height!=canvas_h||!last_draw)changed=now;
    if(now-changed>160 && now-drawn<(ui_open?160:800) && (!hover||(old_x==ui_mx&&old_y==ui_my))){
        last_draw=now;ReleaseSRWLockExclusive(&panel_lock);return (const unsigned char*)canvas_data;
    }
    static int last_part;
    int part=ui_hit_id(ui_mx,ui_my,NULL,NULL);
    if(now-changed>160 && now-drawn<160 && hover && pointer_ready && part==last_part && height<=3000 && !IsRectEmpty(&old_cursor)){
        cursor_patch(width,height,ui_mx,ui_my,hover);old_x=ui_mx;old_y=ui_my;native_revision++;last_draw=now;
        ReleaseSRWLockExclusive(&panel_lock);return (const unsigned char*)canvas_data;
    }
    last_part=part;
    if(!prepare_canvas(width,height)){ReleaseSRWLockExclusive(&panel_lock);return NULL;}
    old_hit=hover;old_x=ui_mx;old_y=ui_my;old_rev=input_revision;old_detail=ui_detail;drawn=now;native_revision++;
    ui_paint(canvas,width,height);GdiFlush();
    int hit=over_ui(ui_mx,ui_my);
    int hide=pointer_ready&&hit&&!captured,restore=pointer_ready&&!hit&&captured;
    captured=pointer_ready&&hit;
    int x=ui_mx,y=ui_my;last_draw=GetTickCount64();
    ReleaseSRWLockExclusive(&panel_lock);
    if(previous&&(hide||restore)&&GetWindowThreadProcessId(game,NULL)==GetCurrentThreadId())CallWindowProcW(previous,game,WM_MOUSEMOVE,0,hide?MAKELPARAM((WORD)-16000,(WORD)-16000):MAKELPARAM(MulDiv(x,r.right,width),MulDiv(y,r.bottom,height)));
    /* The drawing surface is not a window. Resolve transparency before OpenGL blending. */
    for(int i=0;i<width*height;i++){
        DWORD px=canvas_data[i]&0xffffff;canvas_data[i]=px==0x010203?0:px|0xff000000;
    }
    SetRectEmpty(&old_cursor);
    if(hit&&pointer_ready){if(height<=3000)cursor_patch(width,height,x,y,hit);else draw_pointer(canvas_data,width,height,x,y,hit==2);}
    SetRectEmpty(&dirty_rect);
    return (const unsigned char*)canvas_data;
}
#ifndef PANEL_TEST
#include "native_render.h"
static DWORD WINAPI overlay_main(void *unused){
    while(!game){EnumWindows(game_window,0);if(!game)Sleep(250);}
    load_pointers();
    int ready=native_start(g_base);
    for(int attempt=0;!ready&&attempt<40;attempt++){Sleep(250);ready=native_retry_install();}
    if(!ready){lg("In-game renderer unavailable; input not installed");return 1;}
    previous=(WNDPROC)SetWindowLongPtrW(game,GWLP_WNDPROC,(LONG_PTR)game_proc);
    lg("Game UI input=%d cursor=%d",previous!=NULL,pointer_ready);return 0;
}
#else
static DWORD WINAPI overlay_main(void *unused){(void)load_pointers;(void)game_proc;(void)native_pixels;(void)game_window;return 0;}
#endif
