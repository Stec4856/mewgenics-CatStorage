static RECT card_bounds(void){
    int w=min(ui_w-40,720),h=min(ui_h-32,540);int x=(ui_w-w)/2,y=(ui_h-h)/2;return (RECT){x,y,x+w,y+h};
}
static RECT card_close(void){RECT r=card_bounds();return (RECT){r.right-58,r.top+12,r.right-16,r.top+54};}
static void profile_click(int x,int y){
    if(!ui_open)return;
    if(card_id){card_id=0;return;}
    int col=-1,row=-1,ids[2048];ui_hit_id(x,y,&col,&row);if(col<0||row<0)return;
    int n=ui_filter(col,ids,2048),at=row+ui_scroll[col];if(at<0||at>=n)return;
    if(!TryAcquireSRWLockExclusive(&gate))return;
    if(view_epoch==epoch&&!job.n){
        card_id=ui_rows[ids[at]].id;inspect_request=card_id;inspect_result=0;inspect_epoch=epoch;
        ui_focus=0;memset(&shown_profile,0,sizeof shown_profile);
    }
    ReleaseSRWLockExclusive(&gate);
}
static void paint_card(HDC dc){
    int idx=0;while(idx<ui_count&&ui_rows[idx].id!=card_id)idx++;
    if(idx==ui_count){card_id=0;return;}
    RECT r=card_bounds();int w=r.right-r.left,h=r.bottom-r.top,x=r.left+24,y=r.top+14;
    int step=(h-68)/11;int font=step>=36?16:12;
    ui_rr(dc,r,14,UI_PANEL,UI_INK,3,1);
    ui_cat_mark(dc,x+14,y+17,ui_rows[idx].frozen);
    RECT close=card_close();draw_close(dc,close,ui_pt(close,ui_mx,ui_my));
    wchar_t text[180];swprintf(text,180,L"%ls   #%lld",ui_rows[idx].name,(long long)card_id);
    RECT title={x+46,y,r.right-65,y+38};ui_textc(dc,text,title,UI_INK,ui_font(17,1));
    y+=43;stroke(dc,x,y,r.right-25,y,UI_INK,2);
    if(shown_profile.valid!=1){ui_textc(dc,shown_profile.valid<0?L"这份档案的格式暂不支持":L"正在读取档案…",r,UI_GRAY_TX,ui_font(font,0));return;}
    const wchar_t *keys[]={L"力量",L"灵巧",L"体质",L"智力",L"速度",L"魅力",L"运气"};
    for(int i=0;i<7;i++){
        int a=x+(w-48)*i/7,b=x+(w-48)*(i+1)/7;
        ui_textc(dc,keys[i],(RECT){a,y,b,y+step},UI_GRAY_TX,ui_font(font,0));
        swprintf(text,180,L"%d",shown_profile.stats[i]);ui_textc(dc,text,(RECT){a,y+step,b,y+step*2},UI_INK,ui_font(font+2,1));
    }
    y+=step*2;
    const wchar_t *labels[]={L"主动技能",L"被动技能",L"其他特性"};
    for(int j=0;j<3;j++){
        stroke(dc,x,y,r.right-25,y,RGB(138,122,99),1);
        ui_textc(dc,labels[j],(RECT){x,y,r.right-25,y+step},UI_GRAY_TX,ui_font(font-1,1));y+=step;
        for(int i=0;i<(j?2:4);i++){
            int slot=(j?j*2+2:0)+i;skill_text(text,shown_profile.skills[slot],slot);
            int a=x+(i%2)*(w-48)/2,b=a+(w-48)/2,top=y+step*(i/2);
            RECT line={a,top,b,top+step};HFONT f=ui_font(font,0);if(ui_textw(dc,text,f)>b-a-6)f=ui_font(11,0);
            HGDIOBJ old=SelectObject(dc,f);SetTextColor(dc,UI_INK);SetBkMode(dc,TRANSPARENT);DrawTextW(dc,text,-1,&line,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,old);
        }
        y+=step*(j?1:2);
    }
    ui_textc(dc,L"只读档案   ·   右键或 Esc 返回",(RECT){x,y,r.right-25,r.bottom-5},UI_GRAY_TX,ui_font(12,0));
}
