/* Extended Module Player
 * Copyright (C) 1996-2026 Claudio Matsuoka and Hipolito Carraro Jr
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

/* Fliptune changes copyright (c) 2026 the 3DS Fliptune contributors.
 * MIT, see ../LICENSE.fliptune. */

/* Based on the DIGI Booster player v1.6 by Tap (Tomasz Piasta), with the
 * help of Louise Heimann <louise.heimann@softhome.net>. The following
 * DIGI Booster effects are _NOT_ recognized by this player:
 *
 * 8xx robot
 * e00 filter off
 * e01 filter on
 * e30 backwd play sample
 * e31 backwd play sample+loop
 * e50 channel off
 * e51 channel on
 * e8x sample offset 2
 * e9x retrace
 */

#include "loader.h"

enum { DIGI_HEADER = 1572, DIGI_TITLE = 610 };

static int digi_header(const uint8 *h)
{
	return !memcmp(h, "DIGI Booster module", 19) &&
		h[25] >= 1 && h[25] <= 8 && h[47] <= 127;
}

static int digi_test(HIO_HANDLE *f, char *title, const int start)
{
	uint8 h[48];
	if (hio_size(f) < DIGI_HEADER || hio_read(h, 1, 48, f) != 48 || !digi_header(h))
		return -1;
	/* There are 31 entries in each sample table. */
	if (title) {
		if (hio_seek(f, start + DIGI_TITLE, SEEK_SET) < 0)
			return -1;
		libxmp_read_title(f, title, 32);
	}
	return 0;
}

static int digi_event(HIO_HANDLE *f, struct xmp_event *e)
{
	uint8 b[4];
	if (hio_read(b, 1, 4, f) != 4)
		return -1;
	libxmp_decode_protracker_event(e, b);
	switch (e->fxt) {
	case 0x08: /* Robot */
		e->fxt = e->fxp = 0;
		break;
	case 0x0e:
		switch (MSN(e->fxp)) {
		case 0x00:
		case 0x03:
		case 0x05:
		case 0x08:
		case 0x09:
			e->fxt = e->fxp = 0;
			break;
		case 0x04:
			e->fxt = 0x0c;
			e->fxp = 0;
			break;
		}
	}
	return 0;
}

static int digi_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
	struct xmp_module *mod = &m->mod;
	uint8 *h = (uint8 *)hio_scratch(f, DIGI_HEADER);
	int i, ch, row;

	if (!h || hio_read(h, 1, DIGI_HEADER, f) != DIGI_HEADER || !digi_header(h))
		return -1;
	mod->ins = mod->smp = 31;
	mod->chn = h[25];
	mod->pat = h[46] + 1;
	mod->len = h[47] + 1;
	mod->trk = mod->pat * mod->chn;
	m->period_type = PERIOD_MODRNG;
	libxmp_copy_adjust(mod->name, h + DIGI_TITLE, 32);
	for (i = 0; i < mod->len; i++) {
		if (h[48 + i] >= mod->pat)
			return -1;
		mod->xxo[i] = h[48 + i];
	}

	if (libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0)
		return -1;
	for (i = 0; i < 31; i++) {
		struct xmp_sample *s = &mod->xxs[i];
		struct xmp_instrument *ins = &mod->xxi[i];
		uint32 len = readmem32b(h + 176 + 4 * i);
		uint32 loop = readmem32b(h + 300 + 4 * i);
		uint32 repeat = readmem32b(h + 424 + 4 * i);
		if (!len)
			continue;
		if (len > MAX_SAMPLE_SIZE || libxmp_alloc_subinstrument(mod, i, 1) < 0)
			return -1;
		s->len = len;
		if (loop < len && repeat && repeat <= len - loop) {
			s->lps = loop;
			s->lpe = loop + repeat;
			s->flg = XMP_SAMPLE_LOOP;
		}
		ins->nsm = 1;
		ins->sub->vol = MIN(h[548 + i], 64);
		ins->sub->fin = (int8)(h[579 + i] << 4);
		ins->sub->pan = XMP_INST_NO_DEFAULT_PAN;
		ins->sub->sid = i;
		libxmp_instrument_name(mod, i, h + 642 + 30 * i, 30);
	}

	for (i = 0; i < mod->pat; i++) {
		if (libxmp_alloc_pattern_tracks(mod, i, 64) < 0)
			return -1;
		if (h[26]) {
			uint8 mask[64];
			int bytes = hio_read16b(f);
			if (bytes < 64 || bytes > 64 + 256 * mod->chn ||
			    hio_read(mask, 1, 64, f) != 64)
				return -1;
			bytes -= 64;
			for (row = 0; row < 64; row++) {
				for (ch = 0; ch < mod->chn; ch++) {
					if (!(mask[row] & (0x80 >> ch)))
						continue;
					if (bytes < 4 || digi_event(f, &EVENT(i, ch, row)) < 0)
						return -1;
					bytes -= 4;
				}
			}
			if (bytes)
				return -1;
		} else {
			/* Unpacked data runs down each channel in turn. */
			for (ch = 0; ch < mod->chn; ch++) {
				for (row = 0; row < 64; row++) {
					if (digi_event(f, &EVENT(i, ch, row)) < 0)
						return -1;
				}
			}
		}
		libxmp_pack_tracks(m, i + 1);
	}
	for (i = 0; i < 31; i++) {
		if (mod->xxs[i].len > hio_size(f) - hio_tell(f) ||
		    libxmp_load_sample(m, f, 0, &mod->xxs[i], NULL) < 0)
			return -1;
	}
	return hio_error(f) ? -1 : 0;
}

const struct format_loader libxmp_loader_digi = {
	"DIGI Booster", digi_test, digi_load
};
