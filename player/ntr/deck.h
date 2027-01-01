// The top screen follows the DSi player's 96px cover layout. Repaint
// only the horizontal bands whose contents changed.
static void paper(px *fb,int y,int h,bool lyrics)
{
#ifdef MUSIC_NTR
    const px *src=lyrics ? VRAM_D : VRAM_B;
    memcpy(fb+256*y,src+256*y,512*h);
#else
    (void)lyrics;
    box(fb,0,y,256,h,f->paper);
#endif
}

static px on_accent(void)
{
    unsigned a=f->focus;
    return (a&31)*3+((a>>5)&31)*6+(a>>10&31)>178 ? BLACK : PAPER;
}

static void status(px *fb,const ui_snapshot_t *s,bool lyrics)
{
    paper(fb,0,16,lyrics);
    char time[32];
    snprintf(time,sizeof(time),"%02u:%02u",s->hour,s->minute);
    label(fb,5,2,42,time,f->white);
    if (s->track_count)
    {
        if (s->state==UI_STATE_PLAYING)
            for (int i=0;i<8;i++) box(fb,46+i,3+i/2,1,10-2*(i/2),f->white);
        else if (s->state==UI_STATE_PAUSED)
            symbol(fb,42,2,PAUSED,f->white);
        else if (s->state==UI_STATE_BUFFERING)
            for (int i=0;i<3;i++) box(fb,44+4*i,8,2,2,f->white);
        else box(fb,46,4,8,8,f->white);
        snprintf(time,sizeof(time),"%u / %u",s->track_number,s->track_count);
        label(fb,58,2,89,time,f->white);
    }
    else label(fb,49,2,132,"DS Fliptune",f->white);
    if (s->shuffle) symbol(fb,165,1,MIX,f->white);
    if (s->repeat) symbol(fb,187,1,LOOP,f->white);
    if (s->repeat==UI_REPEAT_ONE)
    {
        box(fb,205,4,2,8,f->white);
        box(fb,203,5,2,1,f->white);
    }
    box(fb,222,3,23,10,f->white);
    box(fb,245,6,2,4,f->white);
    box(fb,223,4,21,8,f->focus);
    for (int i=0;i<s->battery && i<4;i++)
        box(fb,224+5*i,5,4,6,s->battery==1 ? P(0xff6046) : f->white);
    if (s->charging) box(fb,225,8,17,1,f->white);
}

static void title_panel(px *fb,const ui_snapshot_t *s)
{
    paper(fb,16,84,false);
    paper(fb,100,24,false);
    const px *art=s->cover;
#ifdef MUSIC_NTR
    if (!art) art=VRAM_B+256*192;
#endif
    if (art) for (int y=0;y<96;y++) memcpy(fb+(24+y)*256+8,art+y*96,192);
    const char *song=str_or(ds_display(s->title),s->no_card ? "DLDI" : TR("내 음악","My Music"));
    int n=ui_text_fit(song,130);
    char line[160];
    if (n>150) { n=150; while (((uint8_t)song[n]&192)==128) n--; }
    // Wrap at the last space if the rest still fits on the second line.
    int second=n;
    if (song[n] && song[n]!=' ')
    {
        int start=n;
        while (start>0 && song[start-1]!=' ') --start;
        if (start>1 && !song[start+ui_text_fit(song+start,130)]) n=second=start;
    }
    while (n>0 && song[n-1]==' ') --n;
    while (song[second]==' ') ++second;
    memcpy(line,song,n);
    line[n]=0;
    bool two=song[second]!=0;
    label(fb,116,two ? 28 : 34,130,line,f->ink);
    if (two) file_label(fb,116,44,130,song+second,f->ink);
    int divider=two ? 62 : 55;
    box(fb,116,divider,130,1,mix(f->paper,f->lit,10));
    int y=divider+6;
    if (s->no_card)
    {
        label(fb,116,y,130,TR("카드 읽기 실패","No storage"),f->ink);
        label(fb,116,y+16,130,TR("런처에서 확인","Check launcher"),f->lit);
    }
    else if (s->first_language)
    {
        label(fb,116,y,130,"Tap a language",f->ink);
        label(fb,116,y+16,130,"or press A.",f->lit);
    }
    else if (!s->rate)
    {
        label(fb,116,y,130,TR("목록에서 곡 선택","Choose a song"),f->ink);
        label(fb,116,y+16,130,TR("SELECT + ↑  검색","SELECT + Up   Find"),f->lit);
    }
    else
    {
        bool artist=s->artist && *s->artist,album=s->album && *s->album;
        if (!artist || !album) y+=5;
        if (artist) label(fb,116,y,130,ds_display(s->artist),f->ink);
        if (album) label(fb,116,artist ? y+16 : y,130,ds_display(s->album),f->lit);
        if (!artist && !album)
        {
            char order[36];
            snprintf(order,sizeof(order),TR("트랙 %02u","Track %02u"),s->track_number);
            label(fb,116,y,130,order,f->lit);
        }
    }
}

#ifdef MUSIC_NTR
static bool dawn, snow;
#define DAWN_TARGET px *
#define DAWN_SPAN(x,y,w,c) box(target,(x),(y),(w),1,(c))
#include "../common/dawn_2027.h"
#endif

