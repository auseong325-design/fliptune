#include "thumbnail.h"
#include "../../arm9/source/storage.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define COVER_BOX 96
#include "../../common/thumbnail.inc"

// A DS always uses a black matte. Keep its index separate from the DSi
// theme-specific mattes, so trying themes cannot evict these records.
#define THUMBNAILS "fat:/_dsmusic/covers.bin"

static bool pending;
static uint32_t fingerprint;

void thumb_cancel(void)
{
    pending=false;
}

bool thumb_begin(const art_src_t *src,uint16_t *vram)
{
    pending=false;
    if (src->size<65536 || !identify(src,0x8000)) return false;
    fingerprint=store_crc(0,&key,offsetof(key_block_t,crc));
    int fd=open(THUMBNAILS,O_RDONLY);
    if (fd<0) {
        pending=errno==ENOENT;
        return false;
    }
    bool ok=false;
    int selected=load_index(fd);
    if (selected>=0) {
        pending=true;
        if (find(&indexes[selected],fingerprint)>=0) {
            // Sector transfers use main RAM. Byte writes to NTR VRAM are unsafe.
            uint16_t *buf=aligned_alloc(32,PIXELS);
            if (buf && fetch(fd,&indexes[selected],fingerprint,buf)) {
                memcpy(vram,buf,PIXELS);
                pending=false;
                ok=true;
            }
            free(buf);
        }
    }
    close(fd);
    return ok;
}

void thumb_finish(const uint16_t *vram)
{
    if (!pending) return;
    pending=false;
    uint16_t *buf=aligned_alloc(32,PIXELS);
    if (!buf) return;
    memcpy(buf,vram,PIXELS);
    save(THUMBNAILS,fingerprint,buf);
    free(buf);
}
