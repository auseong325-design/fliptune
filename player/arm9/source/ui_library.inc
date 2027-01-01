// Music collection pages. Uses the same theme, dirty regions and button
// renderer as the player. The lists keep one cursor for touch and keys.

static app_action_t act(action_t a, int32_t arg);
static bool library_touch, library_drag;
static int library_y, library_top;

static const char *catalog_state(void)
{
    const catalog_status_t *s = catalog_status();
    if (catalog_busy() && s->quiet) return TX("새 음악 확인 중","Checking for changes");
    if (library_filling() && !catalog_busy()) return TX("음악 찾는 중","Scanning");
    switch (s->phase)
    {
    case CAT_SCAN: return TX("음악 찾는 중","Scanning");
    case CAT_SORT: return TX("곡 정리 중","Sorting");
    case CAT_CANCELLED: return TX("찾기 중단","Scan stopped");
    case CAT_ERROR: return TX("찾기 실패","Scan failed");
    case CAT_VOLATILE: return TX("저장 실패","Save failed");
    case CAT_DONE: return TX("색인 완료","Indexed");
    default: return TX("찾기 전","Not scanned");
    }
}

// These pages show the index. Favorites, history and playlists do not.
static bool page_indexed(library_page_t p)
{
    return p==LIB_TITLES || p==LIB_GROUPS || p==LIB_ALBUM || p==LIB_RESULTS;
}

#include "ui_type.inc"

