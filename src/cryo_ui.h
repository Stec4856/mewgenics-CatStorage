/*
 * cryo_ui.h — 猫咪存储 · 纯 GDI 黑白漫画风覆盖层界面（纯 C，zig cc 可编译）
 *
 * 用法：在包含本头文件【之前】，宿主必须先提供以下符号：
 *
 *   static int ui_count;
 *   static struct { int64_t id; int frozen; wchar_t name[80]; } ui_rows[2048];
 *   static int64_t ui_current;          // 0 = 无选中（隐藏冰块猫头按钮）
 *   static wchar_t ui_status[160];      // 状态栏文字，宿主维护
 *   static void ui_submit(int freeze, const int64_t *ids, int count);
 *   static void cryo_icon(HDC dc, int x, int y, int size, int freeze);
 *                                        // 左上角正方形图标：freeze=1 冰块猫，0 冰箱
 *
 * 本头文件提供：
 *   static int  ui_open;                          // 管理面板是否打开
 *   static void ui_paint(HDC dc, int w, int h);   // 每帧调用，已双缓冲，自行清色键背景
 *   static int  ui_msg(UINT msg, WPARAM wp, LPARAM lp);  // 返回 1 = 已吞掉该消息
 *   static int  ui_hit(int x, int y);             // 返回 1 = 该点应拦截鼠标
 *
 * 约定：
 *   - 透明色键为 RGB(255,0,255)，每帧整个画面先刷成该色。
 *   - 鼠标消息 lp 低 16 位为 x、高 16 位为 y（客户区坐标）；滚轮 wp 高 16 位为 delta。
 *   - 界面为黑白灰漫画风：粗黑描边、纸白底、灰阶层次，不用彩色。
 *   - 左栏（家园）点击行选中时会把 ui_current 设为该猫 id（ui 侧维护）；
 *     再次点击取消选择、或该猫离开左栏（被冷冻/消失）时自动清 0。
 *     宿主若以原生途径设置 ui_current，本层只在 ui 侧自己设置过的情况下才清理。
 *   - 图标位置、尺寸为文件顶部宏，可按需调整。
 */
#ifndef CRYO_UI_H
#define CRYO_UI_H

#include <windows.h>
#include <stdint.h>
#include <wchar.h>

/* ---------------- 可调参数 ---------------- */
#define UI_KEY_COLOR   RGB(1, 2, 3)   /* 透明色键 */
#define UI_ENTRY_SIZE  76                 /* 冰箱入口图标边长 */
#define UI_ENTRY_MARGX 23                 /* 入口距左边缘 */
#define UI_ENTRY_MARGY 150                /* 入口距底边缘 */
#define UI_ICE_SIZE    68                 /* 冰块猫头按钮边长 */
#define UI_ROW_H       48                 /* 列表行高 */
#define UI_ANIM_MS     360                /* 按钮点击放大淡出时长 */

/* ---------------- 调色板（黑白灰漫画风） ---------------- */
#define UI_INK      RGB( 24,  24,  24)   /* 浓墨描边 */
#define UI_INK_SOFT RGB( 96,  96,  96)   /* 浅墨复笔 */
#define UI_PAPER    RGB(219, 209, 184)   /* 纸白 */
#define UI_PANEL    RGB(201, 193, 174)   /* 面板底 */
#define UI_PANEL2   RGB(228, 228, 228)   /* 面板深色块 */
#define UI_HOME_AC  RGB(200, 200, 200)   /* 家园·浅灰 */
#define UI_HOME_LT  RGB(232, 232, 232)
#define UI_CRYO_AC  RGB(150, 150, 150)   /* 存储箱·中灰 */
#define UI_CRYO_LT  RGB(215, 215, 215)
#define UI_GRAY_TX  RGB(77, 69, 59)   /* 次要文字 */
#define UI_WHITE    RGB(219, 209, 184)
#define UI_BLACK    RGB(  0,   0,   0)

/* ---------------- 内部状态 ---------------- */
static int ui_open = 0;

static int ui_w = 0, ui_h = 0;          /* 最近一次 paint 的画面尺寸 */
static int ui_mx = -1, ui_my = -1;      /* 鼠标位置（hover 高亮） */
static int ui_focus = 0;                /* 搜索框是否聚焦 */
static wchar_t ui_search[64] = L"";     /* 搜索串 */
static int64_t ui_sel_ids[2048];        /* 选中集合：按猫咪 id，跨列/换行不丢 */
static int ui_sel_n = 0;
static int ui_scroll[2] = {0, 0};       /* 两列滚动（行） */
static int ui_owned = 0;                /* ui_current 是否由本界面设置 */

/* 字体缓存 */
static HFONT ui_fonts[20];
static int   ui_fontsz[20];
static int   ui_fontbd[20];

static HFONT ui_font(int px, int bold)
{
    int i, slot = -1;
    for (i = 0; i < 20; i++) {
        if (ui_fonts[i] && ui_fontsz[i] == px && ui_fontbd[i] == bold)
            return ui_fonts[i];
        if (!ui_fonts[i] && slot < 0) slot = i;
    }
    if (slot < 0) slot = 0;
    if (ui_fonts[slot]) DeleteObject(ui_fonts[slot]);
    ui_fonts[slot] = CreateFontW(-(ui_w>=1050?px*3/2+2:px+3), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS,
        L"KaiTi");
    if (!ui_fonts[slot])
        ui_fonts[slot] = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    ui_fontsz[slot] = px;
    ui_fontbd[slot] = bold;
    return ui_fonts[slot];
}

/* ---------------- 小工具 ---------------- */
static COLORREF ui_mix(COLORREF a, COLORREF b, float t)
{
    int r = (int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t);
    int g = (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t);
    int bl = (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t);
    return RGB(r, g, bl);
}

static void ui_fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    RECT r; HBRUSH b;
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

