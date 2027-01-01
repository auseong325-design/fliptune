// Playlist editor. This is a separate workspace, never the live player queue.
static struct {
    song_pick_t songs;
    bool active, moving, append;
    int naming, anchor, dragging;
    app_mode_t origin;
    unsigned revision;
    uint32_t source_crc;
    char path[512];
} mix;

static bool mix_editing(void)
{
    return mode==MODE_LIBRARY && library_view()->page==LIB_MIX;
}

static bool mix_choosing(void)
{
    return mix.active && mix.append && mode==MODE_LIBRARY && library_view()->page==LIB_LISTS;
}

static void mix_count(void)
{
    static char label[72];
    mix.revision++;
    snprintf(label,sizeof(label),"%s  %u  ·  X %s",TX("선택","Select"),mix.songs.n,TX("메뉴","Menu"));
    notice(label);
}

static void mix_review(int cursor)
{
    mix.moving=mix.append=false;
    notice_time=0;
    mix.revision++;
    mode=MODE_LIBRARY;
    library_mix(&mix.songs,cursor);
}

static void mix_end(void)
{
    if (library_view()->page==LIB_MIX) library_home();
    pick_clear(&mix.songs);
    mix.active=mix.moving=mix.append=false;
    mix.naming=0;
    mix.path[0]=0;
    mix.revision++;
}

static bool mix_menu(void)
{
    if (mode!=MODE_BROWSER && mode!=MODE_LIBRARY && mode!=MODE_QUEUE) return false;
    if (mix_choosing()) {
        menu_add(TX("목록에 추가","Add to playlist"),ACT_MIX,MX_APPEND);
        menu_add(TX("취소","Cancel"),ACT_MIX,MX_CHECK);
        return true;
    }
    if (mix.active) {
        if (mix_editing()) {
            menu_add(TX("재생","Play"),ACT_MIX,MX_PLAY);
            menu_add(TX("대기열에 추가","Add to queue"),ACT_MIX,MX_QUEUE);
            menu_add(TX("순서 바꾸기","Reorder"),ACT_MIX,MX_MOVE);
            menu_add(TX("목록에서 빼기","Remove"),ACT_MIX,MX_REMOVE);
            menu_add(TX("곡 추가","Add tracks"),ACT_MIX,MX_ADD);
            menu_add(TX("M3U8 저장","Save M3U8"),ACT_MIX,MX_SAVE);
            menu_add(mix.path[0] ? TX("다른 이름으로","Save as") : TX("기존 목록에","Add to playlist"),
                     ACT_MIX,mix.path[0] ? MX_COPY : MX_APPEND);
        } else {
            menu_add(TX("선택한 곡","Selection"),ACT_MIX,MX_CHECK);
            menu_add(TX("모두 선택","Select all"),ACT_MIX,MX_MARK_ALL);
            menu_add(TX("재생","Play"),ACT_MIX,MX_PLAY);
            menu_add(TX("대기열에 추가","Add to queue"),ACT_MIX,MX_QUEUE);
            menu_add(TX("M3U8 저장","Save M3U8"),ACT_MIX,MX_SAVE);
            menu_add(TX("기존 목록에","Add to playlist"),ACT_MIX,MX_APPEND);
            if (mode==MODE_BROWSER) menu_add(TX("음악 보관함","Music library"),ACT_LIBRARY_HOME,0);
            else menu_add(TX("폴더 보기","Browse files"),ACT_SHOW_LIST,0);
        }
        menu_add(TX("선택 취소","Cancel selection"),ACT_MIX,MX_END);
        return true;
    }
    if (mode==MODE_LIBRARY && library_view()->page==LIB_LISTS) {
        menu_add(TX("새 재생목록","New playlist"),ACT_MIX,MX_BEGIN);
        if (library_view()->count) {
            menu_add(TX("목록 편집","Edit playlist"),ACT_MIX,MX_EDIT);
            menu_add(TX("이름 바꾸기","Rename"),ACT_MIX,MX_RENAME);
            menu_add(TX("휴지통으로","Into the bin"),ACT_MIX,MX_TRASH);
        }
        menu_add(TX("음악 보관함","Music library"),ACT_LIBRARY_HOME,0);
        menu_add(TX("폴더 보기","Browse files"),ACT_SHOW_LIST,0);
        return true;
    }
    return false;
}

static bool mix_row(int at,song_t *s)
{
    static char path[512];
    if (mode==MODE_LIBRARY) return library_song(at,s);
    if (mode==MODE_QUEUE) return player_queue_song(at,s,path);
    if (mode!=MODE_BROWSER || at<0 || at>=br.count || br.entries[at].dir ||
        !decoder_supported(br.entries[at].name)) return false;
    const char *name=browser_path(&br,at);
    if (!name || !*name) return false;
    *s=(song_t){.path=name};
    return true;
}