static void collection_page(const library_view_t *v)
{
    const catalog_status_t *s=catalog_status();
    bool home=v->page==LIB_HOME, groups=v->page==LIB_GROUPS, lists=v->page==LIB_LISTS;
    bool scanning=library_filling() || catalog_busy();
    bool folder=groups || lists || (home && v->cursor==6);
    if (changed(TOP,6,hi(904,folder)))
    {
        fill(TOP,0,16,256,176,T->bg);
        draw_art(NULL,false,folder);
    }
    clear_title_panel();
    fill(TOP,0,124,256,30,T->bg);
    int total;
    const char *name=library_row(v->cursor,&total);
    const char *line1="", *line2="", *foot="";
    char stats[80],pos[48],summary[96];
    song_t song;
    if (home)
    {
        if (v->cursor<4 && total>0)
        {
            catalog_order_t order=(catalog_order_t)v->cursor;
            line1=catalog_field(catalog_index(order,0),order);
            if (total>1) line2=catalog_field(catalog_index(order,catalog_boundary(order,1)),order);
        }
        else if (v->cursor==4 || v->cursor==5)
        {
            shelf_t shelf=v->cursor==4 ? STARS : HISTORY;
            if (collection_get(shelf,0,&song))
            {
                line1=song.title && *song.title ? song.title : song.path;
                line2=song.artist ? song.artist : "";
            }
            else line1=v->cursor==4 ? TX("별표를 붙인 곡","Starred tracks") : TX("재생 기록 없음","No history");
        }
        else if (v->cursor==6)
        {
            line1="M3U / WPL / PLS / CUE";
            line2="_dsimusic";
        }
        else
        {
            if (language_id > LANG_EN)
                snprintf(stats,sizeof(stats),"♪ %d   %s %d",catalog_count(),TX("앨범","Albums"),catalog_groups(SORT_ALBUM));
            else
                snprintf(stats,sizeof(stats),TX("%d곡   앨범 %d",catalog_count()==1 ? "%d track   Albums %d" : "%d tracks   Albums %d"),
                         catalog_count(),catalog_groups(SORT_ALBUM));
            line1=stats;
            line2=*catalog_root() ? catalog_root() : TX("카트리지 · 본체 SD","Cartridge + SD");
        }
        foot=v->cursor==7 ? TX("A 음악 찾기    X 메뉴","A Scan    X Menu") :
                            TX("A 열기    Y 검색    X 메뉴","A Open    Y Find    X Menu");
    }
    else if (groups && v->count && total>0)
    {
        int start=catalog_boundary(v->order,v->cursor);
        line1=catalog_field(catalog_index(v->order,start),SORT_TITLE);
        if (total>1) line2=catalog_field(catalog_index(v->order,start+1),SORT_TITLE);
        if (language_id > LANG_EN)
            snprintf(summary,sizeof(summary),"♪ %d    %s",total,TX("A 열기","A Open"));
        else
            snprintf(summary,sizeof(summary),TX("%d곡    A 곡 목록",total==1 ? "%d track    A Open" : "%d tracks    A Open"),total);
        foot=summary;
    }
    else if (lists)
    {
        line1=v->count ? "M3U / WPL / PLS / CUE" : TX("저장된 목록 없음","No playlists");
        foot=v->count ? TX("A 재생    B 뒤로","A Play    B Back") :
                        TX("대기열  X 메뉴  M3U8 저장","Queue   X Menu   Save M3U8");
    }
    else if (library_song(v->cursor,&song))
    {
        line1=song.artist ? song.artist : "";
        line2=song.album ? song.album : "";
        foot=collection_contains(&song) ? TX("★ 즐겨찾기    A 재생","★ Favorite    A Play") :
                                         TX("A 재생    X 메뉴    Y 검색","A Play    X Menu    Y Find");
    }
    else if (v->page==LIB_STARS)
    {
        line1=TX("즐겨찾기 없음","No favorites");
        foot=TX("곡 선택 후 X  즐겨찾기 전환","Select a song   X   Favorite +/-");
    }
    else if (v->page==LIB_RECENT)
    {
        line1=TX("재생 기록 없음","No history");
        foot=TX("재생한 곡을 64곡까지 표시","Last 64 tracks played");
    }
    else
    {
        line1=scanning ? catalog_state() : TX("등록된 음악 없음","No tracks");
        foot=TX("A 음악 찾기    Y 검색","A Scan    Y Find");
    }
    track_card(*name ? name : library_heading(),line1,line2);
    if (v->count)
    {
        snprintf(pos,sizeof(pos),"%d / %d",v->cursor+1,v->count);
        text_right(TOP,FONT_12,116,100,130,pos,blend(T->accent,T->text,96));
    }
    int w=v->count ? (240*(v->cursor+1)+v->count-1)/v->count : 0;
    if (w && !put_bar(TOP,"prog_fill",8,128,w)) rect(TOP,8,128,w,6,T->accent);
    str(TOP,FONT_12,8,138,240,library_heading(),T->text,CENTER,true);
    if (v->page==LIB_MIX) foot=TX("A 이동 · X 메뉴","A Move   X Menu");
    else if (scanning || s->unread || s->skipped || s->phase==CAT_ERROR ||
        s->phase==CAT_CANCELLED || s->phase==CAT_VOLATILE)
    {
        snprintf(summary,sizeof(summary),TX("%s  %u곡  제외 %u  오류 %u","%s  %u  Skip %u  Errors %u"),
                 catalog_state(),s->found,s->skipped,s->unread);
        foot=summary;
    }
    fill(TOP,0,154,256,38,T->bg);
    skin_stamp(TOP,16,167,T->accent);
    stext(TOP,FONT_12,36,166,205,foot,T->text);
}

static void draw_library_top(const app_model_t *m)
{
    const library_view_t *v = m->library;
    const catalog_status_t *s = catalog_status();
    const bool filling = library_filling();
    uint32_t key = hi(hi(hi(hi(503, v->revision), s->phase), s->found), s->skipped);
    key = hi(hi(hi(key, s->unread), s->quiet), filling);
    key = hi(key,collection_revision());
    if (v->page==LIB_KEYBOARD && v->naming) key=hi(key,player_queue_revision());
    if (!changed(TOP, 1, key)) return;
    bool one=v->page==LIB_KEYBOARD && !v->naming && v->matches==1;
    if (one || (v->page==LIB_RESULTS && v->count))
    {
        // Keep the theme's own sleeve here. The playing song's cover
        // may belong to another record entirely.
        song_t match;
        int pos=one ? 0 : v->cursor;
        if (library_result_song(pos,&match))
        {
            region_set(TOP,2,false);
            if (changed(TOP,6,hi(517,one)))
            {
                fill(TOP,0,16,256,176,T->bg);
                draw_art(NULL,false,false);
                if (one) search_shortcuts(false);
            }
            clear_title_panel();
            track_card(match.title,match.artist,match.album);
            char position[40];
            snprintf(position,sizeof(position),"%d / %d",pos+1,v->matches);
            text_right(TOP,FONT_12,116,100,132,v->searching ? TX("검색 중","Searching...") :
                  one ? TX("검색 결과  1곡","1 song") : position,blend(T->accent,T->text,96));
            fill(TOP,0,124,256,30,T->bg);
            int w=240*(pos+1)/v->matches;
            if (!put_bar(TOP,"prog_fill",8,128,w)) rect(TOP,8,128,w,6,T->accent);
            const char *file=strrchr(match.path,'/');
            str(TOP,FONT_12,8,138,240,one ? (file ? file+1 : match.path) :
                library_heading(),T->text,CENTER,true);
            if (!one) draw_info_panel(match.path,v->searching ? TX("검색 중","Searching...") :
                TX("A 재생    B 검색어 수정    X 메뉴","A Play    B Edit search    X Menu"));
            return;
        }
    }
    if (v->page==LIB_KEYBOARD || (v->page==LIB_RESULTS && !v->count))
    {
        region_set(TOP,6,false);
        type_top(m);
        return;
    }
    region_set(TOP,2,false);
    collection_page(v);
}

