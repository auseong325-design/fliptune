// Every music extension, the decoder behind it, and the players that link it.
// rust/queue/src/formats.rs mirrors the extensions for the browser, playlists
// and the library. tests/formats checks both lists against each other.
#ifndef FORMATS_H__
#define FORMATS_H__

#include "decoder.h"
#include "song_name.h"

enum {
    F_DSI = 1,      // DSi player
    F_DS = 2,       // DS player
    F_ALL = 3,
    F_SONGS = 4,    // One file can hold several numbered songs
};

#define MUSIC_FORMATS(X) \
    X("mp3", mp3_ops, F_ALL)     X("flac", flac_ops, F_ALL) \
    /* MPEG Layer I and II */ \
    X("mp2", mpa_ops, F_ALL)     X("mp1", mpa_ops, F_ALL)     X("mpa", mpa_ops, F_ALL) \
    X("m2a", mpa_ops, F_ALL)     X("m1a", mpa_ops, F_ALL) \
    /* PCM, ADPCM and G.711 */ \
    X("wav", pcm_ops, F_ALL)     X("wave", pcm_ops, F_ALL)    X("w64", pcm_ops, F_ALL) \
    X("aif", pcm_ops, F_ALL)     X("aiff", pcm_ops, F_ALL)    X("aifc", pcm_ops, F_ALL) \
    X("au", pcm_ops, F_ALL)      X("snd", pcm_ops, F_ALL)     X("caf", pcm_ops, F_ALL) \
    X("voc", pcm_ops, F_ALL) \
    X("8svx", pcm_ops, F_ALL)    X("aud", pcm_ops, F_ALL)     X("hcom", pcm_ops, F_ALL) \
    X("nist", pcm_ops, F_ALL)    X("sph", pcm_ops, F_ALL) \
    /* Ogg, MP4 and AAC */ \
    X("ogg", ogg_ops, F_ALL)     X("oga", ogg_ops, F_ALL)     X("opus", ogg_ops, F_ALL) \
    X("spx", speex_ops, F_ALL) \
    X("mpc", mpc_ops, F_ALL)     X("mpp", mpc_ops, F_ALL)     X("mp+", mpc_ops, F_ALL) \
    X("m4a", m4a_ops, F_ALL)     X("m4b", m4a_ops, F_ALL)     X("alac", m4a_ops, F_ALL) \
    X("m4r", m4a_ops, F_ALL)     X("qoa", qoa_ops, F_ALL) \
    X("weba", web_ops, F_ALL)    X("mka", web_ops, F_ALL) \
    X("lopus", web_ops, F_ALL)   X("nop", web_ops, F_ALL) \
    X("aac", adts_ops, F_ALL)    X("adts", adts_ops, F_ALL) \
    /* Lossless */ \
    X("shn", shn_ops, F_ALL) \
    X("tta", tta_ops, F_ALL)     X("wv", wv_ops, F_ALL) \
    X("ape", ape_ops, F_ALL)     X("mac", ape_ops, F_ALL) \
    X("wma", wma_ops, F_ALL)     X("asf", wma_ops, F_ALL) \
    /* Sequenced music with the built-in or a user bank */ \
    X("mid", midi_ops, F_ALL)    X("midi", midi_ops, F_ALL)   X("rmi", midi_ops, F_ALL) \
    X("kar", midi_ops, F_ALL)    X("rcp", midi_ops, F_ALL)    X("r36", midi_ops, F_ALL) \
    X("g36", midi_ops, F_ALL)    X("g18", midi_ops, F_ALL) \
    X("mus", midi_ops, F_ALL)    X("xmi", midi_ops, F_ALL | F_SONGS) \
    X("hmi", midi_ops, F_ALL)    X("hmp", midi_ops, F_ALL) \
    /* Trackers */ \
    X("mod", xmp_ops, F_ALL)     X("xm", xmp_ops, F_ALL)      X("s3m", xmp_ops, F_ALL) \
    X("it", xmp_ops, F_ALL)      X("mtm", xmp_ops, F_ALL)     X("669", xmp_ops, F_ALL) \
    X("med", xmp_ops, F_ALL)     X("stm", xmp_ops, F_ALL)     X("amf", xmp_ops, F_ALL) \
    X("gdm", xmp_ops, F_ALL)     X("ult", xmp_ops, F_ALL)     X("uni", xmp_ops, F_ALL) \
    X("asy", xmp_ops, F_ALL)     X("imf", xmp_ops, F_ALL)     X("okt", xmp_ops, F_ALL) \
    X("stx", xmp_ops, F_ALL)     X("far", xmp_ops, F_ALL)     X("ptm", xmp_ops, F_ALL) \
    X("dbm", xmp_ops, F_ALL)     X("mmd", xmp_ops, F_ALL)     X("nst", xmp_ops, F_ALL) \
    X("wow", xmp_ops, F_ALL)     X("psm", xmp_ops, F_ALL)     X("mdl", xmp_ops, F_ALL) \
    X("umx", xmp_ops, F_ALL)     X("rtm", xmp_ops, F_ALL)     X("liq", xmp_ops, F_ALL) \
    X("mmd0", xmp_ops, F_ALL)    X("mmd1", xmp_ops, F_ALL)    X("mmd2", xmp_ops, F_ALL) \
    X("mmd3", xmp_ops, F_ALL) \
    X("sfx", xmp_ops, F_ALL)     X("dsm", xmp_ops, F_ALL)     X("mt2", xmp_ops, F_DSI) \
    X("ims", xmp_ops, F_ALL)     X("digi", xmp_ops, F_ALL)    X("dtm", xmp_ops, F_ALL) \
    X("plm", xmp_ops, F_ALL)     X("c67", xmp_ops, F_ALL)     X("dmf", xmp_ops, F_ALL) \
    X("ams", xmp_ops, F_ALL)     X("gt2", xmp_ops, F_ALL)     X("j2b", xmp_ops, F_ALL) \
    X("symmod", xmp_ops, F_ALL)  X("mptm", xmp_ops, F_ALL) \
    X("ahx", hvl_ops, F_ALL | F_SONGS)   X("hvl", hvl_ops, F_ALL | F_SONGS) \
    /* Console and computer sound chips */ \
    X("nsf", gme_ops, F_ALL | F_SONGS)  X("nsfe", gme_ops, F_ALL | F_SONGS) \
    X("gbs", gme_ops, F_ALL | F_SONGS)  X("spc", gme_ops, F_ALL) \
    X("hes", gme_ops, F_ALL | F_SONGS)  X("ay", gme_ops, F_ALL | F_SONGS) \
    X("sap", gme_ops, F_ALL | F_SONGS)  X("kss", gme_ops, F_ALL | F_SONGS) \
    X("gym", gme_ops, F_ALL) \
    X("sid", sid_ops, F_ALL | F_SONGS)  X("psid", sid_ops, F_ALL | F_SONGS)  X("rsid", sid_ops, F_ALL | F_SONGS) \
    X("vgm", vgm_ops, F_ALL)     X("vgz", vgm_ops, F_ALL) \
    X("s98", vgm_ops, F_ALL)     X("dro", vgm_ops, F_ALL)     X("wlf", vgm_ops, F_ALL) \
    X("ym", vgm_ops, F_ALL)      X("vtx", vgm_ops, F_ALL)     X("psg", vgm_ops, F_ALL) \
    X("cmf", vgm_ops, F_ALL)     X("mdx", vgm_ops, F_ALL) \
    X("pt3", vgm_ops, F_ALL)     X("pt2", vgm_ops, F_ALL)     X("pt1", vgm_ops, F_ALL) \
    X("stc", vgm_ops, F_ALL)     X("stp", vgm_ops, F_ALL)     X("asc", vgm_ops, F_ALL) \
    X("psc", vgm_ops, F_ALL)     X("sqt", vgm_ops, F_ALL)     X("ftc", vgm_ops, F_ALL) \
    X("rad", vgm_ops, F_ALL)     X("hsc", vgm_ops, F_ALL)     X("lds", vgm_ops, F_ALL) \
    X("rix", vgm_ops, F_ALL) \
    /* Nintendo and other console streams */ \
    X("brstm", stream_ops, F_ALL)  X("bcstm", stream_ops, F_ALL)  X("bfstm", stream_ops, F_ALL) \
    X("brwav", stream_ops, F_ALL)  X("bcwav", stream_ops, F_ALL)  X("bfwav", stream_ops, F_ALL) \
    X("dsp", stream_ops, F_ALL)    X("strm", stream_ops, F_ALL)   X("swav", stream_ops, F_ALL) \
    X("adx", stream_ops, F_ALL)    X("vag", stream_ops, F_ALL) \
    X("bwav", stream_ops, F_ALL)   X("ast", stream_ops, F_ALL) \
    X("idsp", stream_ops, F_ALL)   X("hps", stream_ops, F_ALL)   X("bns", stream_ops, F_ALL) \
    X("mca", stream_ops, F_ALL)    X("rwsd", stream_ops, F_ALL)  X("brwsd", stream_ops, F_ALL) \
    X("ads", stream_ops, F_ALL)    X("ss2", stream_ops, F_ALL)   X("vgs", stream_ops, F_ALL) \
    X("msf", stream_ops, F_ALL)    X("xvag", stream_ops, F_ALL)  X("ktss", stream_ops, F_ALL) \
    /* DS, GBA and PlayStation sequences */ \
    X("sdat", sdat_ops, F_ALL | F_SONGS)  X("sseq", sdat_ops, F_ALL) \
    X("ncsf", sdat_ops, F_ALL | F_SONGS)  X("minincsf", sdat_ops, F_ALL) \
    X("2sf", sdat_ops, F_ALL)      X("mini2sf", sdat_ops, F_ALL) \
    X("gsf", gsf_ops, F_ALL)       X("minigsf", gsf_ops, F_ALL) \
    X("psf", psf_ops, F_DSI)       X("minipsf", psf_ops, F_DSI)

// "file.nsf*7" names song 7 of a container. '*' cannot occur in a FAT name.

typedef struct {
    const char *ext;
    const decoder_ops_t *ops;
    uint8_t flags;
} music_format_t;

const music_format_t *format_find(const char *path);
bool format_known(const char *path);         // The same for tools without the decoders
// Decoders to try for a file: by its first 64 bytes, by its name, then by its relatives.
// Songs often carry the extension of another format. NULL: no more attempts.
const decoder_ops_t *format_guess(const decoder_ops_t *named, const char *path, const uint8_t head[64], unsigned attempt);
// Length of the file part. *song: 1.., or 0 without a suffix.
size_t format_split(const char *path, unsigned *song);
// The name to show: that of the file, or "file #7". Valid until the fourth call after it.
const char *format_label(const char *path);

#endif
