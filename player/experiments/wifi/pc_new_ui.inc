// Use the active theme, its controls and localized strings. The viewfinder
// is private to PC Link and is never attached to a saved photo or history.
static bool pc_viewfinder(void)
{
    const pc_view *v=pc_status();
    if (v->phase!=PC_CAMERA) return false;
    if (diag_top) { uit_clear(TOP); diag_top=false; }
    invalidate(TOP);
    if (v->preview)
    {
        memcpy(utext_fb(TOP),v->preview,256*192*sizeof(uint16_t));
        gfx_dirty(TOP,0,0,256,192);
        for (int j=0;j<4;j++)
        {
            int left=j&1?208:47, top=j&2?176:15;
            rect(TOP,left-(j&1?15:0),top,17,2,RGB(255,255,255));
            rect(TOP,left,top-(j&2?15:0),2,17,RGB(255,255,255));
        }
    }
    else
    {
        rect(TOP,0,0,256,192,T->bg);
        text_center(TOP,FONT_16,4,57,248,v->camera_failed?"QR  /  !":"QR",T->text);
        text_center(TOP,FONT_12,4,92,248,v->inner?TX("안쪽 카메라","Inner camera"):TX("바깥쪽 카메라","Outer camera"),T->text);
        if (v->camera_failed) text_center(TOP,FONT_16,4,125,248,"Y   /   PIN",T->accent);
    }
    return true;
}

static void pc_keypad(const pc_view *v)
{
    char line[22], n[8]="--- ---";
    const link_pad *key=&v->pad;
    for (unsigned i=0;i<key->n && i<6;i++) n[i+i/3]=(char)('0'+key->digit[i]);
    rect(BOT,0,0,256,36,T->bg);
    pref_button(5,5,50,false,"B  <");
    text_center(BOT,FONT_16,58,5,137,n,T->text);
    snprintf(line,sizeof(line),"%us",(unsigned)v->seconds);
    text_right(BOT,FONT_12,199,9,48,line,T->sub);
    if (key->errors)
    {
        snprintf(line,sizeof(line),"PIN  !  %u / 3",(unsigned)key->errors);
        text_center(BOT,FONT_12,55,24,146,line,T->accent);
    }
    else text_center(BOT,FONT_12,55,24,146,"PC   >   PIN",T->sub);
    static const char *labels[]={"1","2","3","4","5","6","7","8","9","X  <","0","OK"};
    for (int i=0;i<12;i++)
    {
        int x=6+82*(i%3),y=38+38*(i/3);
        bool on=key->selected==i;
        rrect(BOT,x,y,78,34,on?T->accent:T->button);
        text_center(BOT,FONT_16,x,y+8,78,labels[i],on?T->btn_on_text:T->btn_text);
    }
}

