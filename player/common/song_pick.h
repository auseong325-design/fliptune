// Ordered, owned selection. Library/SD buffers can change during a background scan.
#ifndef FT_SONG_PICK_H
#define FT_SONG_PICK_H
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifdef FT_PICK_NTR
typedef struct { const char *path; } pick_song_t;
#define PICK_LIMIT 1024
#define PICK_TEXT (125u * 1024)
#else
#include "../arm9/source/playlist.h"
typedef song_t pick_song_t;
#define PICK_LIMIT 5000
#define PICK_TEXT (2u * 1024 * 1024)
#endif

typedef struct {
    pick_song_t song;
    uint32_t hash, size;
    uint16_t next; // one-based index in the same bucket
    char data[];
} pick_entry_t;

typedef struct {
    pick_song_t **items;  // first member of pick_entry_t
    uint16_t *head;       // contiguous with items; not a second allocation
    unsigned n, cap, bytes;
} song_pick_t;

static inline void pick_clear(song_pick_t *p)
{
    for (unsigned i=0;i<p->n;i++) free(p->items[i]);
    free(p->items);
    *p=(song_pick_t){0};
}

static inline unsigned pick_path_key(const pick_song_t *s)
{
    unsigned h=2166136261u;
    for (const unsigned char *b=(const unsigned char *)s->path;*b;b++)
        h=(h ^ (*b>='A' && *b<='Z' ? *b+32u : *b))*16777619u;
#ifndef FT_PICK_NTR
    h=(h ^ s->first)*16777619u ^ s->end;
#endif
    return h;
}

static inline int pick_index(const song_pick_t *p,const pick_song_t *s)
{
    if (!p || !p->n || !s || !s->path) return -1;
    unsigned h=pick_path_key(s);
    for (unsigned k=p->head[h&(p->cap-1)];k;)
    {
        pick_entry_t *e=(pick_entry_t *)p->items[k-1];
        if (e->hash==h &&
#ifndef FT_PICK_NTR
            s->first==e->song.first && s->end==e->song.end &&
#endif
            !strcasecmp(s->path,e->song.path)) return (int)k-1;
        k=e->next;
    }
    return -1;
}

static inline void pick_link(song_pick_t *p,unsigned i)
{
    pick_entry_t *e=(pick_entry_t *)p->items[i];
    uint16_t *bucket=p->head+(e->hash&(p->cap-1));
    e->next=*bucket;
    *bucket=(uint16_t)(i+1);
}

static inline void pick_rebuild(song_pick_t *p)
{
    if (!p->cap) return;
    memset(p->head,0,p->cap*sizeof(*p->head));
    for (unsigned i=0;i<p->n;i++) pick_link(p,i);
}

static inline bool pick_reserve(song_pick_t *p)
{
    if (p->n<p->cap) return true;
    unsigned cap=p->cap ? p->cap*2 : 16;
    void *next=realloc(p->items,cap*(sizeof(*p->items)+sizeof(*p->head)));
    if (!next) return false;
    p->items=next;
    p->head=(uint16_t *)(p->items+cap);
    p->cap=cap;
    pick_rebuild(p);
    return true;
}

// The caller can import repeated playlist entries. For marks test pick_index first.
static inline bool pick_add(song_pick_t *p,const pick_song_t *song)
{
    if (!song || !song->path || !*song->path || p->n>=PICK_LIMIT) return false;
    const char *words[]={song->path,
#ifndef FT_PICK_NTR
        song->title,song->artist,song->album,
#endif
    };
    enum { NWORDS=sizeof(words)/sizeof(*words) };
    unsigned size=0;
    size_t lengths[NWORDS];
    for (unsigned i=0;i<NWORDS;i++)
    {
        const char *s=words[i] ? words[i] : "";
        size_t n=strlen(s);
        if (n>=(i ? 96u : 512u) || strpbrk(s,"\r\n")) return false;
        size+=(unsigned)(lengths[i]=n+1);
    }
#ifndef FT_PICK_NTR
    if (song->end && song->end<=song->first) return false;
#endif
    if (size>PICK_TEXT-p->bytes || !pick_reserve(p)) return false;
    pick_entry_t *e=malloc(sizeof(*e)+size);
    if (!e) return false;
    e->song=*song;
    e->hash=pick_path_key(song);
    e->size=size;
    char *at=e->data;
    for (unsigned i=0;i<NWORDS;i++)
    {
        memcpy(at,words[i] ? words[i] : "",lengths[i]);
        words[i]=at;
        at+=lengths[i];
    }
    e->song.path=words[0];
#ifndef FT_PICK_NTR
    e->song.title=words[1];
    e->song.artist=words[2];
    e->song.album=words[3];
#endif
    p->items[p->n]=&e->song;
    pick_link(p,p->n);
    p->n++;
    p->bytes+=size;
    return true;
}

static inline void pick_trim(song_pick_t *p,unsigned count)
{
    if (count>=p->n) return;
    while (p->n>count)
    {
        pick_entry_t *e=(pick_entry_t *)p->items[--p->n];
        p->bytes-=e->size;
        free(e);
    }
    pick_rebuild(p);
}

static inline void pick_remove(song_pick_t *p,unsigned i)
{
    if (i>=p->n) return;
    pick_entry_t *e=(pick_entry_t *)p->items[i];
    p->bytes-=e->size;
    free(e);
    --p->n;
    memmove(p->items+i,p->items+i+1,(p->n-i)*sizeof(*p->items));
    pick_rebuild(p);
}

static inline bool pick_move(song_pick_t *p,unsigned from,unsigned to)
{
    if (from>=p->n || to>=p->n || from==to) return false;
    pick_song_t *s=p->items[from];
    if (from<to) memmove(p->items+from,p->items+from+1,(to-from)*sizeof(s));
    else memmove(p->items+to+1,p->items+to,(from-to)*sizeof(s));
    p->items[to]=s;
    pick_rebuild(p);
    return true;
}

#endif
