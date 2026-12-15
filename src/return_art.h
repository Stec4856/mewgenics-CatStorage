/* CatStatusScreen.close uses an Edmundm X, not a standalone arrow.png.
 * Read its outline from the player's own SWF at runtime (Build 25143593). */
static POINT cross_pts[1024];static int cross_lengths[32],cross_n,cross_paths;
typedef struct { const unsigned char *p;int bit,limit,bad; } GlyphBits;
static int glyph_take(GlyphBits *b,int n,int sign){
    if(n<0||n>31||b->bit+n>b->limit){b->bad=1;return 0;}
    unsigned v=0;for(int i=0;i<n;i++){int at=b->bit++;v=v*2+((b->p[at/8]>>(7-at%8))&1);}
    if(sign&&n&&(v&(1u<<(n-1))))v|=~0u<<n;
    return (int)v;
}
static int glyph_add(int x,int y){
    if(cross_n>=1024||!cross_paths||x< -100000||x>100000||y< -100000||y>100000)return 0;
    cross_pts[cross_n++]=(POINT){x,y};cross_lengths[cross_paths-1]++;return 1;
}
static int glyph_shape(const unsigned char *src,int bytes){
    GlyphBits b={src,0,bytes*8,0};int fill=glyph_take(&b,4,0),ln=glyph_take(&b,4,0),x=0,y=0;
    while(!b.bad){
        if(!glyph_take(&b,1,0)){
            int flags=glyph_take(&b,5,0);if(!flags)return !b.bad&&cross_n>3;
            if(flags&16)return 0;
            if(flags&1){int bits=glyph_take(&b,5,0);if(bits>20||cross_paths>=32)return 0;
                x=glyph_take(&b,bits,1);y=glyph_take(&b,bits,1);cross_lengths[cross_paths++]=0;if(!glyph_add(x,y))return 0;}
            if(flags&2)glyph_take(&b,fill,0);if(flags&4)glyph_take(&b,fill,0);if(flags&8)glyph_take(&b,ln,0);
        }else{
            int straight=glyph_take(&b,1,0),bits=2+glyph_take(&b,4,0);
            if(straight){int both=glyph_take(&b,1,0),vertical=!both&&glyph_take(&b,1,0);
                if(!vertical)x+=glyph_take(&b,bits,1);if(vertical||both)y+=glyph_take(&b,bits,1);
                if(!glyph_add(x,y))return 0;
            }else{
                int a=x+glyph_take(&b,bits,1),c=y+glyph_take(&b,bits,1);
                int nx=a+glyph_take(&b,bits,1),ny=c+glyph_take(&b,bits,1);
                for(int t=1;t<=5;t++){int u=5-t;if(!glyph_add((u*u*x+2*u*t*a+t*t*nx)/25,(u*u*y+2*u*t*c+t*t*ny)/25))return 0;}
                x=nx;y=ny;
            }
        }
    }
    return 0;
}
static unsigned glyph16(const unsigned char *p){return p[0]+256u*p[1];}
static int load_close(FILE *f,int64_t base,DWORD n){
    if(n!=377685||_fseeki64(f,base+8+201808,SEEK_SET))return 0;
    unsigned char data[38693];if(fread(data,1,sizeof data,f)!=sizeof data)return 0;
    if(glyph16(data)!=6||data[2]!=0x84||data[4]!=30||memcmp(data+5,"EdmundMcMillen",14))return 0;
    unsigned count=glyph16(data+35);if(count!=248)return 0;
    unsigned char *offset=data+37;unsigned codes=glyph16(offset+count*2);
    if(codes+count*2>sizeof data-37)return 0;
    for(unsigned i=0;i<count;i++)if(glyph16(offset+codes+2*i)=='X'){
        unsigned start=glyph16(offset+i*2),end=glyph16(offset+i*2+2);
        if(start>=end||end>codes)return 0;
        cross_n=cross_paths=0;
        if(!glyph_shape(offset+start,end-start)){cross_n=0;return 0;}
        int x0=INT_MAX,y0=INT_MAX,x1=INT_MIN,y1=INT_MIN;
        for(int j=0;j<cross_n;j++){POINT q=cross_pts[j];x0=min(x0,q.x);x1=max(x1,q.x);y0=min(y0,q.y);y1=max(y1,q.y);}
        int span=max(x1-x0,y1-y0);if(span<1){cross_n=0;return 0;}
        for(int j=0;j<cross_n;j++){POINT *q=cross_pts+j;q->x=(q->x-x0)*1000/span+(span-x1+x0)*500/span;q->y=(q->y-y0)*1000/span+(span-y1+y0)*500/span;}
        return 1;
    }
    return 0;
}
static void draw_close(HDC dc,RECT r,int hover){
    int pad=hover?3:5;InflateRect(&r,-pad,-pad);POINT pts[1024];
    COLORREF col=hover?RGB(92,92,92):RGB(21,21,21);
    if(!cross_n){HPEN pen=CreatePen(PS_SOLID,4,col);HGDIOBJ old=SelectObject(dc,pen);MoveToEx(dc,r.left,r.top,NULL);LineTo(dc,r.right,r.bottom);MoveToEx(dc,r.right,r.top,NULL);LineTo(dc,r.left,r.bottom);SelectObject(dc,old);DeleteObject(pen);return;}
    for(int j=0;j<cross_n;j++)pts[j]=(POINT){r.left+cross_pts[j].x*(r.right-r.left)/1000,r.top+cross_pts[j].y*(r.bottom-r.top)/1000};
    HBRUSH fill=CreateSolidBrush(col);HGDIOBJ old=SelectObject(dc,fill),pen=SelectObject(dc,GetStockObject(NULL_PEN));PolyPolygon(dc,pts,cross_lengths,cross_paths);SelectObject(dc,pen);SelectObject(dc,old);DeleteObject(fill);
}