/* 漫画风圆角矩形：粗黑主描边 + 错位 1px 的浅墨复笔（手绘感） */
static void ui_rr(HDC dc, RECT r, int rad, COLORREF fill, COLORREF pen, int pw, int sketch)
{
    HBRUSH hb = CreateSolidBrush(fill);
    HPEN hp = CreatePen(PS_SOLID, pw, pen);
    HGDIOBJ ob = SelectObject(dc, hb);
    HGDIOBJ op = SelectObject(dc, hp);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, rad, rad);
    if (sketch) {
        HPEN hp2 = CreatePen(PS_SOLID, 1, ui_mix(pen, fill, 0.5f));
        SelectObject(dc, hp2);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, r.left + 1, r.top - 1, r.right + 1, r.bottom - 1, rad, rad);
        SelectObject(dc, op);
        DeleteObject(hp2);
    }
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(hp);
    DeleteObject(hb);
}

static void ui_text(HDC dc, const wchar_t *s, int x, int y, COLORREF c, HFONT f)
{
    HGDIOBJ of = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    TextOutW(dc, x, y, s, (int)wcslen(s));
    SelectObject(dc, of);
}

static int ui_textw(HDC dc, const wchar_t *s, HFONT f)
{
    SIZE sz; HGDIOBJ of = SelectObject(dc, f);
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, of);
    return sz.cx;
}

/* 居中文字 */
static void ui_textc(HDC dc, const wchar_t *s, RECT r, COLORREF c, HFONT f)
{
    HGDIOBJ of = SelectObject(dc, f);
    SIZE sz;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    TextOutW(dc, r.left + (r.right - r.left - sz.cx) / 2,
                 r.top + (r.bottom - r.top - sz.cy) / 2, s, (int)wcslen(s));
    SelectObject(dc, of);
}

/* 猫脸：耳朵 + 圆脸 + 眼睛 + 鼻 + 胡须（黑白漫画） */
static void ui_catface(HDC dc, int cx, int cy, int rad, COLORREF fur, COLORREF ink, int happy)
{
    HBRUSH hb = CreateSolidBrush(fur);
    HPEN hp = CreatePen(PS_SOLID, rad > 14 ? 2 : 1, ink);
    HGDIOBJ ob = SelectObject(dc, hb);
    HGDIOBJ op = SelectObject(dc, hp);
    POINT ear[3];
    int er = rad * 55 / 100;   /* 耳朵偏移 */
    int eh = rad * 80 / 100;   /* 耳尖高度 */
    /* 左耳 */
    ear[0].x = cx - er - rad / 3; ear[0].y = cy - rad / 3;
    ear[1].x = cx - er + rad / 4; ear[1].y = cy - rad / 3;
    ear[2].x = cx - er;           ear[2].y = cy - eh;
    Polygon(dc, ear, 3);
    /* 右耳 */
    ear[0].x = cx + er + rad / 3; ear[0].y = cy - rad / 3;
    ear[1].x = cx + er - rad / 4; ear[1].y = cy - rad / 3;
    ear[2].x = cx + er;           ear[2].y = cy - eh;
    Polygon(dc, ear, 3);
    /* 头 */
    Ellipse(dc, cx - rad, cy - rad, cx + rad, cy + rad);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    /* 眼睛 */
    if (happy) { /* 闭眼笑 ^ ^ */
        MoveToEx(dc, cx - rad / 2 - 2, cy - rad / 6 + 2, NULL);
        LineTo(dc, cx - rad / 2 + 2, cy - rad / 6 - 2);
        LineTo(dc, cx - rad / 2 + 6, cy - rad / 6 + 2);
        MoveToEx(dc, cx + rad / 2 - 6, cy - rad / 6 + 2, NULL);
        LineTo(dc, cx + rad / 2 - 2, cy - rad / 6 - 2);
        LineTo(dc, cx + rad / 2 + 2, cy - rad / 6 + 2);
    } else {
        int er2 = rad / 8 + 1;
        HBRUSH eb = CreateSolidBrush(ink);
        SelectObject(dc, eb);
        SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, cx - rad / 2 - er2, cy - rad / 5 - er2, cx - rad / 2 + er2, cy - rad / 5 + er2);
        Ellipse(dc, cx + rad / 2 - er2, cy - rad / 5 - er2, cx + rad / 2 + er2, cy - rad / 5 + er2);
        SelectObject(dc, op);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        DeleteObject(eb);
    }
    /* 鼻子 + 嘴 */
    MoveToEx(dc, cx - 2, cy + rad / 8, NULL); LineTo(dc, cx + 2, cy + rad / 8);
    MoveToEx(dc, cx, cy + rad / 8, NULL);     LineTo(dc, cx, cy + rad / 8 + 3);
    /* 胡须 */
    MoveToEx(dc, cx - rad, cy + rad / 5, NULL);     LineTo(dc, cx - rad / 2 - 2, cy + rad / 8);
    MoveToEx(dc, cx - rad, cy + rad / 5 + 5, NULL); LineTo(dc, cx - rad / 2 - 2, cy + rad / 8 + 4);
    MoveToEx(dc, cx + rad, cy + rad / 5, NULL);     LineTo(dc, cx + rad / 2 + 2, cy + rad / 8);
    MoveToEx(dc, cx + rad, cy + rad / 5 + 5, NULL); LineTo(dc, cx + rad / 2 + 2, cy + rad / 8 + 4);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(hp);
    DeleteObject(hb);
}

/* 雪花：六出枝杈 */
static void ui_snowflake(HDC dc, int cx, int cy, int r, COLORREF c, int pw)
{
    static const double dx[6] = { 1.0, 0.5, -0.5, -1.0, -0.5, 0.5 };
    static const double dy[6] = { 0.0, 0.866, 0.866, 0.0, -0.866, -0.866 };
    HPEN hp = CreatePen(PS_SOLID, pw, c);
    HGDIOBJ op = SelectObject(dc, hp);
    int i;
    for (i = 0; i < 6; i++) {
        int ex = cx + (int)(dx[i] * r);
        int ey = cy + (int)(dy[i] * r);
        int mx = cx + (int)(dx[i] * r * 0.55);
        int my = cy + (int)(dy[i] * r * 0.55);
        MoveToEx(dc, cx, cy, NULL); LineTo(dc, ex, ey);
        MoveToEx(dc, mx, my, NULL);
        LineTo(dc, mx + (int)(dx[(i + 1) % 6] * r * 0.3), my + (int)(dy[(i + 1) % 6] * r * 0.3));
        MoveToEx(dc, mx, my, NULL);
        LineTo(dc, mx + (int)(dx[(i + 5) % 6] * r * 0.3), my + (int)(dy[(i + 5) % 6] * r * 0.3));
    }
    SelectObject(dc, op);
    DeleteObject(hp);
}