static void tiny_meter(px *fb,const ui_snapshot_t *s)
{
    // Preserve the cover at the left.
#ifdef MUSIC_NTR
    for (int y=100;y<117;y++) memcpy(fb+y*256+114,VRAM_B+y*256+114,132*2);
    if (dawn || snow)
    {
        if (s->state==UI_STATE_PLAYING || s->state==UI_STATE_PAUSED)
        {
            if (snow) snow_village(fb,s->elapsed_ms/100);
            else dawn_harbour(fb,s->elapsed_ms/100);
        }
        for (int k=0;k<16;k++)
        {
            unsigned level=s->levels[k];
            if (!level) level=(k<8 ? s->meter_l : s->meter_r)/3;
            if (level) box(fb,117+k*8,115,level<6 ? (int)level : 6,1,level>10 ? f->hot : f->mid);
        }
        return;
    }
#else
    box(fb,114,100,132,17,f->paper);
#endif
    for (int k=0;k<16;k++)
    {
        int h=s->levels[k]/2;
        if (!s->levels[k] && (s->meter_l || s->meter_r))
        {
#ifdef MUSIC_NTR
            if (!visual)
#endif
                h=k<8 ? (s->meter_l>k*4 ? 5 : 0) : s->meter_r>(15-k)*4 ? 5 : 0;
        }
        px c=mix(f->lit,f->paper,19);
        box(fb,117+k*8,113,6,1,c);
        for (int j=0;j<h;j+=3) box(fb,117+k*8,112-j,6,2,j>=12 ? f->hot : f->mid);
    }
}

static void time_line(px *fb,const ui_snapshot_t *s)
{
    paper(fb,124,30,false);
    unsigned sec=s->elapsed_ms/1000,total=s->duration_ms/1000;
    int width=music_progress(s->elapsed_ms,s->duration_ms,240);
    if (width)
    {
        box(fb,8,128,width,6,f->focus);
        box(fb,8,129,width,2,mix(f->focus,PAPER,13));
    }
    char text[28];
    snprintf(text,sizeof(text),"%u:%02u",sec/60,sec%60);
    label(fb,8,138,72,text,f->ink);
    snprintf(text,sizeof(text),"%u:%02u",total/60,total%60);
    int w=ui_text_width(text);
    label(fb,248-w,138,w,text,f->lit);
    snprintf(text,sizeof(text),"%u",s->volume);
    int x=(256-60-ui_text_width(text))/2;
    symbol(fb,x,137,s->volume ? SPEAKER : MUTED,f->lit);
    int lit=(s->volume*8+UI_VOLUME_MAX-1)/UI_VOLUME_MAX;
    for (int i=0;i<8;++i)
    {
        int h=3+i;
        box(fb,x+18+i*5,149-h,3,h,i<lit ? f->focus : mix(f->paper,f->lit,10));
    }
    label(fb,x+60,138,24,text,f->lit);
}

static void details(px *fb,const ui_snapshot_t *s)
{
    paper(fb,154,38,false);
    char text[100];
    if (s->scan_seen)
        snprintf(text,sizeof(text),TR("목록 읽는 중   %lu","Reading folder   %lu"),(unsigned long)s->scan_seen);
    else if (s->message && *s->message) snprintf(text,sizeof(text),"%s",s->message);
    else if (s->rate)
    {
        if (s->kbps && s->codec && !strcmp(s->codec,"MP3"))
            snprintf(text,sizeof(text),"MP3     %ukbps     %u.%u kHz",s->kbps,(unsigned)s->rate/1000,(unsigned)s->rate/100%10);
        else snprintf(text,sizeof(text),"%s     %u bit     %u.%u kHz     %s",s->codec,s->bits,
                      (unsigned)s->rate/1000,(unsigned)s->rate/100%10,s->channels==1 ? "Mono" : "Stereo");
    }
    else snprintf(text,sizeof(text),"%s",TR("A  열기     B  상위 폴더","A  Open      B  Up"));
    label(fb,12,158,232,text,f->ink);
    if (s->rate)
    {
        if (s->favorite) symbol(fb,12,172,STAR,P(0xeb9e22));
        file_label(fb,s->favorite ? 32 : 12,173,s->favorite ? 212 : 232,ds_display(s->file),f->lit);
    }
    else label(fb,12,173,232,TR("SELECT + Y  테마 변경","SELECT + Y   Theme"),f->lit);
}

static void upper_deck(const ui_snapshot_t *s,ui_target_t *t,unsigned c)
{
    px *fb=t->top;
    if (c&(UI_CHANGED_STATE|UI_CHANGED_CLOCK|UI_CHANGED_TRACK))
    {
        status(fb,s,false);
        mark(&t->top_dirty,0,16);
    }
    if (c&UI_CHANGED_TRACK)
    {
        title_panel(fb,s);
        mark(&t->top_dirty,16,124);
    }
    if (s->first_language)
    {
        if (c&(UI_CHANGED_TRACK|UI_CHANGED_MESSAGE))
        {
            box(fb,0,124,256,68,f->body);
            center(fb,0,134,256,"Up / Down   Move      Left / Right   Page",f->ink);
            paper(fb,154,38,false);
            center(fb,0,158,256,"A   Select        B   English",f->ink);
            if (s->message && *s->message) center(fb,0,173,256,s->message,f->lit);
            mark(&t->top_dirty,124,192);
        }
        return;
    }
    unsigned meter_changes=UI_CHANGED_TRACK|UI_CHANGED_LEVEL;
#ifdef MUSIC_NTR
    if (dawn || snow) meter_changes|=UI_CHANGED_TIME|UI_CHANGED_STATE;
#endif
    if (c&meter_changes)
    {
        tiny_meter(fb,s);
        mark(&t->top_dirty,100,117);
    }
    if (c&(UI_CHANGED_TIME|UI_CHANGED_VOLUME|UI_CHANGED_TRACK))
    {
        time_line(fb,s);
        mark(&t->top_dirty,124,154);
    }
    if (c&(UI_CHANGED_MESSAGE|UI_CHANGED_STATE|UI_CHANGED_TRACK))
    {
        details(fb,s);
        mark(&t->top_dirty,154,192);
    }
}
