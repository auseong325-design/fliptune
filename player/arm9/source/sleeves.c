#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "sleeves.h"
#include "storage.h"

// Main thread only. Keep the record off the ARM9 stack. The hash is an index,
// not an identity: verify the whole key before using or replacing any entry.
typedef struct {
    char magic[4], key[620], image[512];
    uint32_t crc;
} sleeve_t;
static sleeve_t record;
static char match[620], directory[48], entry[80];
static int known[2];

void sleeve_rescan(void) { known[0]=known[1]=0; }

static bool ready(int drive,bool create)
{
    const char *prefix=drive ? "fat:/" : "sd:/";
    snprintf(directory,sizeof(directory),"%s_dsimusic/sleeves",prefix);
    if (known[drive]==1) return true;
    if (known[drive]<0 && !create) return false;
    struct stat st;
    if (!stat(directory,&st)) {
        if (!S_ISDIR(st.st_mode)) return false;
    } else {
        if (errno!=ENOENT) return false;
        if (!create) { known[drive]=-1; return false; }
        char parent[32];
        snprintf(parent,sizeof(parent),"%s_dsimusic",prefix);
        if (mkdir(parent,0777) && errno!=EEXIST) return false;
        if (mkdir(directory,0777) && errno!=EEXIST) return false;
    }
    known[drive]=1;
    return true;
}

bool sleeve_ready(const char *song)
{
    return song && ((!strncasecmp(song,"fat:/",5) && ready(1,false)) ||
                    (!strncasecmp(song,"sd:/",4) && ready(0,false)));
}

static bool image_path(const char *name)
{
    if (!name || name[0]!='/' || strpbrk(name,"*:\\\r\n") ||
        strstr(name,"/../") || strstr(name,"/./") || strstr(name,"//")) return false;
    const char *ext=strrchr(name,'.');
    return ext && (!strcasecmp(ext,".jpg") || !strcasecmp(ext,".jpeg") || !strcasecmp(ext,".png"));
}

static int locate(const char *song,const char *album,bool group,bool create)
{
    if (!song || strlen(song)>=512 || strpbrk(song,"\r\n")) return 0;
    int drive=!strncasecmp(song,"fat:/",5);
    if (!drive && strncasecmp(song,"sd:/",4)) return 0;
    if (!ready(drive,create)) return 0;
    int root=drive ? 4 : 3;
    const char *key=song+root;
    const char *end=group ? strrchr(key,'/')+1 : strchr(key,'*');
    if (!end) end=key+strlen(key);
    if (!album || !group) album="";
    int n=snprintf(match,sizeof(match),"%c%.*s|%s",group?'A':'T',(int)(end-key),key,album);
    if (n<=0 || (size_t)n>=sizeof(match)) return 0;
    for (int i=1;i<n;i++) if (match[i]>='A' && match[i]<='Z') match[i]+=32;
    uint32_t h=store_crc(0,match,(size_t)n);
    snprintf(entry,sizeof(entry),"%s/%c%08lx.cvr",directory,match[0],(unsigned long)h);
    return root;
}

// -1 damaged or occupied, 0 absent, 1 matching.
static int load_entry(bool writing)
{
    if (writing) store_recover(entry);
    FILE *f=fopen(entry,"rb");
    if (!f) return errno==ENOENT ? 0 : -1;
    bool ok=fread(&record,1,sizeof(record),f)==sizeof(record) && fgetc(f)==EOF && !ferror(f);
    if (fclose(f) || !ok || memcmp(record.magic,"FTC1",4) || record.key[sizeof(record.key)-1] ||
        record.image[511] || record.crc!=store_crc(0,&record,offsetof(sleeve_t,crc)) ||
        strcmp(record.key,match)) return -1;
    return 1;
}

bool sleeve_get(const char *song,const char *album,bool group,char *picture)
{
    int root=locate(song,album,group,false);
    if (!root || load_entry(false)!=1 || !image_path(record.image) ||
        strlen(record.image)+root>=512) return false;
    memcpy(picture,song,root);
    strcpy(picture+root,record.image);
    return true;
}

bool sleeve_put(const char *song,const char *album,bool group,const char *picture)
{
    int root=locate(song,album,group,picture!=NULL);
    if (!root || (picture && (strlen(picture)>=512 || strncasecmp(song,picture,root) ||
        !image_path(picture+root)))) return false;
    int state=load_entry(true);
    if (state<0 || (!state && !picture)) return false;
    memset(&record,0,sizeof(record));
    memcpy(record.magic,"FTC1",4);
    strcpy(record.key,match);
    if (picture) strcpy(record.image,picture+root);
    record.crc=store_crc(0,&record,offsetof(sleeve_t,crc));
    return state ? store_replace(entry,&record,sizeof(record)) : store_create(entry,&record,sizeof(record));
}