/* Matching pen doodles: same face, with a faceted block only on the right. */
static void ui_cat_mark(HDC dc,int x,int y,int frozen){
    int saved=SaveDC(dc);
    SetViewportOrgEx(dc,x,y,NULL);
    HPEN thick=CreatePen(PS_SOLID,3,UI_INK),fine=CreatePen(PS_SOLID,2,UI_INK);
    HBRUSH ice=CreateSolidBrush(RGB(199,207,201));
    SelectObject(dc,thick);SelectObject(dc,ice);
    if(frozen){
        POINT block[]={{-17,-11},{-10,-18},{12,-18},{18,-13},{17,11},{11,17},{-15,16}};
        Polygon(dc,block,7);SelectObject(dc,fine);
        POINT edge[]={{-16,-11},{12,-12},{17,-14},{12,-12},{12,16}};
        Polyline(dc,edge,5);
        stroke(dc,-11,-14,-6,-14,RGB(245,244,224),2);
        stroke(dc,14,7,16,4,UI_INK_SOFT,1);
        OffsetViewportOrgEx(dc,-2,2,NULL);
    }
    POINT face[]={{-12,-1},{-13,-12},{-6,-7},{4,-7},{11,-13},{12,-2},{14,3},{11,9},{4,12},{-5,12},{-12,8},{-14,3}};
    if(frozen)for(int j=0;j<12;j++){face[j].x=MulDiv(face[j].x,3,4);face[j].y=MulDiv(face[j].y,3,4);}
    SelectObject(dc,frozen?fine:thick);SelectObject(dc,GetStockObject(HOLLOW_BRUSH));Polygon(dc,face,12);
    int d=frozen?4:6;SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,GetStockObject(BLACK_BRUSH));
    for(int sign=-1;sign<=1;sign+=2){int e=sign*d;Ellipse(dc,e-2,-2,e+2,3);
        if(!frozen){stroke(dc,sign*11,3,sign*17,1,UI_INK,2);stroke(dc,sign*11,6,sign*17,8,UI_INK,2);}}
    SelectObject(dc,fine);POINT mouth[]={{-3,4},{-1,5},{0,3},{2,5},{3,4}};Polyline(dc,mouth,5);
    if(frozen)stroke(dc,-10,9,-6,5,RGB(249,245,220),2);
    RestoreDC(dc,saved);DeleteObject(ice);DeleteObject(thick);DeleteObject(fine);
}

/* 图标底座：图标后面的漫画风衬底（白底黑框 + hover 加浓） */
static void ui_stamp(HDC dc,RECT r,int hover,int ice){
    static float levels[2];static DWORD last[2];DWORD now=GetTickCount();
    float dt=min(110u,now-last[ice])/110.f;last[ice]=now;
    levels[ice]=max(0.f,min(1.f,levels[ice]+(hover?dt:-dt)));
    float t=levels[ice]*(2-levels[ice]);
    int n=r.right-r.left,k=(int)(n*t*.075f);
    if(!ice)cryo_icon(dc,0,r.top-13,r.right+15,2);
    int size=n+2*k,pad=size/9;
    art_alpha=(BYTE)(255-53*t);
    cryo_icon(dc,r.left-k,r.top-k,size,3);
    cryo_icon(dc,r.left-k+pad,r.top-k+pad-1,size-2*pad,ice);
    art_alpha=255;
}

/* ---------------- 布局 ---------------- */
enum {
    UI_ID_NONE = 0,
    UI_ID_ENTRY, UI_ID_ICE, UI_ID_PANEL, UI_ID_CLOSE, UI_ID_SEARCH,
    UI_ID_SELALL0, UI_ID_SELCLR0, UI_ID_SELALL1, UI_ID_SELCLR1,
    UI_ID_BATCH0, UI_ID_BATCH1,
    UI_ID_SORTBTN, UI_ID_SORTDIR, UI_ID_SORTMENU,
    UI_ID_ROW0 = 1000,   /* + 可见序号（家园列） */
    UI_ID_ROW1 = 3000,   /* + 可见序号（冷冻列） */
    UI_ID_SORTITEM = 4000,  /* + 0..11 */
    UI_ID_SORTCHIP = 4020   /* + 0..7 属性维度小片（0 = 七维总和，1..7 = 力敏体智速魅幸） */
};

typedef struct {
    RECT entry, ice;
    RECT panel, title, closebtn, search;
    RECT sortbtn, sortdir;   /* 冷冻列排序：方式按钮 + 升降序切换 */
    RECT colhead[2], list[2], selall[2], selclr[2], batch[2];
    RECT status;
    int panel_w, panel_h;
    int visible;   /* 每列可见行数 */
} UI_Layout;

