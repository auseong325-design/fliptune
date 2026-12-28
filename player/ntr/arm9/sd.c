// nds-bootstrap's DSID driver expects an ARM7 IRQ table that BlocksDS
// doesn't use. Keep the usual fat:/ volume and speak to our own ARM7.
// Every other driver (including DSpico and the R4 family) stays with libnds.
#include <nds.h>
#include <nds/arm9/dldi.h>
#include <string.h>
#include "sd.h"

// Match ARM7's DS-only services if nds-bootstrap left the DSi BIOS on.
// In particular fatInit must use the supplied DLDI, not the TWL driver
// that is intentionally absent from this ROM. Keep the SDK initialiser.
extern void __real_initSystem(void);
void __wrap_initSystem(void)
{
    extern bool __dsimode;
    __dsimode = false;
    __real_initSystem();
}

static volatile uint32_t frames;
static bool stopped;
void dsid_frame(void) { frames++; }

static bool request(uint32_t op, uint32_t sector, uint32_t n, uint32_t addr)
{
    dsid_msg_t m = {op, sector, n, addr};
    const uint32_t before = frames;
    if (stopped || !REG_IME || !fifoSendDatamsg(DSID_FIFO, sizeof(m), (u8 *)&m)) return false;
    while (!fifoCheckValue32(DSID_FIFO))
    {
        // Keep the staging buffer reserved if the other CPU is still busy.
        if (frames - before >= 180) { stopped = true; return false; }
        cothread_yield_irq(IRQ_RECV_FIFO | IRQ_VBLANK);
    }
    return fifoGetValue32(DSID_FIFO) == 1;
}

static bool start(void) { return request(DSID_START, 0, 0, 0); }
static bool inserted(void) { return request(DSID_STATUS, 0, 0, 0); }
static bool done(void) { return true; }

static bool transfer(uint32_t op, sec_t sector, sec_t count, void *buf)
{
    if (stopped || !count || !buf || count - 1 > UINT32_MAX - sector) return false;
    // DTCM and unaligned user buffers aren't suitable for ARM7 access.
    // Nothing else shares the first or last cache line of this buffer.
    static uint32_t stage[DSID_BATCH * 128] __attribute__((aligned(32)));
    uint8_t *p = buf;
    while (count)
    {
        const uint32_t n = count > DSID_BATCH ? DSID_BATCH : count;
        if (op == DSID_WRITE) memcpy(stage, p, n * 512);
        DC_FlushRange(stage, n * 512);
        if (!request(op, sector, n, (uint32_t)stage)) return false;
        if (op == DSID_READ)
        {
            DC_InvalidateRange(stage, n * 512);
            memcpy(p, stage, n * 512);
        }
        count -= n;
        sector += n;
        p += n * 512;
    }
    return true;
}

static bool read_sd(sec_t s, sec_t n, void *p) { return transfer(DSID_READ, s, n, p); }
static bool write_sd(sec_t s, sec_t n, const void *p) { return transfer(DSID_WRITE, s, n, (void *)p); }

const DISC_INTERFACE *__real_dldiGetInternal(void);
const DISC_INTERFACE *__wrap_dldiGetInternal(void)
{
    static DISC_INTERFACE sd = {
        .ioType = 0x44495344, .startup = start, .isInserted = inserted,
        .readSectors = read_sd, .writeSectors = write_sd, .clearStatus = done, .shutdown = done
    };
    const DLDI_INTERFACE *d = io_dldi_data;
    if (d && d->ioInterface.ioType == sd.ioType &&
        !memcmp(d->friendlyName, "DSI 3DS sd card", sizeof("DSI 3DS sd card")))
    {
        // nds-bootstrap defaults to the DS clock even on an internal
        // DSi SD. A dense 24/96 FLAC plus the SD copy can outrun it.
        // Only request the fast clock if the launcher exposed SCFG.
        if (REG_SCFG_EXT & SCFG_EXT_SCFG_MBK_REG) setCpuClock(true);
        sd.features = d->ioInterface.features & (FEATURE_MEDIUM_CANREAD | FEATURE_MEDIUM_CANWRITE);
        return &sd;
    }
    return __real_dldiGetInternal();
}
