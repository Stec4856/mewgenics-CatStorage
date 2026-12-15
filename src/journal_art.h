/* Reuse the game's own outlines at runtime, not embedded copies. */
typedef struct {POINT pts[1024];int lengths[32],paths,n,advance;} InkShape;
static InkShape ink_letters[128],kitten;
static int ink_em;
static void ink_store(InkShape *s){
    s->paths=cross_paths;s->n=cross_n;
    memcpy(s->pts,cross_pts,cross_n*sizeof(POINT));memcpy(s->lengths,cross_lengths,cross_paths*sizeof(int));
}
static void journal_load(FILE *f,int64_t font,int64_t ui,DWORD nf,DWORD nu){
    if(nf==377685&&!_fseeki64(f,font+8+201808,SEEK_SET)){
        unsigned char data[38693];
        if(fread(data,1,sizeof data,f)==sizeof data&&!memcmp(data+5,"EdmundMcMillen",14)&&glyph16(data+35)==248){
            unsigned char *off=data+37;unsigned codes=glyph16(off+496);
            if(codes+496+6+496<=sizeof data-37)for(int i=0;i<248;i++){
                unsigned ch=glyph16(off+codes+i*2),a=glyph16(off+i*2),z=glyph16(off+i*2+2);
                if(ch<32||ch>=127||z<=a||z>codes)continue;
                InkShape *s=ink_letters+ch;s->advance=glyph16(off+codes+496+6+i*2);
                cross_n=cross_paths=0;
                if(glyph_shape(off+a,z-a))ink_store(s);
            }
            for(int i=0;i<ink_letters['H'].n;i++)ink_em=max(ink_em,-ink_letters['H'].pts[i].y);
        }
    }
    if(nu==46298637&&!_fseeki64(f,ui+8+25394895,SEEK_SET)){
        unsigned char data[481];cross_n=cross_paths=0;
        if(fread(data,1,sizeof data,f)==sizeof data&&glyph16(data)==2660&&data[15]==0x10&&glyph_shape(data+15,sizeof data-15)){
            int x0=INT_MAX,x1=INT_MIN,y0=INT_MAX,y1=INT_MIN;
            for(int i=0;i<cross_n;i++){POINT q=cross_pts[i];x0=min(x0,q.x);x1=max(x1,q.x);y0=min(y0,q.y);y1=max(y1,q.y);}
            int span=max(x1-x0,y1-y0);
            if(span>0){for(int i=0;i<cross_n;i++){POINT *q=cross_pts+i;q->x=(2*q->x-x0-x1)*500/span;q->y=(2*q->y-y0-y1)*500/span;}ink_store(&kitten);}
        }
    }
    cross_n=cross_paths=0;
}
static void ink_shape(HDC dc,const InkShape *s,int x,int y,int px,int em,COLORREF col){
    POINT pts[1024];if(!s->n||em<1)return;
    for(int j=0;j<s->n;j++)pts[j]=(POINT){x+MulDiv(s->pts[j].x,px,em),y+MulDiv(s->pts[j].y,px,em)};
    HBRUSH b=CreateSolidBrush(col);HGDIOBJ ob=SelectObject(dc,b),op=SelectObject(dc,GetStockObject(NULL_PEN));
    PolyPolygon(dc,pts,s->lengths,s->paths);SelectObject(dc,op);SelectObject(dc,ob);DeleteObject(b);
}
static int ink_name(HDC dc,const wchar_t *name,RECT r,COLORREF col){
    if(!ink_em)return 0;
    int height=24,x=r.left,y=(r.top+r.bottom)/2+9;
    for(const wchar_t *p=name;*p;p++){
        if(*p>=127||(!ink_letters[*p].n&&*p!=' '))return 0;
        x+=*p==' '?6:MulDiv(ink_letters[*p].advance,height,ink_em)+1;
    }
    if(x>r.right-5)return 0;
    x=r.left;
    for(const wchar_t *p=name;*p;p++){
        const InkShape *s=ink_letters+*p;ink_shape(dc,s,x,y,height,ink_em,col);
        x+=*p==' '?6:MulDiv(s->advance,height,ink_em)+1;
    }
    return 1;
}
static void stroke(HDC dc,int x,int y,int a,int b,COLORREF c,int w){
    HPEN pen=CreatePen(PS_SOLID,w,c);HGDIOBJ old=SelectObject(dc,pen);MoveToEx(dc,x,y,NULL);LineTo(dc,a,b);SelectObject(dc,old);DeleteObject(pen);
}
/* Stable grain and torn edges. Generate once per size, never animate the paper. */
static void journal_sheet(HDC dc,RECT r){
    static HDC paper;static HBITMAP bm;static int width,height;
    int w=r.right-r.left,h=r.bottom-r.top;
    if(!paper)paper=CreateCompatibleDC(dc);
    if(!paper||w<10||h<10)return;
    if(width!=w||height!=h){
        BITMAPINFO bi={0};bi.bmiHeader.biSize=40;bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
        DWORD *pixels=NULL;HBITMAP next=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,(void**)&pixels,NULL,0);if(!next)return;
        SelectObject(paper,next);if(bm)DeleteObject(bm);bm=next;width=w;height=h;
        unsigned seed=333;
        for(int y=0;y<h;y++)for(int x=0;x<w;x++){
            seed=seed*1664525u+1013904223u;
            int left=3+(y/27*17%4)+max(0,10-abs(y-92)),right=6+(y/43*13%5)+max(0,12-abs(y-h+145));
            int top=3+(x/32*7%3)+max(0,7-abs(x-w/3)),bottom=7+(x/22*7%4)+max(0,9-abs(x-87));
            int edge=min(min(x-left,w-x-right),min(y-top,h-y-bottom));
            edge=min(edge,min(x+y-25,w-x+h-y-35));
            DWORD color=0x010203;
            if(edge>=0){
                int fold=abs(x-w/2),grain=(int)(seed>>28)-8;
                int shade=192+grain-max(0,28-edge)/2-max(0,16-fold)+(fold==3?13:0);
                if((seed&511)<5)shade-=24;
                if(y>h-56&&x>w-70&&w-x+h-y<70)shade-=28;
                color=(shade+9)*65536+(shade+1)*256+shade-18;
                if(edge<2)color=0x322d26;
            }else if(edge>=-4&&x>9&&y>9)color=0x433e34;
            pixels[y*w+x]=color;
        }
    }
    BitBlt(dc,r.left,r.top,w,h,paper,0,0,SRCCOPY);
}