static void ui_layout(int w, int h, UI_Layout *L)
{
    int pw, ph, px, py, pad, gap, colw, y;
    int es = UI_ENTRY_SIZE;
    L->entry.left = UI_ENTRY_MARGX;
    L->entry.top = h - es - UI_ENTRY_MARGY;
    L->entry.right = L->entry.left + es;
    L->entry.bottom = L->entry.top + es;

    L->ice.left = L->entry.left + (es - UI_ICE_SIZE) / 2;
    L->ice.top = L->entry.top - UI_ICE_SIZE - 14;
    L->ice.right = L->ice.left + UI_ICE_SIZE;
    L->ice.bottom = L->ice.top + UI_ICE_SIZE;

    /* 管理面板关闭时（原生猫咪详情快捷冰块）：参考系 1920x1080 中心 (500,316)，
       按 16:9 等比缩放并加居中留边偏移；管理页打开时保持入口上方原位 */
    if (!ui_open) {
        float sx = w / 1920.f, sy = h / 1080.f;
        float s = sx < sy ? sx : sy;
        int ox = (int)((w - 1920.f * s) / 2.f);
        int oy = (int)((h - 1080.f * s) / 2.f);
        int isz = (int)(UI_ICE_SIZE * s);
        int cx, cy;
        if (isz < 36) isz = 36;
        if (isz > UI_ICE_SIZE) isz = UI_ICE_SIZE;
        cx = ox + (int)(500.f * s);
        cy = oy + (int)(316.f * s);
        L->ice.left = cx - isz / 2;
        L->ice.top = cy - isz / 2;
        L->ice.right = L->ice.left + isz;
        L->ice.bottom = L->ice.top + isz;
    }

    pw = min(w - (w>=1050?210:48), 1360);
    ph = min(h - 44, 914);
    if (pw < 480) pw = w > 480 ? 480 : w;
    if (ph < 360) ph = h > 360 ? 360 : h;
    px = (w - pw) / 2;
    py = (h - ph) / 2;
    L->panel_w = pw; L->panel_h = ph;
    L->panel.left = px; L->panel.top = py;
    L->panel.right = px + pw; L->panel.bottom = py + ph;

    L->title.left = px; L->title.top = py;
    L->title.right = px + pw; L->title.bottom = py + 56;

    L->closebtn.left = px + pw - 62; L->closebtn.top = py + 12;
    L->closebtn.right = px + pw - 14; L->closebtn.bottom = py + 58;

    pad = 18; gap = 16;
    colw = (pw - pad * 2 - gap) / 2;

    /* 搜索框略收窄，给右侧冷冻列排序控件留位 */
    L->search.left = px + pw / 2 - min(215,pw/4); L->search.top = py + 62;
    L->search.right = px + pw / 2 + min(215,pw/4); L->search.bottom = py + 62 + 34;

    /* 冷冻列排序控件：与存储箱列右边缘对齐，位于搜索行 */
    L->sortdir.right = px + pw - pad;
    L->sortdir.left = L->sortdir.right - 28;
    L->sortdir.top = L->search.top + 4;
    L->sortdir.bottom = L->search.bottom - 4;
    L->sortbtn.right = L->sortdir.left - 6;
    L->sortbtn.left = L->sortbtn.right - 119;
    L->sortbtn.top = L->search.top + 4;
    L->sortbtn.bottom = L->search.bottom - 4;

    L->search.right=min(L->search.right,L->sortbtn.left-12);
    y = L->search.bottom + 12;
    {
        int c;
        for (c = 0; c < 2; c++) {
            int cx0 = px + pad + c * (colw + gap);
            L->colhead[c].left = cx0; L->colhead[c].top = y;
            L->colhead[c].right = cx0 + colw; L->colhead[c].bottom = y + 38;
            /* 全选/取消小按钮（表头右侧） */
            L->selclr[c].right = cx0 + colw - 4; L->selclr[c].left = cx0 + colw - 52;
            L->selclr[c].top = y + 7; L->selclr[c].bottom = y + 31;
            L->selall[c].right = cx0 + colw - 58; L->selall[c].left = cx0 + colw - 106;
            L->selall[c].top = y + 7; L->selall[c].bottom = y + 31;
            /* 列表区 */
            L->list[c].left = cx0; L->list[c].right = cx0 + colw;
            L->list[c].top = y + 44;
            L->list[c].bottom = py + ph - 100;
            /* 批量按钮 */
            L->batch[c].left = cx0 + colw / 2 - 78;
            L->batch[c].right = cx0 + colw / 2 + 78;
            L->batch[c].top = py + ph - 88;
            L->batch[c].bottom = py + ph - 48;
        }
    }
    L->status.left = px + pad; L->status.right = px + pw - pad;
    L->status.top = py + ph - 40; L->status.bottom = py + ph - 8;
    L->visible = (L->list[0].bottom - L->list[0].top) / UI_ROW_H;
    if (L->visible < 1) L->visible = 1;
}

/* ---------------- 过滤 ---------------- */
static int ui_wchar_lower(int c)
{
    if (c >= 'A' && c <= 'Z') return c + 32;
    return c;
}

/* 大小写不敏感（ASCII）子串匹配 */
static int ui_wcontains(const wchar_t *hay, const wchar_t *needle)
{
    int i, j, n = (int)wcslen(hay), m = (int)wcslen(needle);
    if (m == 0) return 1;
    if (m > n) return 0;
    for (i = 0; i + m <= n; i++) {
        for (j = 0; j < m; j++)
            if (ui_wchar_lower(hay[i + j]) != ui_wchar_lower(needle[j])) break;
        if (j == m) return 1;
    }
    return 0;
}

static int ui_match(int idx)
{
    wchar_t idbuf[24];
    if (!ui_search[0]) return 1;
    if (ui_wcontains(ui_rows[idx].name, ui_search)) return 1;
    /* 编号十进制子串 */
    {
        long long v = (long long)ui_rows[idx].id;
        int p = 24, neg = 0;
        unsigned long long uv;
        idbuf[--p] = 0;
        if (v < 0) { neg = 1; uv = (unsigned long long)(-v); } else uv = (unsigned long long)v;
        do { idbuf[--p] = (wchar_t)('0' + uv % 10); uv /= 10; } while (uv);
        if (neg) idbuf[--p] = '-';
        return ui_wcontains(idbuf + p, ui_search);
    }
}

/* 把某一列（frozen 0/1）过滤后的 ui_rows 下标写入 out，返回数量 */
#include "sort_list.h"
static int ui_filter(int col, int *out, int maxout)
{
    int i, n = 0;
    for (i = 0; i < ui_count && i < 2048; i++) {
        int frozen = ui_rows[i].frozen ? 1 : 0;
        if (frozen != col) continue;
        if (!ui_match(i)) continue;
        if (n < maxout) out[n] = i;
        n++;
    }
    if(col&&n<=maxout)sorted_indices(out,n);
    return n;
}

static int ui_col_count_total(int col)
{
    int i, n = 0;
    for (i = 0; i < ui_count && i < 2048; i++)
        if ((ui_rows[i].frozen ? 1 : 0) == col) n++;
    return n;
}

static void ui_clamp_scroll(int col, int total, int visible)
{
    int mx = total - visible;
    if (mx < 0) mx = 0;
    if (ui_scroll[col] > mx) ui_scroll[col] = mx;
    if (ui_scroll[col] < 0) ui_scroll[col] = 0;
}

