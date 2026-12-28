#ifndef NTR_SD_H
#define NTR_SD_H
#include <stdint.h>

// Kept separate from the SDK's flashcard driver and sound channels.
#define DSID_FIFO FIFO_USER_02
enum { DSID_START = 0x44534944u, DSID_READ, DSID_WRITE, DSID_STATUS };
enum { DSID_BATCH = 16 };
typedef struct {
    uint32_t op, sector, count, addr;
} dsid_msg_t;

#ifdef ARM7
void dsid_init(void);
#else
void dsid_frame(void);
#endif
#endif
