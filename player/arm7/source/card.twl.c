// Removable SD transfers in DSi mode only. Keep this with the SDK's
// TWL storage routines, outside the DS-compatible ARM7 stack area.
#include <nds.h>
#include <nds/arm7/sdmmc.h>
#include <nds/fifomessages.h>

#include "sd_poll.h"

// BlocksDS 1.23 normally passes NULL to the SD driver for aligned buffers
// and waits for NDMA1. With the controller hidden or disabled, give the
// driver the actual buffer for its CPU transfer path. Do not retry writes.
static bool sd_cpu, sd_poll, sd_removed;

static bool missing(const Tmio *r)
{
    return (r->sd_status & (SD_STATUS_DETECT | SD_STATUS_REMOVE)) != SD_STATUS_DETECT;
}

static bool poll_required(void)
{
    if (!(REG_AUXIE & IRQ_SDMMC)) sd_poll = true;
    return sd_poll;
}

// Even a CPU transfer in libnds waits for the response and data-end
// interrupts. On the recovery path use the same bounded port-0 polling
// as DSID. Leave eMMC, Wi-Fi and ordinary SD transfers with the SDK.
extern u32 __real_TMIO_sendCommand(TmioPort *port, u16 command, u32 arg);
u32 __wrap_TMIO_sendCommand(TmioPort *port, u16 command, u32 arg)
{
    if (port->portNum || !poll_required()) return __real_TMIO_sendCommand(port, command, arg);
    if (sd_removed) return SD_STATUS_ERR_ILL_ACC;
    Tmio *r = getTmioRegs(0);
    const u32 mask = r->sd_status_mask;
    r->sd_status_mask = SD_STATUS_MASK_ALL;
    // A failed read/write makes libnds issue CMD12 or CMD13. Do not let
    // either clear REMOVE and reuse the old FAT state on a replacement
    // card. Ignore a pre-boot event during initialisation, before data.
    const bool data = (command & CMD_DATA_EN) != 0;
    if (data && missing(r)) sd_removed = true;
    u32 result = sd_removed ? SD_STATUS_ERR_ILL_ACC : card_poll(port, command, arg, data);
    if (data && missing(r)) sd_removed = true;
    if (sd_removed) result = SD_STATUS_ERR_ILL_ACC;
    // Only clear command events. Preserve card insertion and removal.
    r->sd_status = SD_STATUS_CMD_BUSY | SD_STATUS_INSERT | SD_STATUS_REMOVE;
    r->sd_status_mask = mask;
    return result;
}

extern int __real_sdmmcMsgHandler(int bytes, void *user, FifoMessage *msg);
int __wrap_sdmmcMsgHandler(int bytes, void *user, FifoMessage *msg)
{
    if ((msg->type == SDMMC_SD_READ_SECTORS || msg->type == SDMMC_SD_WRITE_SECTORS) &&
        (sd_cpu || poll_required()))
    {
        if (sd_removed) return SDMMC_ERR_NO_CARD;
        const u32 sector = msg->sdParams.startsector, n = msg->sdParams.numsectors;
        void *buf = msg->sdParams.buffer;
        if (!buf || !n || n > UINT16_MAX) return SDMMC_ERR_INVAL_PARAM;
        if (msg->type == SDMMC_SD_READ_SECTORS)
            return SDMMC_readSectors(SDMMC_DEV_CARD, sector, buf, n);
        return SDMMC_writeSectors(SDMMC_DEV_CARD, sector, buf, n);
    }
    return __real_sdmmcMsgHandler(bytes, user, msg);
}

void card_prepare(void)
{
    // irqInit configures TMIO. Both it and the transfer engine must be
    // available by then. A locked SCFG may read zero even on working SD.
    uint32_t ext = REG_SCFG_EXT;
    if (ext & SCFG_EXT_SCFG_MBK_REG)
    {
        if (!(REG_SCFG_CLK & SCFG_CLK_SDMMC)) REG_SCFG_CLK |= SCFG_CLK_SDMMC;
        REG_SCFG_EXT = ext | SCFG_EXT_SDMMC | SCFG_EXT_NDMA;
    }
    sd_cpu = !(REG_SCFG_EXT & SCFG_EXT_NDMA);
    sd_poll = !(REG_KEYINPUT & KEY_L);
}