DRAWER_CODE static void mix_all(void)
{
    unsigned before=mix.songs.n;
    int n=mode==MODE_LIBRARY ? library_view()->count : mode==MODE_QUEUE ? player_queue_len() : br.count;
    for (int i=0;i<n;i++) {
        song_t s;
        if (!(i&15)) pump_storage();
        if (!mix_row(i,&s) || pick_index(&mix.songs,&s)>=0) continue;
        if (!pick_add(&mix.songs,&s)) {
            pick_trim(&mix.songs,before);
            notice(TX("곡 추가 실패","Cannot add track."));
            return;
        }
    }
    mix_count();
}

DRAWER_CODE static bool mix_toggle(int at)
{
    song_t s;
    if (!mix.active || mix_editing() || !mix_row(at,&s)) return false;
    int i=pick_index(&mix.songs,&s);
    if (i>=0) pick_remove(&mix.songs,(unsigned)i);
    else if (!pick_add(&mix.songs,&s)) {
        notice(TX("곡 추가 실패","Cannot add track."));
        return true;
    }
    if (mode==MODE_BROWSER) br.cursor=at;
    else if (mode==MODE_LIBRARY) library_move(0,at-library_view()->cursor);
    else queue_cursor=at;
    mix_count();
    return true;
}

static void mix_return(void)
{
    mix.moving=mix.append=false;
    notice_time=0;
    if (library_view()->page==LIB_MIX) library_home();
    mode=mix.origin==MODE_LIBRARY ? MODE_LIBRARY : MODE_BROWSER;
    if (mode==MODE_LIBRARY && library_view()->page==LIB_LISTS) library_home();
    mix_count();
}

static void mix_result(void)
{
    mix_end();
    mode=MODE_LIBRARY;
    if (!library_lists()) library_home();
    app_files_changed();
    notice(TX("목록 저장 완료","Playlist saved"));
}

static void mix_failure(void)
{
    notice(TX("저장 실패","Cannot save."));
}

DRAWER_CODE static bool mix_named(void)
{
    if (!mix.naming) return false;
    const char *typed=library_view()->query;
    static char path[192];
    char name[112];
    bool rename_list=mix.naming==MX_RENAME;
    if (!*typed && !rename_list) {
        snprintf(path,sizeof(path),"%s_dsimusic/",config_root());
        int n=store_first_number(path,"DSi-",".m3u8");
        if (n<=0 || n>9999) { mix_failure(); return true; }
        snprintf(name,sizeof(name),"DSi-%04d.m3u8",n);
    } else if (!session_name(typed,name,sizeof(name))) {
        notice(TX("쓸 수 없는 이름이에요","That name is not allowed."));
        return true;
    }
    int len=snprintf(path,sizeof(path),"%s_dsimusic/%s",config_root(),name);
    struct stat st;
    if (len<1 || len>=(int)sizeof(path)) { mix_failure(); return true; }
    if (!stat(path,&st)) {
        notice(TX("같은 이름이 있습니다","That name is already taken."));
        return true;
    }
    if (errno!=ENOENT || !(rename_list ? !rename(mix.path,path) :
        playlist_update(path,mix.songs.items,mix.songs.n,0,0,pump_storage))) {
        mix_failure(); return true;
    }
    library_name_end();
    mix_result();
    return true;
}

DRAWER_CODE static void mix_load(const char *path)
{
    music_queue_t q={0};
    bool ours=false;
    uint32_t crc=0;
    const char *ext=strrchr(path,'.');
    if (ext && !strcasecmp(ext,".m3u8"))
    {
        store_recover(path);
        if (!playlist_stamp(path,&crc,&ours,pump_storage)) { mix_failure(); return; }
    }
    if (!playlist_load(path,&q,pump_storage)) {
        notice(TX("목록 또는 파일 확인 필요","Check the list and the file."));
        return;
    }
    for (int i=0;i<q.count;i++) {
        static char song_path[512];
        song_t song;
        if (!(i&15)) pump_storage();
        song_at(&q,q.slots[i].order,&song,song_path);
        if (!pick_add(&mix.songs,&song)) {
            free(q.slots); pick_clear(&mix.songs);
            notice(TX("곡 추가 실패","Cannot add track."));
            return;
        }
    }
    free(q.slots);
    mix.active=true;
    mix.origin=MODE_BROWSER;
    mix.source_crc=crc;
    if (ours) strcpy(mix.path,path);
    else mix.path[0]=0;
    mix_review(0);
    if (!ours) notice(TX("다른 이름으로 저장","Save as a new list"));
}

