// The same sector-aligned, two-index DSC1 format on both consoles.
// The owner provides COVER_BOX (96), the path, and the audio scheduling.
// Keep these buffers private to the cache. Reads and writes never overlap.
#define COUNT 128
#define PIXELS (COVER_BOX * COVER_BOX * sizeof(uint16_t))
#define RECORD (1024 + PIXELS)
#define MAGIC 0x31435344u // DSC1
#define CACHE_ALIGNED __attribute__((aligned(32)))

typedef struct {
    uint32_t magic, generation, count, cursor, hashes[COUNT];
    uint32_t reserved[123], crc;
} index_block_t;
typedef struct {
    char path[512];                                 // empty for a picture inside a song
    uint32_t offset, length, size, mtime, sample, bg;
    uint32_t inside[2], coding;                     // of a picture inside a song: from its middle and its end
    uint32_t reserved[118], crc;
} key_block_t;
_Static_assert(sizeof(key_block_t)==1024 && sizeof(index_block_t)==1024, "cache layout");

static index_block_t indexes[2] CACHE_ALIGNED;
static key_block_t key CACHE_ALIGNED, disk CACHE_ALIGNED;
#define BASE sizeof(indexes)

static bool valid(const index_block_t *i, off_t length)
{
    return i->magic==MAGIC && i->count<=COUNT && i->cursor<COUNT
        && (i->count==COUNT || i->cursor==i->count)
        && (size_t)length>=BASE+i->count*RECORD
        && i->crc==store_crc(0,i,offsetof(index_block_t,crc));
}

// Of two independent sector-aligned indexes, pick the newest intact copy.
// A torn replacement is also checked against the original key and pixel CRC.
static int load_index(int fd)
{
    struct stat st;
    if (fstat(fd,&st) || st.st_size<(off_t)BASE || st.st_size>(off_t)(BASE+RECORD*COUNT) ||
        read(fd,indexes,BASE)!=(ssize_t)BASE) return -1;
    bool a=valid(&indexes[0],st.st_size), b=valid(&indexes[1],st.st_size);
    if (!a) return b?1:-1;
    return b && (int32_t)(indexes[1].generation-indexes[0].generation)>0 ? 1:0;
}

// 512 bytes of the source from at, through one aligned read
static bool sample(int fd, off_t at, size_t n, off_t end, uint32_t *crc)
{
    const off_t base=at & ~(off_t)511;
    if (lseek(fd,base,SEEK_SET)!=base) return false;
    size_t need=(size_t)(end-base);
    if (need>sizeof(disk)) need=sizeof(disk);
    if (read(fd,&disk,sizeof(disk))!=(ssize_t)need) return false;
    *crc=store_crc(0,(uint8_t *)&disk+(at-base),n);
    return true;
}

// What tells one picture from another. A file is known by its name, its size,
// its time and its first bytes (FAT times can be coarse). A picture inside a
// song is known by its own size and three pieces of it, wherever it lies: the
// songs of an album mostly carry the same one, which is then read only once.
static bool identify(const art_src_t *src, uint16_t bg)
{
    struct stat st;
    int fd=open(src->path,O_RDONLY);
    if (fd<0) return false;
    bool ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size>0 && st.st_size<=0x7fffffff
        && (uint32_t)st.st_size>src->offset && src->size<=(uint32_t)st.st_size-src->offset;
    memset(&key,0,sizeof(key));
    if (ok)
    {
        size_t n=src->size ? src->size : (uint32_t)st.st_size-src->offset;
        if (n>512) n=512;
        ok=sample(fd,src->offset,n,st.st_size,&key.sample);
        if (ok && src->size>=2048)
            ok=sample(fd,src->offset+src->size/2,512,st.st_size,&key.inside[0]) &&
               sample(fd,src->offset+src->size-512,512,st.st_size,&key.inside[1]);
    }
    if (close(fd) || !ok) return false;
    key.length=src->size;
    key.coding=src->coding;
    key.bg=bg;
    if (src->size>=2048) return true;
    strcpy(key.path,src->path);
    key.offset=src->offset;
    key.size=st.st_size;
    key.mtime=(uint32_t)st.st_mtime;
    return true;
}

static int find(const index_block_t *i, uint32_t hash)
{
    for (unsigned j=0;j<i->count;j++)
        if (i->hashes[j]==hash) return (int)j;
    return -1;
}

static bool fetch(int fd, const index_block_t *i, uint32_t hash, uint16_t *out)
{
    int j=find(i,hash);
    if (j<0) return false;
    off_t pos=BASE+RECORD*j;
    return lseek(fd,pos,SEEK_SET)==pos && read(fd,&disk,sizeof(disk))==sizeof(disk)
        && !memcmp(&disk,&key,offsetof(key_block_t,crc))
        && read(fd,out,PIXELS)==PIXELS && disk.crc==store_crc(hash,out,PIXELS);
}

static void save(const char *path, uint32_t hash, const uint16_t *pixels)
{
    int fd=open(path,O_RDWR);
    int selected=-1;
    bool created=false, committed=false;
    if (fd>=0)
        selected=load_index(fd);
    else if (errno==ENOENT)
    {
        // ENOENT above is the lookup. libnds applies O_EXCL only with O_TRUNC.
        fd=open(path,O_CREAT|O_EXCL|O_TRUNC|O_RDWR,0644);
        if (fd<0) return;
        created=true;
        memset(indexes,0,BASE);
        indexes[0].magic=MAGIC;
        indexes[0].crc=store_crc(0,indexes,offsetof(index_block_t,crc));
        indexes[1]=indexes[0];
        if (write(fd,indexes,BASE)==BASE) selected=0;
    }
    if (fd<0) return;
    if (selected<0) goto end;
    index_block_t *i=&indexes[selected];
    int j=find(i,hash);
    if (j<0)
    {
        j=i->cursor;
        if (i->count<COUNT) i->count++;
        i->cursor=(j+1)%COUNT;
    }
    key.crc=store_crc(hash,pixels,PIXELS);
    off_t pos=BASE+RECORD*j;
    if (lseek(fd,pos,SEEK_SET)!=pos || write(fd,&key,sizeof(key))!=sizeof(key)
        || write(fd,pixels,PIXELS)!=PIXELS) goto end;
    i->hashes[j]=hash;
    i->generation++;
    i->crc=store_crc(0,i,offsetof(index_block_t,crc));
    pos=(1-selected)*sizeof(*i);
    committed=lseek(fd,pos,SEEK_SET)==pos && write(fd,i,sizeof(*i))==sizeof(*i);
end:
    if (close(fd)) committed=false;
    // A partial initial header would prevent any later attempt to create
    // the cache. Only discard a file this call exclusively created.
    if (created && !committed) unlink(path);
}