/* ---------------- 选中集合（按 id） ---------------- */
static int ui_idsel(int64_t id)
{
    int i;
    for (i = 0; i < ui_sel_n; i++)
        if (ui_sel_ids[i] == id) return 1;
    return 0;
}

static void ui_idsel_add(int64_t id)
{
    if (ui_idsel(id)) return;
    if (ui_sel_n < 2048) ui_sel_ids[ui_sel_n++] = id;
}

static void ui_idsel_del(int64_t id)
{
    int i;
    for (i = 0; i < ui_sel_n; i++) {
        if (ui_sel_ids[i] == id) {
            ui_sel_ids[i] = ui_sel_ids[--ui_sel_n];
            return;
        }
    }
}

/* 清掉已不在名单里的 id（猫被删除时选择不残留） */
static void ui_sel_prune(void)
{
    int i, j, keep;
    for (i = 0; i < ui_sel_n; ) {
        keep = 0;
        for (j = 0; j < ui_count && j < 2048; j++) {
            if (!ui_rows[j].locked && ui_rows[j].id == ui_sel_ids[i]) { keep = 1; break; }
        }
        if (keep) i++;
        else ui_sel_ids[i] = ui_sel_ids[--ui_sel_n];
    }
}

/* ui_current 有效性维护：仅当 ui_current 是本界面设置的时候才清理。
   该猫被冻结、从名单消失、或被取消选择时清 0。 */
static void ui_sync_current(void)
{
    int i;
    if (!ui_owned || ui_current == 0) return;
    for (i = 0; i < ui_count && i < 2048; i++) {
        if (ui_rows[i].id == ui_current) {
            if (ui_rows[i].locked || ui_rows[i].frozen || !ui_idsel(ui_current)) {
                ui_current = 0;
                ui_owned = 0;
            }
            return;
        }
    }
    ui_current = 0;
    ui_owned = 0;
}