static void mix_position(int pos)
{
    if (pos<0) pos=0;
    if (pos>=(int)mix.songs.n) pos=(int)mix.songs.n-1;
    if (pick_move(&mix.songs,mix.dragging,pos)) {
        mix.dragging=pos;
        library_mix(&mix.songs,pos);
        mix.revision++;
    }
}

DRAWER_CODE static void mix_command(int op,int row)
{
    int cursor=library_view()->cursor;
    static char path[512];
    if (op==MX_BEGIN) {
        if (!mix.active) {
            mix.active=true;
            mix.path[0]=0;
            mix.origin=mode==MODE_LIBRARY && library_view()->page!=LIB_LISTS ? mode : MODE_BROWSER;
            mix_return();
        }
        return;
    }
    if (op==MX_EDIT || op==MX_RENAME || op==MX_TRASH || op==MX_CONFIRM || (op==MX_APPEND && mix_choosing())) {
        const char *src=library_list_path(row);
        if (!src || !*src || strlen(src)>=sizeof(path)) { mix_failure(); return; }
        strcpy(path,src);
        if (op==MX_EDIT) { mix_load(path); return; }
        if (op==MX_TRASH) {
            menu_count=menu_cursor=0;
            menu_add(TX("취소","Cancel"),ACT_MENU,0);
            menu_add(TX("휴지통으로","Into the bin"),ACT_MIX,MX_CONFIRM);
            return;
        }
        if (op==MX_CONFIRM) {
            if (drawer_ready() && studio_trash(path)) {
                if (!library_lists()) library_home();
                app_files_changed();
                notice(TX("서랍의 휴지통으로 옮겼어요","Moved to the drawer's bin."));
            } else mix_failure();
            return;
        }
        const char *ext=strrchr(path,'.');
        if (!ext || strcasecmp(ext,".m3u8")) { notice("M3U8"); return; }
        if (op==MX_RENAME) {
            strcpy(mix.path,path); mix.naming=op; library_name(); return;
        }
        if (!strcasecmp(path,mix.path) || !playlist_update(path,mix.songs.items,mix.songs.n,2,0,pump_storage))
            mix_failure();
        else mix_result();
        return;
    }
    if (!mix.active) return;
    switch (op) {
    case MX_END:
        if (mix_editing()) mode=mix.origin;
        mix_end();
        notice(TX("취소","Cancel"));
        return;
    case MX_ADD: case MX_BACK: mix_return(); return;
    case MX_MARK_ALL: mix_all(); return;
    default: break;
    }
    if (!mix.songs.n) { notice(TX("곡을 먼저 선택하세요","Select a track first.")); return; }
    switch (op) {
    case MX_CHECK: mix_review(0); break;
    case MX_PLAY: case MX_QUEUE:
        if (player_batch(mix.songs.items,mix.songs.n,op==MX_QUEUE,row>=0 ? row : 0)) {
            mix_end();
            settings_dirty=true;
            queue_cursor=player_queue_pos();
            if (queue_cursor<0) queue_cursor=0;
            queue_top=queue_cursor>3 ? queue_cursor-3 : 0;
            mode=MODE_QUEUE;
        } else notice(TX("곡 추가 실패","Cannot add track."));
        break;
    case MX_MOVE:
        if (!mix.moving) mix.anchor=mix.dragging=cursor;
        mix.moving=!mix.moving;
        mix.revision++;
        if (mix.moving) notice(TX("이동할 위치 선택 · A 완료","Pick a position. A to finish."));
        break;
    case MX_REMOVE:
        if (mix_editing()) {
            pick_remove(&mix.songs,cursor);
            mix_review(cursor);
        }
        break;
    case MX_APPEND:
        if (library_lists() && library_view()->count) {
            mode=MODE_LIBRARY; mix.append=true; mix.moving=false;
            mix.revision++;
            notice(TX("목록에 추가","Add to playlist"));
        } else { mix_review(0); notice(TX("저장된 목록 없음","No playlists")); }
        break;
    case MX_SAVE: case MX_COPY:
        if (op==MX_SAVE && mix.path[0]) {
            if (playlist_update(mix.path,mix.songs.items,mix.songs.n,1,mix.source_crc,pump_storage)) mix_result();
            else mix_failure();
            break;
        }
        mix.naming=op;
        mode=MODE_LIBRARY;
        library_name();
        break;
    default: break;
    }
}
