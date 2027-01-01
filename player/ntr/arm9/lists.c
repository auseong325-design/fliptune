// Portable M3U8. Same directory, recovery protocol and path format as DSi.
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include "lists.h"
#include "../../arm9/source/storage.h"

bool ntr_list_folder(void)
{
    struct stat st;
    return !stat(MUSIC_LISTS,&st) ? S_ISDIR(st.st_mode) :
        errno==ENOENT && !mkdir("fat:/_dsimusic",0777);
}

typedef struct {
    const song_pick_t *picked;
    const char *prior;
    void (*pump)(void);
} list_out_t;

static bool generate(store_stream_t *s,const void *ctx)
{
    const list_out_t *list=ctx;
    static const char header[]="#EXTM3U\n#FLIPTUNE-LIST-1\n";
    enum { MAX_BYTES=128*1024 };
    unsigned bytes=0;
    bool newline=true;
    if (list->prior) {
        FILE *f=fopen(list->prior,"rb");
        if (!f) return false;
        bool ok=true;
        static unsigned char block[1024] __attribute__((aligned(32)));
        for (;;) {
            if (list->pump) list->pump();
            size_t n=fread(block,1,sizeof(block),f);
            if (!n) { ok=!ferror(f) && feof(f); break; }
            if (n>MAX_BYTES-bytes || memchr(block,0,n) || !store_append(s,block,n)) {
                ok=false; break;
            }
            bytes+=n;
            newline=block[n-1]=='\n';
        }
        if (fclose(f) || !ok) return false;
    }
    if (!bytes) {
        if (!store_append(s,header,sizeof(header)-1)) return false;
        bytes=sizeof(header)-1;
    } else if (!newline) {
        if (bytes==MAX_BYTES || !store_append(s,"\n",1)) return false;
        ++bytes;
    }
    for (unsigned i=0;i<list->picked->n;i++) {
        const char *path=list->picked->items[i]->path;
        if (strncmp(path,"fat:/",5) || !path[5] || strpbrk(path,"\r\n")) return false;
        path+=4; // /Music/... resolves on both fat:/ and sd:/
        size_t n=strlen(path);
        if (n+1>MAX_BYTES-bytes || !store_append(s,path,n) || !store_append(s,"\n",1)) return false;
        bytes+=n+1;
    }
    return true;
}

bool ntr_list_save(const song_pick_t *p,char *path,bool append,void (*pump)(void))
{
    if (!p || !p->n || !path) return false;
    store_set_pump(pump);
    if (!append) {
        if (!ntr_list_folder()) return false;
        int number=store_first_number(MUSIC_LISTS,"DS-",".m3u8");
        if (number<=0 || number>9999) return false;
        snprintf(path,512,MUSIC_LISTS "DS-%04d.m3u8",number);
    } else {
        const char *ext=strrchr(path,'.');
        if (!ext || strcasecmp(ext,".m3u8")) return false;
        store_recover(path);
        struct stat st;
        if (stat(path,&st) || !S_ISREG(st.st_mode) || st.st_size>128*1024) return false;
    }
    list_out_t arg={p,append ? path : NULL,pump};
    return append ? store_replace_generated(path,generate,&arg) : store_create_generated(path,generate,&arg);
}
