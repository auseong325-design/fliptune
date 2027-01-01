// 128 thumbnails share one file so a small thumbnail or a missing cover
// never costs a cluster per track. Appends grow it one record at a time.
// A broken cache or an unknown file is never required to display artwork.
// Songs that carry the same picture share one thumbnail.
#include "cover_cache.h"
#include "storage.h"
#include "sleeves.h"
#include "player.h"
#include "config.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../common/thumbnail.inc"

static const char *cache_file(void)
{
    static char path[64];
    snprintf(path,sizeof(path),"%s_dsimusic/covers.bin",config_root());
    return path;
}

// ---------------------------------------------------------------------------
// One picture at a time, in pieces. A finished picture is handed on first and
// written to the cache by the next call.
static struct {
    art_job_t *art;
    uint16_t *pixels;
    uint32_t hash;
    bool keyed, owed;       // key and hash belong to the picture; it is still to be written
} work;

static void let_go(void)
{
    art_end(work.art);
    free(work.pixels);
    memset(&work,0,sizeof(work));
}

// While a song plays the write waits for a full buffer, like every reader here.
static bool may_write(void)
{
    return !player_loading() && (!player_playing() || player_background_ready());
}

// last: there is no waiting for a better moment, another picture needs the place.
static void settle(bool last)
{
    if (!work.owed) return;
    const bool now=may_write();
    if (now) save(cache_file(),work.hash,work.pixels);
    if (now || last) let_go();
}

// Starts with src: 1 = out is filled from the cache, 0 = cannot be read, -1 = go on with piece()
static int start(const art_src_t *src, uint16_t *out, int box, uint16_t bg, bool (*enough)(void))
{
    settle(true);
    let_go();
    if (box==COVER_BOX && out && !((uintptr_t)out & 31) && src &&
        memchr(src->path,0,sizeof(src->path)) && identify(src,bg))
    {
        work.hash=store_crc(0,&key,offsetof(key_block_t,crc));
        work.keyed=true;
        int fd=open(cache_file(),O_RDONLY);
        if (fd>=0)
        {
            int selected=load_index(fd);
            bool ok=selected>=0 && fetch(fd,&indexes[selected],work.hash,out);
            if (!close(fd) && ok) { let_go(); art_last_error=400; return 1; }
        }
    }
    art_last_error=0;
    if (box<=0 || box>256) return 0;
    work.pixels=aligned_alloc(32,((size_t)box*box*sizeof(uint16_t)+31)&~(size_t)31);
    if (work.pixels) work.art=art_begin(src,work.pixels,box,bg,enough);
    if (work.art) return -1;
    let_go();
    return 0;
}

// 1 = finished in out, 0 = cannot be read, -1 = not yet
static int piece(uint16_t *out, int box)
{
    const int done=art_more(work.art);
    if (done<0) return -1;
    if (!done) { let_go(); return 0; }
    memcpy(out,work.pixels,(size_t)box*box*sizeof(uint16_t));
    art_end(work.art);
    work.art=NULL;
    work.owed=work.keyed;
    if (!work.owed) let_go();
    return 1;
}

bool cover_render(const art_src_t *src, uint16_t *out, int box, uint16_t bg)
{
    int done=start(src,out,box,bg,NULL);
    if (done<0) done=piece(out,box);
    const int result=art_last_error;
    settle(true);
    art_last_error=result;
    return done>0;
}

// art_find's cover names in its order. FAT compares names without case.
static const char *const names[]={"cover.jpg","folder.jpg","front.jpg","album.jpg","cover.png",
                                  "folder.png","front.png","album.png","cover.jpeg","folder.jpeg"};
#define NAMES (sizeof(names)/sizeof(names[0]))

// The last folder searched (path through its '/') and its cover ("" = none).
static struct { char dir[256], cover[12]; } seen;

void cover_forget(void)
{
    seen.dir[0]='\0';
}

// art_find for a cover file, in one pass over the folder: a lookup per name
// reads the whole folder for every missing name. The folder stays open
// between two pieces.
static struct {
    DIR *dir;
    char best[12];
    unsigned rank, bytes, count;
} search;

static void search_end(void)
{
    if (search.dir) closedir(search.dir);
    search.dir=NULL;
}

// 1 = found, 0 = none, -1 = stopped by enough or, without it, given up for art_yield.
static int cover_find(const char *path, art_src_t *src, bool (*enough)(void))
{
    const char *slash=strrchr(path,'/');
    size_t n=slash ? (size_t)(slash-path+1) : 0;
    if (strlen(path)>=sizeof(src->path)) return 0;
    src->offset=src->size=0;
    src->coding=ART_PLAIN;
    memcpy(src->path,path,n);
    if (!search.dir)
    {
        if (n && n<sizeof(seen.dir) && !strncmp(seen.dir,path,n) && !seen.dir[n])
        {
            strcpy(src->path+n,seen.cover);
            return *seen.cover ? 1:0;
        }
        // "fat:/" is a volume; other folders open without the final '/'.
        bool volume=n<2 || path[n-2]==':';
        src->path[volume ? n : n-1]='\0';
        search.dir=opendir(n ? src->path : ".");
        if (n) src->path[n-1]='/';
        if (!search.dir) return 0;
        search.best[0]='\0';
        search.rank=NAMES;
        search.bytes=search.count=0;
    }
    struct dirent *e;
    while (search.rank && search.bytes<COVER_DIR_BYTES && (e=readdir(search.dir)))
    {
        search.bytes+=cover_dir_bytes(e->d_name);
        size_t len=strlen(e->d_name);
        const bool fits=e->d_type!=DT_DIR && len<sizeof(search.best) && n+len<sizeof(src->path);
        for (unsigned i=0;fits && i<search.rank;i++)
        {
            if (strcasecmp(e->d_name,names[i])) continue;
            // The name was just read, so this lookup reads no further.
            struct stat st;
            strcpy(src->path+n,e->d_name);
            if (!stat(src->path,&st) && S_ISREG(st.st_mode) && st.st_size>0)
            {
                search.rank=i;
                strcpy(search.best,e->d_name);
            }
            break;
        }
        if (++search.count&15) continue;
        if (enough ? enough() : art_yield && art_yield())
        {
            if (enough) return -1;
            search_end();
            art_last_error=-1;
            return -1;
        }
    }
    search_end();
    strcpy(src->path+n,search.best);
    if (n && n<sizeof(seen.dir))
    {
        memcpy(seen.dir,path,n);
        seen.dir[n]='\0';
        strcpy(seen.cover,search.best);
    }
    return *search.best ? 1:0;
}

