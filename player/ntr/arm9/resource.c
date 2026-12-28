// ROM files are also installed on the card for loaders without a ROM path.
#include "resource.h"
#ifdef MUSIC_NTR
#include <filesystem.h>
#include <strings.h>
#endif

static const char *launch_path;

void resource_init(const char *path)
{
    launch_path = path;
}

#ifdef MUSIC_NTR
static bool mount_rom(void)
{
    // With NULL, a failed argv lookup makes libnds probe Slot-2. A DSi
    // in DS mode can abort on that access. An explicit path fails cleanly.
    if (!launch_path || !*launch_path) return false;
    if (nitroFSInit(launch_path)) return true;
    // Older TWiLight menus sometimes concatenate directory and file.
    // Only repair the known install path. Otherwise use the card copy.
    if (!strcasecmp(launch_path, "fat:/romsds_music.nds"))
        return nitroFSInit("fat:/roms/ds_music.nds");
    return false;
}
#endif

FILE *resource_open(const char *name, int source)
{
    char path[64];
#ifdef MUSIC_NTR
    static int rom = -1;
    if (!source)
    {
        if (rom < 0) rom = mount_rom();
        if (!rom) return NULL;
    }
#endif
    int n = snprintf(path, sizeof(path), "%s%s.bin", source ? "fat:/_dsmusic/" : "nitro:/", name);
    return n >= 0 && n < (int)sizeof(path) ? fopen(path, "rb") : NULL;
}

uint32_t resource_crc(uint32_t crc, const uint8_t *p, uint32_t n)
{
    static const uint32_t half[16] = {
        0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
    while (n--)
    {
        crc ^= *p++;
        crc = crc >> 4 ^ half[crc & 15];
        crc = crc >> 4 ^ half[crc & 15];
    }
    return crc;
}
