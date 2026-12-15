static int sort_mode,sort_up,sort_menu;
static const wchar_t *sort_labels[]={L"冷冻时间",L"ID",L"属性总和",L"力量",L"灵巧",L"体质",L"智力",L"速度",L"魅力",L"运气",L"主动数",L"被动数"};
static int64_t sort_value(const CatRow *r){
    if(sort_mode==0)return r->day;
    if(sort_mode==1)return r->id;
    if(!r->known)return -1;
    if(sort_mode==2){int sum=0;for(int i=0;i<7;i++)sum+=r->stats[i];return sum;}
    if(sort_mode<10)return r->stats[sort_mode-3];
    return sort_mode==10?r->active_count:r->passive_count;
}
static int compare_rows(const void *a,const void *b){
    CatRow *l=ui_rows+*(const int*)a,*r=ui_rows+*(const int*)b;
    int64_t x=sort_value(l),y=sort_value(r);
    if(x==y)return (l->id>r->id)-(l->id<r->id);
    if(x<0||y<0)return x<0?1:-1;
    return (x<y?-1:1)*(sort_up?1:-1);
}
static void sorted_indices(int *out,int n){
    static int order[2048],previous[2048],last_n=-1,mode=-1,up;
    static int64_t keys[2048],ids[2048];
    int dirty=n!=last_n||mode!=sort_mode||up!=sort_up;
    for(int i=0;i<n;i++){
        CatRow *r=ui_rows+out[i];int64_t key=sort_value(r);
        if(keys[i]!=key||ids[i]!=r->id||previous[i]!=out[i])dirty=1;
        keys[i]=key;ids[i]=r->id;previous[i]=out[i];
    }
    if(dirty){memcpy(order,out,sizeof(int)*n);qsort(order,n,sizeof(int),compare_rows);last_n=n;mode=sort_mode;up=sort_up;}
    memcpy(out,order,n*sizeof(int));
}
static RECT sort_item(const UI_Layout *l,int i){
    int w=min(120,(l->panel_w-48)/3),x=l->sortdir.right-3*w+i%3*w,y=l->sortdir.bottom+6+(i/3)*38;
    return (RECT){x,y,x+w,y+38};
}
static void sort_draw(HDC dc,UI_Layout *l,int hover){
    ui_textc(dc,sort_labels[sort_mode],l->sortbtn,hover==UI_ID_SORTBTN?UI_INK_SOFT:UI_INK,ui_font(14,1));
    stroke(dc,l->sortbtn.left,l->sortbtn.bottom,l->sortbtn.right,l->sortbtn.bottom-2,UI_INK,2);
    ui_textc(dc,sort_up?L"↑":L"↓",l->sortdir,UI_INK,ui_font(17,1));
    if(!sort_menu)return;
    RECT bg=sort_item(l,0);bg.right=l->sortdir.right;bg.bottom+=114;InflateRect(&bg,5,5);ui_rr(dc,bg,8,UI_PANEL,UI_INK,2,1);
    for(int i=0;i<12;i++){
        RECT q=sort_item(l,i);int active=sort_mode==i;
        if(active||hover==UI_ID_SORTITEM+i)ui_fill(dc,q.left,q.top,q.right-q.left,q.bottom-q.top,active?UI_INK:UI_WHITE);
        ui_textc(dc,sort_labels[i],q,active?UI_WHITE:UI_INK,ui_font(13,1));
    }
}
