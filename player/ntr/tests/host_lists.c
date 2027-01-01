// Run in an isolated directory with no mounted card.
#include <assert.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "lists.h"
#include "../../arm9/source/sleeves.h"
#include "ui.h"

static int pumped;
static void pump(void) { ++pumped; }
static void verify(const char *file,const char *content)
{
    FILE *f=fopen(file,"rb");
    char data[2048];
    assert(f && fread(data,1,sizeof(data),f)==strlen(content));
    assert(!memcmp(data,content,strlen(content)) && !fclose(f));
}

int main(void)
{
    assert(!mkdir("fat:",0700));
    assert(ui_tool(7,VIEW_DECK,0)==TOOL_PICK);
    assert(ui_tool(3,VIEW_DECK,MARK_ON)==TOOL_LISTS);
    assert(ui_tool(0,VIEW_DECK,MARK_APPEND)==TOOL_CANCEL);
    assert(ui_tool(1,VIEW_DECK,MARK_APPEND)==TOOL_APPEND);
    song_pick_t p={0};
    char path[512]="fat:/Music/01.mp3";
    assert(pick_add(&p,&(pick_song_t){path}));
    strcpy(path,"fat:/Music/한글.flac");
    assert(pick_add(&p,&(pick_song_t){path}));
    assert(pick_index(&p,&(pick_song_t){"FAT:/music/01.mp3"})==0);
    assert(pick_move(&p,1,0));
    assert(!pick_add(&p,&(pick_song_t){"fat:/Music/f\nake.mp3"}));
    assert(ntr_list_save(&p,path,false,pump));
    assert(!strcmp(path,MUSIC_LISTS "DS-0001.m3u8"));
    static const char two[]="#EXTM3U\n#FLIPTUNE-LIST-1\n/Music/한글.flac\n/Music/01.mp3\n";
    verify(path,two);
    pick_remove(&p,1);
    assert(ntr_list_save(&p,path,true,pump));
    verify(path,"#EXTM3U\n#FLIPTUNE-LIST-1\n/Music/한글.flac\n/Music/01.mp3\n/Music/한글.flac\n");
    assert(ntr_list_save(&p,path,false,pump));
    assert(!strcmp(path,MUSIC_LISTS "DS-0002.m3u8"));
    FILE *f=fopen(path,"wb");
    assert(f && fputs("#MYTAG\n/abc.mp3",f)>=0 && !fclose(f));
    assert(ntr_list_save(&p,path,true,pump));
    verify(path,"#MYTAG\n/abc.mp3\n/Music/한글.flac\n");
    assert((f=fopen(path,"ab")) && !fputc(0,f) && !fclose(f));
    assert(!ntr_list_save(&p,path,true,pump));
    assert(!ntr_list_save(&p,"fat:/Music/01.mp3",true,pump));
    pick_clear(&p);
    for (int i=0;i<PICK_LIMIT;i++) {
        snprintf(path,sizeof(path),"fat:/%d.flac",i);
        assert(pick_add(&p,&(pick_song_t){path}));
    }
    assert(!pick_add(&p,&(pick_song_t){path}));
    for (int i=0;i<PICK_LIMIT;i++) {
        snprintf(path,sizeof(path),"fat:/%d.flac",i);
        assert(pick_index(&p,&(pick_song_t){path})==i);
    }
    pick_trim(&p,2);
    assert(p.n==2 && pick_index(&p,&(pick_song_t){"fat:/1.flac"})==1);
    pick_clear(&p);
    assert(!p.n && !p.bytes && !p.items && pumped);
    const char *song="fat:/Albums/첫눈/01.mp3";
    assert(!sleeve_get(song,"첫눈",true,path));
    assert(!sleeve_put(song,"첫눈",true,"fat:/foo/../other.jpg"));
    assert(!sleeve_put(song,"첫눈",false,"sd:/art.jpg"));
    assert(!sleeve_put(song,"첫눈",false,"fat:/music.flac"));
    assert(sleeve_put(song,"첫눈",true,"fat:/Covers/album.png"));
    assert(sleeve_put(song,"첫눈",false,"fat:/Covers/track.jpg"));
    assert(sleeve_get(song,"첫눈",false,path) && !strcmp(path,"fat:/Covers/track.jpg"));
    assert(!sleeve_get("fat:/Albums/첫눈/02.mp3","첫눈",false,path));
    assert(sleeve_get("fat:/Albums/첫눈/02.mp3","첫눈",true,path));
    assert(!strcmp(path,"fat:/Covers/album.png"));
    assert(!sleeve_get(song,"두 번째",true,path));
    assert(sleeve_put(song,"첫눈",false,NULL));
    assert(!sleeve_get(song,"첫눈",false,path));
    assert(!symlink("fat:","sd:"));
    sleeve_rescan();
    assert(sleeve_get("sd:/albums/첫눈/03.flac","첫눈",true,path));
    assert(!strcmp(path,"sd:/Covers/album.png"));
    puts("DS / DSi sleeves PASS: shared volume, title isolation, per-track reset, invalid paths");
    puts("DS lists PASS: all marks, ordinals, UTF-8, portable paths, append, corrupt source, limits");
}
