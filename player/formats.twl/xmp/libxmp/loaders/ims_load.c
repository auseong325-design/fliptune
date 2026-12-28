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

/* Loader for Images Music System modules based on the EP replayer.
 *
 * Date: Thu, 19 Apr 2001 19:13:06 +0200
 * From: Michael Doering <mldoering@gmx.net>
 *
 * I just "stumbled" upon something about the Unic.3C format when I was
 * testing replayers for the upcoming UADE 0.21 that might be also
 * interesting to you for xmp. The "Beastbusters" tune is not a UNIC file :)
 * It's actually a different Format, although obviously related, called
 * "Images Music System".
 *
 * I was testing the replayer from the Wanted Team with one of their test
 * tunes, among them also the beastbuster music. When I first listened to
 * it, I knew I have heard it somewhere, a bit different but it was alike.
 * This one had more/richer percussions and there was no strange beep in
 * the bg. ;) After some searching on my HD I found it among the xmp test
 * tunes as a UNIC file.
 */

#include "loader.h"
#include "../period.h"

/* Each IMS pattern is 4 channels x 64 rows x 3 bytes. The last four
 * bytes of the header are a sample offset, not a MOD signature. */
enum { IMS_HEADER = 1084, IMS_PATTERN = 768 };

static uint8 *ims_header(HIO_HANDLE *f, int *patterns)
{
	uint8 *h;
	unsigned bytes = 0;
	int i, maxpat = 0;

	if (hio_size(f) < IMS_HEADER + IMS_PATTERN + 8)
		return NULL;
	h = (uint8 *)hio_scratch(f, IMS_HEADER);
	if (!h || hio_read(h, 1, IMS_HEADER, f) != IMS_HEADER)
		return NULL;
	if (h[950] > 127 || h[951] >= h[950])
		return NULL;
	/* Some files store more patterns after the end of the song. */
	for (i = 0; i < 128; i++)
		maxpat = MAX(maxpat, h[952 + i]);
	*patterns = maxpat + 1;
	if (*patterns > 127 || readmem32b(h + 1080) != IMS_HEADER + *patterns * IMS_PATTERN)
		return NULL;

	for (i = 0; i < 31; i++) {
		uint8 *s = h + 20 + 30 * i;
		unsigned len = readmem16b(s + 22);
		if (libxmp_test_name(s, 22, 0) < 0 || s[24] || s[25] > 64 ||
		    len > 0x8000 || readmem16b(s + 26) > len ||
		    (len && readmem16b(s + 28) > 2 * len))
			return NULL;
		bytes += 2 * len;
	}
	if (bytes < 8 || bytes + readmem32b(h + 1080) > hio_size(f))
		return NULL;
	return h;
}

static int ims_test(HIO_HANDLE *f, char *title, const int start)
{
	int patterns;
	uint8 *h = ims_header(f, &patterns);
	if (!h)
		return -1;
	if (title)
		libxmp_copy_adjust(title, h, 20);
	return 0;
}

static int ims_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
	struct xmp_module *mod = &m->mod;
	uint8 *h = ims_header(f, &mod->pat);
	int i, row, ch;

	if (!h)
		return -1;
	mod->chn = 4;
	mod->ins = mod->smp = 31;
	mod->trk = mod->chn * mod->pat;
	mod->len = h[950];
	mod->rst = h[951];
	memcpy(mod->xxo, h + 952, 128);
	libxmp_copy_adjust(mod->name, h, 20);
	m->period_type = PERIOD_MODRNG;
	if (libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0)
		return -1;

	for (i = 0; i < mod->ins; i++) {
		uint8 *s = h + 20 + 30 * i;
		struct xmp_sample *sample = &mod->xxs[i];
		struct xmp_instrument *ins = &mod->xxi[i];
		sample->len = 2 * readmem16b(s + 22);
		if (!sample->len)
			continue;
		if (libxmp_alloc_subinstrument(mod, i, 1) < 0)
			return -1;
		sample->lps = 2 * readmem16b(s + 26);
		sample->lpe = sample->lps + 2 * readmem16b(s + 28);
		if (sample->lpe - sample->lps > 2)
			sample->flg = XMP_SAMPLE_LOOP;
		ins->nsm = 1;
		ins->sub->vol = s[25];
		ins->sub->pan = XMP_INST_NO_DEFAULT_PAN;
		ins->sub->sid = i;
		libxmp_instrument_name(mod, i, s, 22);
	}

	for (i = 0; i < mod->pat; i++) {
		if (libxmp_alloc_pattern_tracks(mod, i, 64) < 0)
			return -1;
		for (row = 0; row < 64; row++) {
			uint8 line[12];
			if (hio_read(line, 1, 12, f) != 12)
				return -1;
			for (ch = 0; ch < 4; ch++) {
				const uint8 *p = line + 3 * ch;
				struct xmp_event *e = &EVENT(i, ch, row);
				/* Fliptune pitch correction. Zero is a note, 63 is blank. */
				if ((p[0] & 63) != 63)
					e->note = (p[0] & 63) + 37;
				e->ins = ((p[0] & 0x40) >> 2) | MSN(p[1]);
				e->fxt = LSN(p[1]);
				e->fxp = p[2];
				libxmp_disable_continue_fx(e);
				if (e->fxt == FX_BREAK)
					e->fxp = (e->fxp / 10) << 4 | (e->fxp % 10);
			}
		}
		libxmp_pack_tracks(m, i + 1);
	}
	for (i = 0; i < mod->smp; i++) {
		if (libxmp_load_sample(m, f, 0, &mod->xxs[i], NULL) < 0)
			return -1;
	}
	return hio_error(f) ? -1 : 0;
}

const struct format_loader libxmp_loader_ims = {
	"Images Music System", ims_test, ims_load
};
