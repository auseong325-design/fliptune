// DS-mode homebrew launched from an internal SD by nds-bootstrap. The
// ARM7 can have SD access even without the DSi IRQ dispatcher. Use the
// BlocksDS card protocol with polled I/O to controller 0, port 0 only.
#include <nds.h>
#include <nds/arm7/sdmmc.h>
#include "sd_poll.h"
#include "sd.h"

static bool online, failed;
static uint32_t sectors;

// A locked ARM7 can report TWL at startup even for a DS-only binary.
// The SDK device-list routine would then enter a missing .twl section
// before signalling that the ARM9 may proceed. Keep the loader's argv.
void __wrap_check_device_list(void)
{
    extern bool __dsimode;
    __dsimode = false;
}

uint32_t __wrap_TMIO_sendCommand(TmioPort *port, uint16_t command, uint32_t arg)
{
    if ((command & CMD_DATA_EN) && (port->blocks > DSID_BATCH || ((uintptr_t)port->buf & 3)))
        return SD_STATUS_ERR_ILL_ACC;
    return card_poll(port, command, arg, online);
}

static bool start(void)
{
    Tmio *r = getTmioRegs(0);
    if (failed || !TMIO_cardDetected() || r->sd_status == UINT32_MAX) return false;
    if (online) return true;
    r->sd_status_mask = SD_STATUS_MASK_ALL;
    r->sd_fifo32_cnt = SD_FIFO32_CLEAR | SD_FIFO32_EN;
    r->dma_ext_mode = TMIO_DMA_EXT_DMA_MODE;
    r->soft_rst = TMIO_SOFT_RST_RST;
    r->soft_rst = TMIO_SOFT_RST_NORST;
    r->sd_status_mask = SD_STATUS_MASK_ALL;
    r->sdio_status_mask = SDIO_STATUS_MASK_ALL;
    if (SDMMC_init(SDMMC_DEV_CARD) != SDMMC_ERR_NONE) return false;
    sectors = SDMMC_getSectors(SDMMC_DEV_CARD);
    online = sectors != 0;
    return online;
}

static bool run(const dsid_msg_t *m)
{
    if (m->op == DSID_START) return start();
    if (!online || failed) return false;
    Tmio *r = getTmioRegs(0);
    if (!TMIO_cardDetected() || (r->sd_status & SD_STATUS_REMOVE))
    {
        failed = true;
        return false;
    }
    if (m->op == DSID_STATUS) return true;
    if (!m->count || m->count > DSID_BATCH || m->sector >= sectors ||
        m->count > sectors - m->sector || (m->addr & 31) ||
        m->addr < 0x02000000 || m->addr > 0x02400000 - m->count * 512) return false;
    uint32_t result;
    if (m->op == DSID_READ)
        result = SDMMC_readSectors(SDMMC_DEV_CARD, m->sector, (void *)m->addr, m->count);
    else if (m->op == DSID_WRITE && TMIO_cardWritable())
        result = SDMMC_writeSectors(SDMMC_DEV_CARD, m->sector, (void *)m->addr, m->count);
    else return false;
    // Never let a later save use cached FAT sectors after an I/O failure.
    if (result != SDMMC_ERR_NONE) failed = true;
    return !failed;
}

static void request(int bytes, void *unused)
{
    (void)unused;
    dsid_msg_t m;
    const bool ok = bytes == sizeof(m) && fifoGetDatamsg(DSID_FIFO, bytes, (u8 *)&m) == bytes && run(&m);
    fifoSendValue32(DSID_FIFO, ok);
}

void dsid_init(void) { fifoSetDatamsgHandler(DSID_FIFO, request, NULL); }
