// Borrow the file browser and return to the exact row the user started from.
// Do not retain metadata pointers across a track change or a library rescan.
static struct {
    char song[512], album[TAG_LEN], title[TAG_LEN], direct[512];
    browser_t previous;
    app_mode_t origin;
    bool open, group;
} jacket;

DRAWER_CODE static void jacket_close(bool restore)
{
    if (!jacket.open) return;
    jacket.open=false;
    uint32_t revision=br.revision+1;
    browser_close(&br);
    br=jacket.previous;
    memset(&jacket.previous,0,sizeof(jacket.previous));
    br.revision=revision;
    if (restore) mode=jacket.origin;
    flow_forget();
    notice_time=0;
}

DRAWER_CODE static void jacket_write(const char *photo)
{
    if (photo) {
        if (!jpg_or_png(photo)) { notice("JPG / PNG"); return; }
        cover_drop();
        static art_src_t src;
        src=(art_src_t){0};
        snprintf(src.path,sizeof(src.path),"%s",photo);
        uint16_t sample[4];
        art_job_t *check=art_begin(&src,sample,2,0x8000,NULL);
        if (!check) { notice(TX("파일 열기 실패","Cannot open file")); return; }
        art_end(check);
    }
    if (!sleeve_put(jacket.song,jacket.album,jacket.group,photo)) {
        notice(TX("저장 실패","Cannot save."));
        return;
    }
    jacket_close(true);
    media_art_changed();
    flow_forget();
    notice(TX("저장됨","Saved"));
}

DRAWER_CODE static void jacket_select(int pos)
{
    if (pos>=0 && pos<br.count) br.cursor=pos;
    if (!br.count) return;
    if (br.entries[br.cursor].dir) {
        if (!browser_enter(&br)) notice(TX("폴더 열기 실패","Cannot open folder"));
        return;
    }
    jacket_write(browser_path(&br,br.cursor));
}

DRAWER_CODE static void jacket_command(int op)
{
    if (op==JACKET_BACK) { jacket_close(true); return; }
    if (op==JACKET_MENU) {
        static char existing[512];
        static track_info_t tags;
        song_t song={0};
        jacket.direct[0]=0;
        if (mode==MODE_BROWSER && br.count && !br.entries[br.cursor].dir &&
            jpg_or_png(br.entries[br.cursor].name)) {
            static now_playing_t np;
            player_now(&np);
            if (np.valid) {
                snprintf(jacket.direct,sizeof(jacket.direct),"%s",browser_path(&br,br.cursor));
                song.path=np.path;
                song.album=np.info.tags.album;
                song.title=np.info.tags.title;
            }
        } else if (!focused_song(&song)) song.path=NULL;
        if (!song.path || !*song.path) {
            notice(TX("곡을 먼저 선택하세요","Select a track first."));
            return;
        }
        snprintf(jacket.song,sizeof(jacket.song),"%s",song.path);
        snprintf(jacket.album,sizeof(jacket.album),"%s",song.album ? song.album : "");
        const char *title=song.title;
        if (!jacket.album[0] && decoder_probe(jacket.song,&tags)) {
            snprintf(jacket.album,sizeof(jacket.album),"%s",tags.tags.album);
            if (!title || !*title) title=tags.tags.title;
        }
        if (!title || !*title) {
            title=strrchr(jacket.song,'/');
            title=title ? title+1 : jacket.song;
        }
        // A filename can be longer than a tag. Keep the complete path as
        // the key and cut only the preview label, between UTF-8 characters.
        size_t visible=strnlen(title,sizeof(jacket.title));
        if (visible==sizeof(jacket.title)) {
            --visible;
            while (visible && ((unsigned char)title[visible]&0xc0)==0x80) --visible;
        }
        memcpy(jacket.title,title,visible);
        jacket.title[visible]=0;
        menu_count=menu_cursor=0;
        menu_add(TX("곡 표지","Song cover"),ACT_COVER_PICK,JACKET_SONG);
        menu_add(*jacket.album ? TX("앨범 표지","Cover of the album") :
            TX("폴더 표지","Folder cover"),ACT_COVER_PICK,JACKET_GROUP);
        if (sleeve_get(jacket.song,jacket.album,false,existing) ||
            sleeve_get(jacket.song,jacket.album,true,existing))
            menu_add(TX("표지 초기화","Reset cover"),ACT_COVER_PICK,JACKET_RESET);
        menu_add(TX("취소","Cancel"),ACT_COVER_PICK,JACKET_BACK);
        return;
    }
    if (!*jacket.song || jacket.open) return;
    if (op==JACKET_RESET) {
        static char existing[512];
        jacket.group=!sleeve_get(jacket.song,jacket.album,false,existing);
        jacket_write(NULL);
        return;
    }
    jacket.group=op==JACKET_GROUP;
    if (*jacket.direct) { jacket_write(jacket.direct); return; }
    const char *slash=strrchr(jacket.song,'/');
    if (!slash) return;
    size_t n=(size_t)(slash+1-jacket.song);
    char dir[sizeof(br.cwd)];
    if (n<sizeof(dir)) { memcpy(dir,jacket.song,n); dir[n]=0; }
    else snprintf(dir,sizeof(dir),"%s",config_root());
    jacket.previous=br;
    br=(browser_t){.revision=br.revision+1};
    if (!browser_open(&br,dir) && !browser_open(&br,config_root())) {
        browser_close(&br);
        br=jacket.previous;
        memset(&jacket.previous,0,sizeof(jacket.previous));
        notice(TX("폴더 열기 실패","Cannot open folder"));
        return;
    }
    for (int i=0;i<br.count;i++)
        if (!br.entries[i].dir && jpg_or_png(br.entries[i].name)) { br.cursor=i; break; }
    jacket.origin=mode;
    jacket.open=true;
    mode=MODE_BROWSER;
    notice(TX("사진 선택","Pick photo"));
}
