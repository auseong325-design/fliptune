/* Peak allocations during module loading, in bytes. */
#ifndef MODULE_LIMITS_H
#define MODULE_LIMITS_H

#ifdef MUSIC_NTR
#define XMP_UNPACK_LIMIT (700u << 10)
#define XMP_DATA_LIMIT (1400u << 10)
#else
#define XMP_UNPACK_LIMIT (2000u << 10)
#define XMP_DATA_LIMIT (3300u << 10)
#endif

#endif