// Favorites and history can contain several cues from one file.
static bool library_playing(int pos, const now_playing_t *np)
{
    song_t song;
    return np->valid && library_song(pos,&song) && song.first==np->first_cd &&
           song.end==np->end_cd && !strcasecmp(song.path,np->path);
}

static void draw_library(const app_model_t *m)
{
    const library_view_t *v = m->library;
    if (v->page==LIB_KEYBOARD) { type_deck(m); return; }
    const catalog_status_t *s = catalog_status();
    const bool filling = library_filling(), indexed = page_indexed(v->page);
    bool categories=v->page==LIB_HOME || v->page==LIB_GROUPS || v->page==LIB_LISTS;
    uint32_t key = hi(hi(hi(hi(31,v->revision),s->phase),s->quiet),filling);
    if (!v->count && filling && indexed) key = hi(key,s->found);
    key=hi(key,m->selection_revision);
    if (!categories) key = playing_row_key(hi(key,collection_revision()), &m->np);
    if (!changed(BOT, 1, key)) return;
    fill(BOT,0,22,256,170,T->bg);
    button(BOT,"pill46",2,25,46,14,false,TX("◀ 뒤로","◀ Back"));
    if (m->selection) {
        char what[72];
        const char *verb=m->choosing_list ? TX("추가","Add") : m->moving_song ? TX("이동","Move") : TX("선택","Select");
        snprintf(what,sizeof(what),"%s %u",verb,m->selection->n);
        text(BOT,FONT_12,54,26,94,what,T->text);
    } else text(BOT,FONT_12,54,26,94,library_heading(),T->text);
    button(BOT,"pill48",152,25,48,14,false,TX("검색 Y","Find Y"));
    button(BOT,"pill48",205,25,48,14,false,TX("메뉴 X","Menu X"));
    if (!v->count)
    {
        char line[64];
        if (indexed && filling) snprintf(line,sizeof(line),TX("음악 검색 중  %u곡","Looking for music: %u"),s->found);
        else snprintf(line,sizeof(line),"%s",v->searching ? TX("검색 중","Searching") :
                      indexed && !catalog_count() ? TX("등록된 음악 없음","No music found yet") :
                      v->page==LIB_RESULTS ? TX("일치하는 곡 없음","No matches") : TX("빈 목록","Nothing here yet"));
        if (!indexed)
        {
            int icon=v->page==LIB_STARS ? IC_STAR : v->page==LIB_RECENT ? IC_CLOCK : IC_LIST;
            lcd_icon(8,46,icon,T->sub);
            text(BOT,FONT_12,26,46,210,v->page==LIB_LISTS ? TX("저장한 목록 없음","No playlists") :
                 v->page==LIB_STARS ? TX("즐겨찾기 없음","No favorites") : TX("재생 기록 없음","No history"),T->sub);
        }
        else text_center(BOT,FONT_12,6,95,244,line,T->text);
        return;
    }
    const char *id=use_skin ? skin_id(cur_theme) : "";
    bool striped=!strcmp(id,"itunes"), diner=!strcmp(id,"diner"), amp=!strcmp(id,"classicamp");
    bool numbered=diner || amp || motif==REELS;
    for (int i=0; i<8 && v->top+i<v->count; i++)
    {
        int pos=v->top+i, y=42+18*i, count;
        const char *name=library_row(pos,&count);
        bool now=!categories && library_playing(pos,&m->np);
        bool sel=pos==v->cursor;
        uint16_t ink=T->text, color=T->accent;
        if (sel)
        {
            gfx_clip(0,y,246,18);
            if (put(BOT,"row_sel20",0,y-1)) ink=T->sel_text;
            else { rect(BOT,0,y,246,18,T->accent); ink=T->on_accent; }
            gfx_noclip();
            color=ink;
            rect(BOT,1,y+2,2,14,ink);
        }
        else if (striped && (i&1)) rect(BOT,0,y,246,18,blend(T->panel,T->accent,23));
        else if (diner || motif==REELS) rect(BOT,5,y+17,235,1,T->line);
        else if (!striped && pos+1<v->count) rect(BOT,6,y+17,234,1,blend(T->panel,T->line,135));
        int x=25;
        song_t item;
        if (m->selection && library_song(pos,&item)) {
            int picked=v->page==LIB_MIX ? pos : pick_index(m->selection,&item);
            char num[12]="+";
            if (picked>=0) snprintf(num,sizeof(num),"%d",picked+1);
            x=m->selection->n>999 ? 39 : m->selection->n>99 ? 33 : 25;
            text_right(BOT,FONT_12,2,y+3,x-5,num,picked<0 && !sel ? T->sub : color);
        }
        else if (now)
            lcd_icon(8,y+3,playback_mark(&m->np),sel ? ink : blend(T->accent,T->text,96));
        else if (numbered && pos<99)
        {
            char mark[16];
            if (diner) snprintf(mark,sizeof(mark),"%c%d",'A'+pos/9,1+pos%9);
            else snprintf(mark,sizeof(mark),"%02d",pos+1);
            text(BOT,FONT_12,7,y+3,19,mark,color);
            x=28;
        }
        else
        {
            int icon=v->page==LIB_HOME ? pos : v->page==LIB_LISTS ? IC_LIST :
                     v->page==LIB_GROUPS ? (int)v->order : v->page==LIB_STARS ? IC_STAR : IC_SONG;
            lcd_icon(8,y+3,icon,color);
        }
        if (v->page == LIB_HOME)
            text(BOT,FONT_12,x,y+3,(count>=0 ? 183 : 223)-x,name,ink);
        else
            list_label(BOT,x,y+3,count>=0 ? 183 : categories ? 223 : 241,name,ink,now ? &m->np : NULL);
        if (count>=0)
        {
            char size[16];
            if (filling && v->page==LIB_HOME && pos<4) strcpy(size,"...");
            else snprintf(size,sizeof(size),"%d",count);
            text_right(BOT,FONT_12,184,y+3,43,size,sel ? ink : T->sub);
        }
        if (categories && !(v->page==LIB_HOME && pos==7))
            triangle(BOT,233,y+5,5,8,1,color);
    }
    if (v->count>8)
    {
        int h=144*8/v->count;
        if (h<10) h=10;
        rrect(BOT,249,42+(144-h)*v->top/(v->count-8),4,h,T->scroll);
    }
}

