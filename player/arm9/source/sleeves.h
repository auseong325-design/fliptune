// One user choice per song or album, shared by DS and DSi on the same card.
#ifndef MUSIC_SLEEVES_H
#define MUSIC_SLEEVES_H
#include <stdbool.h>
// A blank album falls back to its folder. "picture" is always a 512 byte path.
// Missing pictures are allowed: the caller continues to embedded or folder art.
bool sleeve_get(const char *song,const char *album,bool group,char *picture);
bool sleeve_put(const char *song,const char *album,bool group,const char *picture);
void sleeve_rescan(void);
bool sleeve_ready(const char *song);
#endif