bool (*cover_drawn)(const char *path, const track_info_t *info, char *out, size_t size);

// The song whose picture is being looked for, and where to look next
enum { AT_SONG, AT_ALBUM, AT_DRAWN, AT_INSIDE, AT_FOLDER, AT_PHOTO, AT_END };
static struct {
    bool on, direct;
    uint8_t stage;
    uint16_t bg;
    int box;
    uint32_t offset, size;
    char path[512];
    art_src_t src;
} quest;

void cover_drop(void)
{
    settle(true);
    let_go();
    search_end();
    quest.on=false;
}

void cover_settle(void) { settle(false); }

// The next place with a picture: 1 = quest.src, 0 = no more, -1 = not yet
static int next_place(const track_info_t *info, bool (*enough)(void))
{
    if (quest.stage==AT_SONG && !sleeve_ready(quest.path)) quest.stage=AT_DRAWN;
    while (quest.stage<AT_DRAWN) {
        bool group=quest.stage++==AT_ALBUM;
        if (sleeve_get(quest.path,info ? info->tags.album : "",group,quest.src.path)) {
            quest.src.offset=quest.src.size=quest.src.page=0;
            quest.src.coding=ART_PLAIN;
            return 1;
        }
        if (enough && enough()) return -1;
    }
    if (quest.stage==AT_DRAWN)
    {
        quest.stage++;
        if (cover_drawn && cover_drawn(quest.path,info,quest.src.path,sizeof(quest.src.path)))
        {
            quest.src.offset=quest.src.size=quest.src.page=0;
            quest.src.coding=ART_PLAIN;
            return 1;
        }
    }
    if (quest.stage==AT_INSIDE)
    {
        quest.stage++;
        if (info && info->art_size && art_find(quest.path,info,&quest.src)) return 1;
    }
    if (quest.stage==AT_FOLDER)
    {
        const int found=cover_find(quest.path,&quest.src,enough);
        if (found>=0) quest.stage=AT_END;
        return found;
    }
    if (quest.stage==AT_PHOTO)
    {
        quest.stage=AT_END;
        if (strlen(quest.path)>=sizeof(quest.src.path)) return 0;
        strcpy(quest.src.path,quest.path);
        quest.src.offset=quest.src.size=quest.src.page=0;
        quest.src.coding=ART_PLAIN;
        return 1;
    }
    return 0;
}

static cover_result_t fetch_picture(bool direct, const char *path, const track_info_t *info, uint16_t *out, int box, uint16_t bg,
                          bool (*enough)(void))
{
    const uint32_t offset=info ? info->art_offset : 0, size=info ? info->art_size : 0;
    if (!quest.on || quest.direct!=direct || quest.box!=box || quest.bg!=bg || quest.offset!=offset || quest.size!=size ||
        strcmp(quest.path,path))
    {
        if (work.owed && enough)
        {
            settle(true);       // the copy of the last picture is a piece of its own
            return COVER_LATER;
        }
        cover_drop();
        art_last_error=0;
        if (strlen(path)>=sizeof(quest.path)) return COVER_NONE;
        strcpy(quest.path,path);
        quest.offset=offset;
        quest.size=size;
        quest.box=box;
        quest.bg=bg;
        quest.direct=direct;
        quest.stage=direct ? AT_PHOTO : AT_SONG;
        quest.on=true;
    }
    for (;;)
    {
        int done;
        if (work.art) done=piece(out,box);
        else
        {
            const int place=next_place(info,enough);
            if (place<0 && enough) return COVER_LATER;
            if (place<=0) break;
            done=start(&quest.src,out,box,bg,enough);
            if (done<0 && enough && enough()) return COVER_LATER;
            if (done<0) continue;
        }
        if (done<0) return COVER_LATER;
        if (done>0) { quest.on=false; return COVER_READY; }
        // Damaged: the next place, unless art_yield gave up.
        if (art_last_error==-1) break;
    }
    quest.on=false;
    return COVER_NONE;
}

cover_result_t cover_fetch(const char *path, const track_info_t *info, uint16_t *out, int box, uint16_t bg,
                           bool (*enough)(void))
{
    return fetch_picture(false,path,info,out,box,bg,enough);
}

cover_result_t cover_photo(const char *path, uint16_t *out, int box, uint16_t bg, bool (*enough)(void))
{
    return fetch_picture(true,path,NULL,out,box,bg,enough);
}

bool cover_load(const char *path, const track_info_t *info, uint16_t *out, int box, uint16_t bg)
{
    cover_drop();
    const bool ok=cover_fetch(path,info,out,box,bg,NULL)==COVER_READY;
    const int result=art_last_error;
    settle(true);
    art_last_error=result;
    return ok;
}