// The keyboard is modal. Back sits at the left of the header; the rest of
// the header is inert and nothing reaches the tabs below it.
enum { HIT_NONE = -1, HIT_BACK = -2, HIT_LINE = -3 };

static int keyboard_hit(int px, int py)
{
    if (py < CAP_HEADER) return px < CAP_BACK_WIDTH ? HIT_BACK : HIT_NONE;
    if (py < CAP_INPUT_BOTTOM) return px >= 4 && px < 252 ? HIT_LINE : HIT_NONE;
    for (int i = 0; i < CAP_COUNT; i++)
    {
        keycap_box_t b = keycap_box(i);
        if (px >= b.x && px < b.x + b.w && py >= b.y && py < b.y + b.h) return i;
    }
    return HIT_NONE;
}

static int keyboard_width(const char *s, int from, int to)
{
    char part[sizeof(((key_order_t *)0)->text)];
    memcpy(part, s + from, to - from);
    part[to - from] = 0;
    return utext_width_font(FONT_16, part);
}

// The boundary nearest to a tap, laid out as type_input draws the line:
// the text ends at the caret, the rest follows the caret 4 px later.
static int keyboard_caret_at(const library_view_t *v, int px)
{
    int x, w, caret;
    const key_order_t *order;
    const char *line = key_line(v,&order,&caret,&x,&w);
    int n = (int)strlen(line);
    int first = 0;
    if (keyboard_width(line, 0, caret) > w - 5)
    {
        while (first < caret && keyboard_width(line, first, caret) > w - 5)
        {
            first++;
            while (((uint8_t)line[first] & 0xc0) == 0x80) first++;
        }
    }
    int width = keyboard_width(line, first, caret);
    int best = order ? v->caret : caret, gap = abs(px - (x + width + 1));
    for (int p = 0, end = (int)strlen(v->query); p <= end; ++p)
    {
        if (((uint8_t)v->query[p] & 0xc0) == 0x80) continue;
        int i = order ? order->edge[p] : p;
        if (i < first || i > n || i == caret) continue;
        int edge = i < caret ? x + keyboard_width(line, first, i) :
                   x + width + 4 + keyboard_width(line, caret, i);
        if (abs(px - edge) < gap) { gap = abs(px - edge); best = p; }
    }
    return best;
}