static void draw_invitation(const pc_view *v)
{
    unsigned p=v->phase;
    char line[40];
    if (p==PC_PIN) { pc_keypad(v); return; }
    if (p==PC_DRAW)
    {
        text_center(BOT,FONT_12,5,32,246,TX("터치펜으로 여기에 그리세요","Write here with the stylus"),T->text);
        rrect(BOT,9,54,238,76,T->panel);
        for (unsigned j=0;j<7;j++)
        {
            int i=8+(int)j*34;
            rect(BOT,i+3,93,30,1,T->line);
        }
        for (unsigned i=0;v->trace && i<v->moves;i++)
            rect(BOT,(int)v->trace[i][0]-1,(int)v->trace[i][1]-1,3,3,T->accent);
        rect(BOT,10,140,236,6,T->line);
        if (v->moves) rect(BOT,10,140,(int)v->moves*236/256,6,T->accent);
        snprintf(line,sizeof(line),"%u%%",(unsigned)v->moves*100/256);
        text_center(BOT,FONT_12,78,168,100,line,T->text);
        pref_button(5,164,76,false,TX("B 취소","B Cancel"));
        return;
    }
    if (p==PC_OFFER)
    {
        text_center(BOT,FONT_12,5,27,246,TX("PC 찾는 중","Finding your PC"),T->text);
        for (unsigned i=0;!v->search_target && i<v->offered && i<6;i++)
        {
            pc_ip_text(line,sizeof(line),v->candidates[i]);
            pref_button(5+123*(i%2),50+35*(i/2),119,i==v->picked,line);
        }
        if (v->search_target || !v->offered)
        {
            text_center(BOT,FONT_16,5,65,246,"QR  /  PIN",T->text);
            pc_ip_text(line,sizeof(line),v->peer);
            text_center(BOT,FONT_12,5,100,246,v->search_target?line:"DSi-Music.exe",T->sub);
        }
        pref_button(5,164,76,false,TX("B 취소","B Cancel"));
        if (!v->search_target)
        {
            pref_button(89,164,76,false,"Y  IP");
            if (v->offered) pref_button(173,164,78,true,"A  PIN");
        }
        return;
    }
    if (p==PC_APPROVE)
    {
        text_center(BOT,FONT_12,4,40,248,TX("PC 승인 대기 중","Waiting for the PC"),T->text);
        snprintf(line,sizeof(line),"%03u  %03u",(unsigned)v->code/1000,(unsigned)v->code%1000);
        rrect(BOT,44,66,168,39,T->panel);
        text_center(BOT,FONT_16,44,77,168,line,T->text);
        pc_ip_text(line,sizeof(line),v->peer);
        text_center(BOT,FONT_12,4,122,248,line,T->sub);
        pref_button(5,164,76,false,TX("B 취소","B Cancel"));
        return;
    }
    if (p==PC_METHOD || p==PC_CAMERA)
    {
        if (p==PC_CAMERA)
        {
            text_center(BOT,FONT_16,4,39,248,v->inner?TX("안쪽 카메라","Inner camera"):TX("바깥쪽 카메라","Outer camera"),T->text);
            text_center(BOT,FONT_12,4,70,248,v->camera_failed?TX("A 재시도","A Retry"):
                        v->no_qr?TX("QR을 찾지 못했어요","No code found"):"DSi-Music.exe  /  QR",T->sub);
            snprintf(line,sizeof(line),"X   %s",v->inner?TX("바깥쪽 카메라","Outer camera"):TX("안쪽 카메라","Inner camera"));
            pref_button(48,105,160,false,line);
        }
        else
        {
            text_center(BOT,FONT_16,4,44,248,"DSi-Music.exe",T->text);
            text_center(BOT,FONT_12,4,74,248,"Wi-Fi   /   QR + PIN",T->sub);
            text_center(BOT,FONT_12,4,113,248,"A  QR     /     Y  PIN",T->text);
        }
        pref_button(5,164,76,false,TX("B 뒤로","B Back"));
        pref_button(89,164,76,false,"Y  PIN");
        pref_button(173,164,78,true,v->camera_failed && p==PC_CAMERA?TX("A 재시도","A Retry"):"A  QR");
        return;
    }
    const char *status=p==PC_REGISTERED?TX("등록 완료","Done"):
        p==PC_WRITE?TX("저장 실패","Save failed"):
        p==PC_KEEP?TX("카드를 PC에서 확인해 주세요","Check the card on the PC"):
        p==PC_WRONG?TX("번호가 다릅니다","PC verification failed"):
        TX("등록할 PC를 찾지 못했어요","PC not found");
    text_center(BOT,FONT_12,4,46,248,status,T->text);
    text_center(BOT,FONT_12,4,78,248,p==PC_KEEP?"SD  /  pairing.dat":p==PC_WRONG?"PIN   !   3 / 3":"DSi-Music.exe",T->sub);
    if (p==PC_REGISTERED) text_center(BOT,FONT_12,4,108,248,TX("PC에서 연결 대기를 켜세요","Start listening on the PC"),T->sub);
    if (!v->reconnecting)
    {
        if (p!=PC_KEEP && p!=PC_REGISTERED) pref_button(55,129,146,false,"X   QR / PIN");
        pref_button(5,164,76,false,TX("B 닫기","B Close"));
        if (p==PC_KEEP || p==PC_REGISTERED) pref_button(173,164,78,true,TX("A 연결","A Connect"));
    }
}
