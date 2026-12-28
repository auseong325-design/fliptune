#ifndef NTR_RESOURCE_H__
#define NTR_RESOURCE_H__
#include <stdio.h>
#include <stdint.h>

// Pass argv[0] once at startup. The first request mounts the ROM lazily.
void resource_init(const char *path);

// source 0 is NitroFS, source 1 is the copy beside the user's settings.
FILE *resource_open(const char *name, int source);
uint32_t resource_crc(uint32_t crc, const uint8_t *p, uint32_t n);
#endif