/* ---------------- 命中测试 ---------------- */
static int ui_pt(RECT r, int x, int y)
{
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

/* 返回元素 id；行命中时经 rowcol / rowvis 传出列与可见序号 */
static int ui_hit_id(int x, int y, int *rowcol, int *rowvis)
{
    UI_Layout L;
    if (ui_w <= 0 || ui_h <= 0) return UI_ID_NONE;
    ui_layout(ui_w, ui_h, &L);
    if ((!ui_open || !ui_pt(L.panel,x,y)) && ui_current != 0 && ui_pt(L.ice, x, y)) return UI_ID_ICE;
    if (!ui_hide_entry && (!ui_open || !ui_pt(L.panel,x,y)) && ui_pt(L.entry, x, y)) return UI_ID_ENTRY;
    if (!ui_open) return UI_ID_NONE;
    if (!ui_pt(L.panel, x, y)) return UI_ID_NONE;
    if (ui_pt(L.closebtn, x, y)) return UI_ID_CLOSE;
    if(ui_pt(L.sortbtn,x,y))return UI_ID_SORTBTN;
    if(ui_pt(L.sortdir,x,y))return UI_ID_SORTDIR;
    if(sort_menu){for(int i=0;i<12;i++)if(ui_pt(sort_item(&L,i),x,y))return UI_ID_SORTITEM+i;return UI_ID_SORTMENU;}
    if (ui_pt(L.search, x, y)) return UI_ID_SEARCH;
    {
        int c;
        for (c = 0; c < 2; c++) {
            if (ui_pt(L.selall[c], x, y)) return c ? UI_ID_SELALL1 : UI_ID_SELALL0;
            if (ui_pt(L.selclr[c], x, y)) return c ? UI_ID_SELCLR1 : UI_ID_SELCLR0;
            if (ui_pt(L.batch[c], x, y)) return c ? UI_ID_BATCH1 : UI_ID_BATCH0;
            if (ui_pt(L.list[c], x, y)) {
                int vis = (y - L.list[c].top) / UI_ROW_H;
                if (vis >= 0 && vis < L.visible) {
                    if (rowcol) *rowcol = c;
                    if (rowvis) *rowvis = vis;
                    return (c ? UI_ID_ROW1 : UI_ID_ROW0) + vis;
                }
                return UI_ID_PANEL;
            }
        }
    }
    return UI_ID_PANEL;
}

static int ui_hit(int x, int y)
{
    return ui_hit_id(x, y, 0, 0) != UI_ID_NONE;
}

/* ---------------- 消息处理 ---------------- */
static void ui_do_batch(int col)
{
    /* col 0 = 家园批量冷冻，1 = 存储箱批量解冻 */
    static int64_t ids[2048];
    int i, n = 0;
    int idxbuf[2048];
    int total = ui_filter(col, idxbuf, 2048);
    for (i = 0; i < total; i++) {
        int idx = idxbuf[i];
        if (!ui_rows[idx].locked && ui_idsel(ui_rows[idx].id) && n < 2048)
            ids[n++] = ui_rows[idx].id;
    }
    if (n > 0) {
        ui_submit(col == 0 ? 1 : 0, ids, n);
        /* 提交后清掉本列选择 */
        for (i = 0; i < total; i++) ui_idsel_del(ui_rows[idxbuf[i]].id);
    }
}

static void ui_sel_all(int col, int on)
{
    int idxbuf[2048];
    int i, total = ui_filter(col, idxbuf, 2048);
    for (i = 0; i < total; i++) {
        if (on && !ui_rows[idxbuf[i]].locked) ui_idsel_add(ui_rows[idxbuf[i]].id);
        else    ui_idsel_del(ui_rows[idxbuf[i]].id);
    }
}

static int ui_msg(UINT msg, WPARAM wp, LPARAM lp)
{
    int x, y;
    switch (msg) {
    case WM_MOUSEMOVE:
        ui_mx = (int)(short)LOWORD(lp);
        ui_my = (int)(short)HIWORD(lp);
        return ui_hit(ui_mx, ui_my);

    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        x = (int)(short)LOWORD(lp);
        y = (int)(short)HIWORD(lp);
        ui_mx = x; ui_my = y;
        {
            int rowcol = -1, rowvis = -1;
            int id = ui_hit_id(x, y, &rowcol, &rowvis);
            UI_Layout L;
            if (id == UI_ID_NONE) { ui_focus = 0; return 0; }
            ui_layout(ui_w, ui_h, &L);
            if(id>=UI_ID_SORTITEM&&id<UI_ID_SORTITEM+12){sort_mode=id-UI_ID_SORTITEM;sort_menu=0;ui_scroll[1]=0;return 1;}
            if(id==UI_ID_SORTBTN){sort_menu=!sort_menu;ui_focus=0;return 1;}
            sort_menu=0;
            if(id==UI_ID_SORTDIR){sort_up=!sort_up;ui_scroll[1]=0;return 1;}
            if(id==UI_ID_SORTMENU)return 1;
            switch (id) {
            case UI_ID_ENTRY:
                ui_open = !ui_open;ui_current=0;ui_owned=0;
                
                ui_focus = 0;
                return 1;
            case UI_ID_ICE:
                if (ui_current != 0 && !ui_current_locked && (ui_open || ui_current==ui_detail)) {
                    int64_t one = ui_current;
                    from_detail=!ui_open;ui_submit(1, &one, 1);from_detail=0;
                    
                }
                return 1;
            case UI_ID_CLOSE:
                ui_open = 0;
                ui_focus = 0;
                
                return 1;
            case UI_ID_SEARCH:
                
                ui_focus = 1;
                return 1;
            case UI_ID_SELALL0: ui_sel_all(0, 1);  return 1;
            case UI_ID_SELALL1: ui_sel_all(1, 1);  return 1;
            case UI_ID_SELCLR0: ui_sel_all(0, 0);  return 1;
            case UI_ID_SELCLR1: ui_sel_all(1, 0);  return 1;
            case UI_ID_BATCH0: ui_do_batch(0);  return 1;
            case UI_ID_BATCH1: ui_do_batch(1);  return 1;
            case UI_ID_PANEL:
                ui_focus = 0;
                return 1;
            default:
                if (id >= UI_ID_ROW0 && id < UI_ID_ROW0 + 1000) {
                    /* 家园列行：切换选中，并联动 ui_current */
                    int idxbuf[2048];
                    int total = ui_filter(0, idxbuf, 2048);
                    int real = rowvis + ui_scroll[0];
                    if (real < total) {
                        int idx = idxbuf[real];
                        if(ui_rows[idx].locked)return 1;
                        if (!ui_idsel(ui_rows[idx].id)) {
                            ui_idsel_add(ui_rows[idx].id);
                            ui_current = ui_rows[idx].id;
                            ui_owned = 1;
                        } else {
                            ui_idsel_del(ui_rows[idx].id);
                            if (ui_owned && ui_current == ui_rows[idx].id) {
                                ui_current = 0;
                                ui_owned = 0;
                            }
                        }
                    }
                    ui_focus = 0;
                    return 1;
                }
                if (id >= UI_ID_ROW1 && id < UI_ID_ROW1 + 1000) {
                    int idxbuf[2048];
                    int total = ui_filter(1, idxbuf, 2048);
                    int real = rowvis + ui_scroll[1];
                    if (real < total) {
                        int idx = idxbuf[real];
                        if(ui_rows[idx].locked)return 1;
                        if (!ui_idsel(ui_rows[idx].id))
                            ui_idsel_add(ui_rows[idx].id);
                        else
                            ui_idsel_del(ui_rows[idx].id);
                    }
                    ui_focus = 0;
                    return 1;
                }
                ui_focus = 0;
                return 1;
            }
        }

    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        x = (int)(short)LOWORD(lp);
        y = (int)(short)HIWORD(lp);
        return ui_hit(x, y);   /* 面板区域内吞掉，避免误触游戏 */

    case WM_MOUSEWHEEL:
        if (!ui_open) return 0;
        x = (int)(short)LOWORD(lp);
        y = (int)(short)HIWORD(lp);
        {
            UI_Layout L;
            int c, d = (int)(short)HIWORD(wp);
            ui_layout(ui_w, ui_h, &L);
            for (c = 0; c < 2; c++) {
                if (ui_pt(L.list[c], x, y)) {
                    int idxbuf[2048];
                    int total = ui_filter(c, idxbuf, 2048);
                    ui_scroll[c] -= (d / 120) * 3;
                    ui_clamp_scroll(c, total, L.visible);
                    return 1;
                }
            }
            return ui_pt(L.panel, x, y) ? 1 : 0;
        }

    case WM_CHAR:
        if (!ui_focus || !ui_open) return 0;
        {
            wchar_t ch = (wchar_t)wp;
            int len = (int)wcslen(ui_search);
            if (ch == 8) {  /* 退格 */
                if (len > 0) ui_search[len - 1] = 0;
                return 1;
            }
            if (ch == 27 || ch == 13) {  /* ESC / 回车：取消聚焦 */
                ui_focus = 0;
                return 1;
            }
            if (ch >= 32 && len < 63) {
                ui_search[len] = ch;
                ui_search[len + 1] = 0;
                ui_scroll[0] = ui_scroll[1] = 0;
                return 1;
            }
            return 1;
        }
    }
    return 0;
}

/* ---------------- 绘制 ---------------- */
static void ui_draw_button(HDC dc, RECT r, const wchar_t *text,
                           COLORREF fill, COLORREF ink, int hover, int px, int dark)
{
    (void)ink;(void)fill;(void)dark;
    int x=r.left,y=r.top,w=r.right-x,h=r.bottom-y;
    if(hover)InflateRect(&r,2,1);
    COLORREF color=hover?UI_INK_SOFT:UI_INK;
    if(w>90){
        POINT loop[]={{x+8,y+12},{x+21,y+4},{x+w/2,y+1},{x+w-24,y+4},{x+w-6,y+10},{x+w-2,y+22},{x+w-12,y+h-6},{x+w/2,y+h-1},{x+20,y+h-4},{x+3,y+24},{x+8,y+12},{x+25,y+7}};
        HPEN pen=CreatePen(PS_SOLID,hover?2:3,color);HGDIOBJ old=SelectObject(dc,pen);Polyline(dc,loop,12);SelectObject(dc,old);DeleteObject(pen);
    }else stroke(dc,x+6,y+h-3,x+w-7,y+h-4,color,hover?2:1);
    ui_textc(dc,text,r,color,ui_font(px+(hover?2:0),1));
}

static void ui_draw_row(HDC dc, RECT r, int idx, int col, int hover)
{
    int sel=!ui_rows[idx].locked&&ui_idsel(ui_rows[idx].id);
    wchar_t idbuf[24];
    int bx = r.left + 8;
    int by = r.top + (r.bottom - r.top) / 2;
    if(hover&&!ui_rows[idx].locked)stroke(dc,bx+70,by+14,r.right-95,by+10,RGB(120,100,73),2);
    if(sel){
        stroke(dc,bx-1,by,bx+6,by+7,UI_INK,4);
        stroke(dc,bx+6,by+7,bx+19,by-12,UI_INK,4);
        stroke(dc,bx+5,by+5,bx+16,by-10,UI_INK,2);
    }
    if(ui_rows[idx].locked){ui_fill(dc,bx+3,by-1,10,3,UI_GRAY_TX);ui_text(dc,ui_rows[idx].locked==2?L"待保存":L"未确认",r.right-125,by-8,UI_GRAY_TX,ui_font(13,0));}
    ui_cat_mark(dc,bx+44,by,col);
    /* 名字 */
    {
        RECT tr;
        HGDIOBJ of;
        tr.left = bx + 70; tr.top = r.top; tr.right = r.right - (ui_rows[idx].locked?135:90); tr.bottom = r.bottom;
        of = SelectObject(dc, ui_font(18, sel));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, UI_INK);
        if(!ink_name(dc,ui_rows[idx].name,tr,UI_INK))DrawTextW(dc, ui_rows[idx].name, -1, &tr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, of);
    }
    /* 编号 */
    {
        long long v = (long long)ui_rows[idx].id;
        int p = 24;
        unsigned long long uv;
        RECT tr;
        idbuf[--p] = 0;
        if (v < 0) uv = (unsigned long long)(-v); else uv = (unsigned long long)v;
        do { idbuf[--p] = (wchar_t)('0' + uv % 10); uv /= 10; } while (uv);
        if (v < 0) idbuf[--p] = '-';
        tr.left = r.right - 76; tr.top = r.top; tr.right = r.right - 8; tr.bottom = r.bottom;
        ui_textc(dc, idbuf + p, tr, UI_GRAY_TX, ui_font(13, 0));
    }
    /* 冷冻行加小雪花 */

}

