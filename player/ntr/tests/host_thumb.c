// Test NTR disk thumbnails using a private dummy filesystem and no ROM.
#include "thumbnail.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static uint16_t sample[96*96], readback[96*96];
static const char cache[]="fat:/_dsmusic/covers.bin";

static void flip(const char *name,long at)
{
    FILE *fp=fopen(name,"rb+");
    assert(fp && !fseek(fp,at,SEEK_SET));
    int value=fgetc(fp);
    assert(value>=0 && !fseek(fp,at,SEEK_SET) && fputc(value^8,fp)!=EOF && !fclose(fp));
}

static void song(art_src_t src)
{
    FILE *fp=fopen(src.path,"wb");
    assert(fp && !fseek(fp,src.offset,SEEK_SET));
    for (unsigned i=0;i<src.size;i++) assert(fputc(i&255,fp)!=EOF);
    assert(!fclose(fp));
}

int main(void)
{
    assert(!mkdir("fat:",0700) && !mkdir("fat:/_dsmusic",0700));
    for (int i=0;i<96*96;i++) sample[i]=(uint16_t)(0x8000+i);
    art_src_t one={.path="fat:/A.flac",.offset=248,.size=71284};
    art_src_t two={.path="fat:/B.flac",.offset=483,.size=71284};
    song(one);
    song(two);
    struct stat st;
    assert(!thumb_begin(&one,readback));
    thumb_cancel();
    thumb_finish(sample);
    assert(stat(cache,&st));
    assert(!thumb_begin(&one,readback));
    thumb_finish(sample);
    assert(!stat(cache,&st) && st.st_size==2048+1024+sizeof(sample));
    assert(thumb_begin(&two,readback) && !memcmp(sample,readback,sizeof(sample)));
    for (int i=0;i<3;i++) {
        long at=two.offset+(i==0 ? 0 : i==1 ? two.size/2 : two.size-1);
        flip(two.path,at);
        assert(!thumb_begin(&two,readback));
        flip(two.path,at);
        assert(thumb_begin(&two,readback));
    }
    flip(cache,3072);
    memset(readback,0,sizeof(readback));
    assert(!thumb_begin(&two,readback) && !readback[0]);
    thumb_finish(sample);
    assert(thumb_begin(&one,readback) && !memcmp(sample,readback,sizeof(sample)));
    FILE *fp=fopen(cache,"wb");
    assert(fp && fputs("private",fp)>=0 && !fclose(fp));
    assert(!thumb_begin(&one,readback));
    thumb_finish(sample);
    assert(!stat(cache,&st) && st.st_size==7);
    puts("DS thumbnail PASS: cancel, shared pictures, sample changes, torn pixels, foreign file");
    return 0;
}
