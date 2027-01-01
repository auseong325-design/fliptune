// Ordered selection persists across folder changes. Audio still owns its queue.
#ifndef NTR_LISTS_H
#define NTR_LISTS_H
#define FT_PICK_NTR
#include "../../common/song_pick.h"

#define MUSIC_LISTS "fat:/_dsimusic/"
bool ntr_list_folder(void);
bool ntr_list_save(const song_pick_t *p,char *path,bool append,void (*pump)(void));
#endif