// A key is pressed when the stylus lifts. Sliding moves the focus to the
// key underneath; leaving the keys, or starting elsewhere, presses nothing.
static app_action_t touch_keyboard(const app_model_t *m, uint32_t down, uint32_t held,
                                   uint32_t up, int px, int py)
{
    int hit = keyboard_hit(px, py);
    if (down & KEY_TOUCH)
    {
        library_touch = true;
        library_drag = hit == HIT_NONE;
        library_y = hit;
        return hit >= 0 ? act(ACT_LIBRARY_FOCUS, hit) : act(ACT_NONE, 0);
    }
    if (!library_touch) return act(ACT_NONE, 0);
    if (up & KEY_TOUCH)
    {
        library_touch = false;
        if (library_drag || hit != library_y) return act(ACT_NONE, 0);
        if (hit == HIT_BACK) return act(ACT_LIBRARY_BACK, 0);
        if (hit == HIT_LINE) return act(ACT_LIBRARY_CARET, keyboard_caret_at(m->library, px));
        return act(ACT_LIBRARY_SELECT, hit);
    }
    if ((held & KEY_TOUCH) && !library_drag && hit != library_y)
    {
        if (hit < 0 || library_y < 0) { library_drag = true; return act(ACT_NONE, 0); }
        library_y = hit;
        return act(ACT_LIBRARY_FOCUS, hit);
    }
    return act(ACT_NONE, 0);
}

static app_action_t touch_library(const app_model_t *m, uint32_t down, uint32_t held,
                                  uint32_t up, int px, int py)
{
    const library_view_t *v=m->library;
    if (v->page==LIB_KEYBOARD) return touch_keyboard(m, down, held, up, px, py);
    if (down & KEY_TOUCH)
    {
        if (py<42 && px<52) return act(ACT_LIBRARY_BACK,0);
        if (py<42) return px>=203 ? act(ACT_MENU,1) : px>=150 ? act(ACT_SEARCH,0) : act(ACT_LIBRARY_HOME,0);
        library_touch=true;
        library_drag=false;
        library_y=py;
        library_top=v->top;
    }
    if (library_touch && (up & KEY_TOUCH))
    {
        library_touch=false;
        int pos=library_top+(library_y-42)/18;
        if (!library_drag && !v->count && library_y<186 && page_indexed(v->page) && !catalog_count())
            return act(ACT_LIBRARY_SELECT,-1);
        if (!library_drag && pos<v->count && library_y<186) return act(ACT_LIBRARY_SELECT,pos);
    }
    if (library_touch && (held & KEY_TOUCH))
    {
        int dy=py-library_y;
        if (dy>6 || dy< -6) library_drag=true;
        if (library_drag) return act(ACT_LIBRARY_TOP,library_top-dy/18);
    }
    return act(ACT_NONE,0);
}
