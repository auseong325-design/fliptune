// Bounded FIFO transactions for a removable DSi SD card. ARM7 only.
#ifndef MUSIC_SD_POLL_H
#define MUSIC_SD_POLL_H
#include <nds/arm7/tmio.h>
#include <nds/mmc/sd_spec.h>
#include <string.h>

// The controller reports timeouts too. Bound each wait independently in
// case the hardware was never enabled. No timeout replays a sector write.
static uint32_t card_wait(Tmio *r, uint32_t status, uint16_t mask, uint16_t want)
{
    for (unsigned tries = 0; tries < 1000000; ++tries)
    {
        const uint32_t s = r->sd_status;
        if (s & SD_STATUS_MASK_ERR) return s & SD_STATUS_MASK_ERR;
        if (!(s & SD_STATUS_DETECT) || (s & SD_STATUS_REMOVE)) return SD_STATUS_ERR_ILL_ACC;
        if ((s & status) == status && (!mask || (r->sd_fifo32_cnt & mask) == want)) return 0;
    }
    return SD_STATUS_ERR_DATA_TIMEOUT;
}

// The caller has masked controller 0 interrupts and supplied a normal
// sector buffer (no DMA). The NTR caller also limits its shared buffer.
static uint32_t card_poll(TmioPort *port, uint16_t command, uint32_t arg, bool online)
{
    const unsigned blocks = (command & CMD_DATA_EN) ? port->blocks : 0;
    if (port->portNum || ((command & CMD_DATA_EN) &&
        (!blocks || !port->buf || port->sd_blocklen != 512 ||
         port->callback_function))) return SD_STATUS_ERR_ILL_ACC;
    Tmio *r = getTmioRegs(0);
    if (online && (r->sd_status & SD_STATUS_REMOVE)) return SD_STATUS_ERR_ILL_ACC;
    r->sd_status = SD_STATUS_CMD_BUSY;
    r->sd_portsel = SD_PORTSEL_P0;
    r->sd_clk_ctrl = port->sd_clk_ctrl;
    r->sd_blocklen = r->sd_blocklen32 = port->sd_blocklen;
    r->sd_option = port->sd_option;
    r->sd_blockcount = r->sd_blockcount32 = blocks;
    r->sd_stop = SD_STOP_AUTO_STOP;
    r->sd_arg = arg;
    r->sd_fifo32_cnt = SD_FIFO32_EN | SD_FIFO32_CLEAR;
    r->sd_cmd = command | (blocks > 1 ? CMD_MULTI_DATA : 0);
    uint32_t error = card_wait(r, SD_STATUS_RESP_END, 0, 0);
    if (error) return error;
    if ((command & CMD_RESP_MASK) == CMD_RESP_R2)
    {
        // The 136-bit response is shifted by one byte on this controller.
        for (unsigned i = 0; i < 4; ++i)
            port->resp[i] = (r->sd_resp[3-i] << 8) | (i == 3 ? 0 : r->sd_resp[2-i] >> 24);
    }
    else port->resp[0] = r->sd_resp[0];
    // A clean bus transaction can still carry a failed card command.
    // Only block reads and writes have a data phase on this path.
    if (blocks && (port->resp[0] & (SD_R1_ERR_ALL | SD_R1_CARD_IS_LOCKED)))
        return SD_STATUS_ERR_ILL_ACC;

    uint8_t *p = port->buf;
    const bool read = command & CMD_DATA_R;
    for (unsigned b = 0; b < blocks; ++b)
    {
        error = read ? card_wait(r, 0, SD_FIFO32_FULL, SD_FIFO32_FULL)
                     : card_wait(r, 0, SD_FIFO32_NOT_EMPTY, 0);
        if (error) return error;
        if (!((uintptr_t)p & 3))
        {
            uint32_t *words = (uint32_t *)p;
            if (read) for (unsigned i = 0; i < 128; ++i) *words++ = r->sd_fifo32;
            else for (unsigned i = 0; i < 128; ++i) r->sd_fifo32 = *words++;
        }
        else
        {
            // The public filesystem API permits unaligned caller buffers.
            for (unsigned i = 0; i < 512; i += 4)
            {
                uint32_t w;
                if (read) { w = r->sd_fifo32; memcpy(p + i, &w, 4); }
                else { memcpy(&w, p + i, 4); r->sd_fifo32 = w; }
            }
        }
        p += 512;
    }
    return blocks ? card_wait(r, SD_STATUS_DATA_END, 0, 0) : 0;
}

#endif
