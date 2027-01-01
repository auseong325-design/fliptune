// One incremental FAT directory walk per player. End an unfinished walk
// before switching songs. The caller supplies its directory byte budget.
#include <dirent.h>
#include <sys/stat.h>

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
static int cover_find(const char *path, art_src_t *src, bool (*enough)(void), unsigned limit)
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
    while (search.rank && search.bytes<limit && (e=readdir(search.dir)))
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
#undef NAMES
