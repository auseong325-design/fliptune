// Included by main.c after the playback helpers. No filesystem access while drawing.
#include "lists.h"
#include "../../arm9/source/sleeves.h"
#include "../../arm9/source/storage.h"
#include "art.h"
#include <strings.h>
static song_pick_t picks;
static int marks;
static char pending_list[512];
static void offer_append(void);

static const char *pick_row_path(int row)
{
    static char path[512];
    int i=row-lib.virt;
    if (!ui_has_menu(lib.kind) || i<0 || i>=lib.count || lib.entries[i].dir) return NULL;
    int n=snprintf(path,sizeof(path),"%s%s",lib.cwd,lib.entries[i].name);
    return n>0 && n<(int)sizeof(path) ? path : NULL;
}

static bool pick_music(int row)
{
    switch (lib_row_kind(row)) {
    case UI_ROW_MP3: case UI_ROW_FLAC: case UI_ROW_WAV: case UI_ROW_RETRO: return true;
    default: return false;
    }
}

static unsigned menu_context(void)
{
    if (marks==MARK_ON && !picks.n) return MARK_RESET;
    if (marks) return marks;
    if (page.mode==VIEW_PHOTO || (!page.mode && ui_has_menu(lib.kind) &&
            lib.cursor<lib_total() && lib_row_kind(lib.cursor)==UI_ROW_PHOTO)) return MARK_PICTURE;
    return MARK_OFF;
}

static void set_sleeve(ui_tool_t op)
{
    pl_now_t now;
    player_now(&now);
    if (!now.loaded || !now.info || !now.path || !*now.path) { say(T(T_NOTHING)); return; }
    static char song[512],album[96],file[512];
    snprintf(song,sizeof(song),"%s",now.path);
    snprintf(album,sizeof(album),"%s",now.info->tags.album);
    bool group=op==TOOL_ALBUM_ART;
    if (op==TOOL_RESET_ART) {
        group=!sleeve_get(song,album,false,file);
        if (group && !sleeve_get(song,album,true,file)) {
            static char notice[96];
            snprintf(notice,sizeof(notice),"%s · %s",TX("표지","Cover"),TX("찾을 수 없음","Not found"));
            say(notice);
            return;
        }
    } else {
        const char *name=pages_photo_path();
        if (!name) name=pick_row_path(lib.cursor);
        if (!name) { say(TX("그림을 열 수 없습니다","Cannot open the picture")); return; }
        snprintf(file,sizeof(file),"%s",name);
        // Reject unsupported formats before changing a previous choice.
        static art_src_t src;
        src=(art_src_t){0};
        strcpy(src.path,file);
        uint16_t sample[4];
        art_job_t *check=art_begin(&src,sample,2,0x8000,NULL);
        if (!check) { say("JPG / PNG"); return; }
        art_end(check);
    }
    store_set_pump(pump);
    if (!sleeve_put(song,album,group,op==TOOL_RESET_ART ? NULL : file)) {
        say(T(T_SAVE_FAILED)); return;
    }
    close_page();
    pages_drop_art();
    if (marks && !picks.n) marks=MARK_OFF;
    say(TX("저장됨","Saved"));
    force_all=true;
}

static void pick_notify(void)
{
    static char info[72];
    snprintf(info,sizeof(info),"%s  %u",TX("선택한 곡","Selection"),picks.n);
    say(info);
    force_all=true;
}

// With 4 MiB it is better to refuse a mark than to run out of space on
// the very next track. Keep the decoder reserve contiguous.
static bool pick_room(void)
{
    void *volatile spare=malloc(LIB_HEAP_RESERVE+picks.bytes+picks.n*sizeof(entry_t));
    bool ok=spare!=NULL;
    free(spare);
    return ok;
}

static void pick_folder(void)
{
    unsigned before=picks.n;
    int end=lib_total();
    for (int i=lib.virt;i<end;i++) {
        if (!(i&15)) pump();
        if (!pick_music(i)) continue;
        pick_song_t song={pick_row_path(i)};
        if (pick_index(&picks,&song)>=0) continue;
        if (!pick_add(&picks,&song) || (!(picks.n&31) && !pick_room())) goto fail;
    }
    if (!pick_room()) goto fail;
    pick_notify();
    return;
fail:
    pick_trim(&picks,before);
    say(T(T_LOW_MEMORY));
}

static bool pick_row(int row)
{
    const char *path=pick_row_path(row);
    if (!path) return false;
    if (picks.n && lib_row_kind(row)==UI_ROW_LIST) {
        const char *ext=strrchr(path,'.');
        if (ext && !strcasecmp(ext,".m3u8")) {
            strcpy(pending_list,path);
            lib_set_cursor(row);
            marks=MARK_APPEND;
            offer_append();
            return true;
        }
    }
    if (!pick_music(row)) return false;
    pick_song_t song={path};
    int pos=pick_index(&picks,&song);
    if (pos>=0) pick_remove(&picks,(unsigned)pos);
    else {
        unsigned before=picks.n;
        if (!pick_add(&picks,&song) || !pick_room()) {
            pick_trim(&picks,before);
            say(T(T_LOW_MEMORY));
            return true;
        }
    }
    lib_set_cursor(row);
    pick_notify();
    return true;
}

static void marked_label(int at,ui_row_t *row,char *buf)
{
    if (!pick_music(at)) return;
    pick_song_t song={pick_row_path(at)};
    int pos=pick_index(&picks,&song);
    char name[128];
    utf8_copy(name,sizeof(name),row->name,SIZE_MAX);
    size_t start=pos<0 ? (size_t)snprintf(buf,128,"+  ") :
                         (size_t)snprintf(buf,128,"%d. ",pos+1);
    utf8_copy(buf+start,128-start,name,SIZE_MAX);
    row->name=buf;
}

static void picked_play(void)
{
    if (!picks.n) { say(TX("곡을 선택하세요","Select tracks")); return; }
    entry_t *entries=malloc(picks.n*sizeof(*entries));
    if (!entries) { say(T(T_LOW_MEMORY)); return; }
    for (unsigned i=0;i<picks.n;i++)
        entries[i]=(entry_t){.name=(char *)picks.items[i]->path+sizeof(LIB_ROOT)-1};
    bool shuffled=settings.shuffle;
    if (shuffled) player_set_shuffle(false);
    bool ok=player_play(LIB_ROOT,entries,(int)picks.n,0,0,0,false);
    free(entries);
    if (!ok) {
        if (shuffled) player_set_shuffle(true);
        say(T(T_CANNOT_PLAY));
        return;
    }
    settings.shuffle=false;
    if (settings.repeat==UI_REPEAT_ONE) {
        settings.repeat=UI_REPEAT_OFF;
        player_set_repeat(settings.repeat);
    }
    from_playlist=false;
    marks=MARK_OFF;
    pick_clear(&picks);
    save_now();
}

static void picked_save(bool append)
{
    if (!picks.n) { say(TX("곡을 선택하세요","Select tracks")); return; }
    if (!ntr_list_save(&picks,pending_list,append,pump)) {
        say(T(T_SAVE_FAILED));
        return;
    }
    pick_clear(&picks);
    marks=MARK_OFF;
    const char *name=strrchr(pending_list,'/');
    if (!append) lib_open_folder(MUSIC_LISTS,name+1);
    say(name ? name+1 : TX("저장됨","Saved"));
}