#include "profile_ui.h"
static void ui_paint(HDC dc, int w, int h)
{
    UI_Layout L;
    int hover_id;
    int hc = -1, hv = -1;
    ui_w = w; ui_h = h;

    /* 维护 ui_current（仅清理 ui 侧自己设置的值），并清掉已消失猫的选中 */
    ui_sel_prune();
    ui_sync_current();
    if(!ui_open){ui_owned=0;ui_current=0;for(int j=0;j<ui_count;j++)if(ui_rows[j].id==ui_detail&&!ui_rows[j].frozen)ui_current=ui_detail;}
    ui_current_locked=1;
    for(int j=0;j<ui_count;j++)if(ui_rows[j].id==ui_current&&!ui_rows[j].frozen)ui_current_locked=ui_rows[j].locked;

    /* 色键清屏 */
    ui_fill(dc, 0, 0, w, h, UI_KEY_COLOR);

    ui_layout(w, h, &L);
    hover_id = ui_hit_id(ui_mx, ui_my, &hc, &hv);

    /* 冰块猫头按钮（有选中猫才显示）—— cryo_icon(freeze=1) */
    if (ui_current != 0) {
        ui_stamp(dc,L.ice,hover_id==UI_ID_ICE,1);
        if(ui_current_locked)ui_textc(dc,L"未确认",L.ice,UI_INK,ui_font(14,1));
    }

    /* 冰箱入口（常显）—— cryo_icon(freeze=0) */
    if(!ui_hide_entry)ui_stamp(dc,L.entry,hover_id==UI_ID_ENTRY,0);

    if (ui_open) {
        journal_sheet(dc,L.panel);
        int mid=(L.panel.left+L.panel.right)/2;
        int top=L.list[0].top;
        for(int i=0;i<=L.visible;i++){
            int y=top+i*UI_ROW_H;
            stroke(dc,L.panel.left+16,y,L.panel.right-16,y+(i%3==0),RGB(126,119,101),1);
        }
        for(int c=0;c<2;c++)stroke(dc,L.list[c].left+30,top-3,L.list[c].left+29,top+L.visible*UI_ROW_H,RGB(152,100,82),1);
        stroke(dc,mid-1,top-40,mid+1,top+L.visible*UI_ROW_H,RGB(118,101,78),1);
        stroke(dc,mid-95,L.title.bottom-4,mid+97,L.title.bottom-6,UI_INK,2);
        /* 标题 + 装饰 */
        ui_textc(dc, L"猫咪存储", L.title, UI_INK, ui_font(27, 1));
        if(kitten.n)ink_shape(dc,&kitten,L.panel.left+46,L.panel.top+30,36,1000,UI_INK);
        else ui_catface(dc, L.panel.left + 46, L.panel.top + 28, 12, UI_WHITE, UI_INK, 1);
        ui_snowflake(dc, L.panel.right - 84, L.panel.top + 28, 9, UI_INK, 1);
        /* 标题两侧小雪花 */
        ui_snowflake(dc, L.panel.left + 78, L.panel.top + 28, 6, UI_INK_SOFT, 1);

        /* CatStatusScreen.close: the original hand-lettered X. */

        draw_close(dc,L.closebtn,hover_id==UI_ID_CLOSE);

        /* 搜索框 */
        {
            stroke(dc,L.search.left,L.search.bottom-3,L.search.right,L.search.bottom-4,ui_focus?UI_INK:UI_GRAY_TX,ui_focus?2:1);
            if (ui_search[0]) {
                RECT tr = L.search;
                tr.left += 12; tr.right -= 12;
                {
                    HGDIOBJ of = SelectObject(dc, ui_font(14, 0));
                    SetBkMode(dc, TRANSPARENT);
                    SetTextColor(dc, UI_INK);
                    DrawTextW(dc, ui_search, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    SelectObject(dc, of);
                }
                if (ui_focus && (GetTickCount() / 500) % 2 == 0) {
                    int tw = ui_textw(dc, ui_search, ui_font(14, 0));
                    ui_fill(dc, L.search.left + 12 + tw + 1,
                            L.search.top + 4, 2, L.search.bottom - L.search.top - 16, UI_INK);
                }
            } else {
                ui_text(dc, L"搜索名字或编号…", L.search.left + 12,
                        L.search.top + 4, UI_GRAY_TX, ui_font(13, 0));
            }
        }

        /* 两列 */
        {
            int c;
            static const wchar_t *colname[2] = { L"家园", L"存储箱" };
            for (c = 0; c < 2; c++) {

                int total_rows, i;
                int idxbuf[2048];
                wchar_t cntbuf[48];

                total_rows = ui_filter(c, idxbuf, 2048);
                ui_clamp_scroll(c, total_rows, L.visible);

                /* 列头 */

                ui_cat_mark(dc,L.colhead[c].left+21,L.colhead[c].top+19,c);
                {
                    int total_c = ui_col_count_total(c);
                    cntbuf[0] = 0;
                    wcscat(cntbuf, colname[c]);
                    wcscat(cntbuf, L" ");
                    {
                        wchar_t nb[16];
                        int p = 16, v = total_c;
                        nb[--p] = 0;
                        if (v == 0) nb[--p] = '0';
                        while (v) { nb[--p] = (wchar_t)('0' + v % 10); v /= 10; }
                        wcscat(cntbuf, nb + p);
                    }
                    wcscat(cntbuf, L" 只");
                    ui_text(dc, cntbuf, L.colhead[c].left + 46,
                            L.colhead[c].top + 5, UI_INK, ui_font(15, 1));
                }
                /* 全选 / 取消 */
                ui_draw_button(dc, L.selall[c], L"全选", UI_WHITE, UI_INK,
                    hover_id == (c ? UI_ID_SELALL1 : UI_ID_SELALL0), 12, 0);
                ui_draw_button(dc, L.selclr[c], L"取消", UI_WHITE, UI_INK,
                    hover_id == (c ? UI_ID_SELCLR1 : UI_ID_SELCLR0), 12, 0);

                /* 列表行 */
                {
                    int save = SaveDC(dc);
                    HRGN clip = CreateRectRgn(L.list[c].left, L.list[c].top,
                                              L.list[c].right, L.list[c].bottom);
                    SelectClipRgn(dc, clip);
                    DeleteObject(clip);
                    for (i = 0; i < L.visible; i++) {
                        int real = i + ui_scroll[c];
                        RECT rr;
                        int idx;
                        int hovered = (hover_id == ((c ? UI_ID_ROW1 : UI_ID_ROW0) + i));
                        if (real >= total_rows) break;
                        idx = idxbuf[real];
                        rr.left = L.list[c].left + 2;
                        rr.right = L.list[c].right - 6;
                        rr.top = L.list[c].top + i * UI_ROW_H + 2;
                        rr.bottom = rr.top + UI_ROW_H - 4;
                        ui_draw_row(dc, rr, idx, c, hovered);
                    }
                    RestoreDC(dc, save);
                }
                /* 空列提示 */
                if (total_rows == 0) {
                    RECT er = L.list[c];
                    er.top += 10;
                    ui_textc(dc, c ? L"存储箱空空如也，喵~" : L"家里没有猫咪哦",
                             er, UI_GRAY_TX, ui_font(13, 0));
                    ui_catface(dc, (er.left + er.right) / 2, er.top + 70, 16,
                               UI_WHITE, UI_INK_SOFT, 1);
                }
                /* 滚动条（细长漫画豆） */
                if (total_rows > L.visible) {
                    int lh = L.list[c].bottom - L.list[c].top;
                    int bh = lh * L.visible / total_rows;
                    int bx2 = L.list[c].right - 4;
                    int byy, mx = total_rows - L.visible;
                    if (bh < 20) bh = 20;
                    byy = L.list[c].top + (mx ? ui_scroll[c] * (lh - bh) / mx : 0);
                    ui_rr(dc, (RECT){bx2, byy, bx2 + 4, byy + bh}, 3,
                          UI_INK_SOFT, UI_INK, 1, 0);
                }

                /* 批量按钮：冷冻=黑底白字（入冰），解冻=白底黑字（回暖） */
                if (c == 0)
                    ui_draw_button(dc, L.batch[c], L"冷冻 →",
                        UI_INK, UI_INK, hover_id == UI_ID_BATCH0, 15, 1);
                else
                    ui_draw_button(dc, L.batch[c], L"← 解冻",
                        UI_WHITE, UI_INK, hover_id == UI_ID_BATCH1, 15, 0);
            }
        }

        /* 状态栏 */
        {
            HPEN hp = CreatePen(PS_SOLID, 1, ui_mix(UI_INK, UI_PANEL, 0.55f));
            HGDIOBJ op = SelectObject(dc, hp);
            MoveToEx(dc, L.status.left, L.status.top - 4, NULL);
            LineTo(dc, L.status.right, L.status.top - 4);
            SelectObject(dc, op);
            DeleteObject(hp);
            if (ui_status[0]) {
                HGDIOBJ of = SelectObject(dc, ui_font(12, 0));
                RECT tr = L.status;
                if(w>950){tr.right-=220;ui_text(dc,L"右键查看猫咪资料",tr.right+16,tr.top+4,UI_GRAY_TX,ui_font(12,0));}
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, UI_GRAY_TX);
                DrawTextW(dc, ui_status, -1, &tr,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                SelectObject(dc, of);
            } else {
                ui_text(dc, L"点冰箱图标开关面板 · 点击行选择猫咪 · 冰块按钮冷冻当前猫",
                        L.status.left, L.status.top + 2, UI_GRAY_TX, ui_font(12, 0));
            }
        }
    }

    if(ui_open)sort_draw(dc,&L,hover_id);
    if(ui_open&&card_id)paint_card(dc);

}

#endif /* CRYO_UI_H */
