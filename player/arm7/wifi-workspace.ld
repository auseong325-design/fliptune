/* In a locked DSiWare layout WRAM-A may cover 037c0000..037fffff.
 * Then 03000000 is 32 KiB shared WRAM, mirrored every 0x8000. Keep
 * hot code, SD state and USB buffers there. Only the DSi Wi-Fi library's
 * zero-initialized workspace goes to a separate 16 KiB in main RAM.
 * The SDK leaves 02ff4000 and above for the loader. */
SECTIONS
{
    .wifi_workspace 0x02ff0000 (NOLOAD) :
    {
        __wifi_workspace_start = .;
        *libdswifi7.a:*.twl.*(.bss .bss.* COMMON)
        . = ALIGN(4);
        __wifi_workspace_end = .;
    } :NONE
}
INSERT BEFORE .twl;
ASSERT(__shared_wram_size == 32768, "The locked layout needs all 32 KiB of shared WRAM")
ASSERT(__wifi_workspace_end > __wifi_workspace_start, "Missing DSi Wi-Fi workspace")
ASSERT(__wifi_workspace_end <= 0x02ff4000, "Wi-Fi workspace overlaps loader")
ASSERT(__arm7i_start__ == 0x03000000 && __twl_end__ <= 0x03007000, "Keep 4 KiB of ARM7 heap before WRAM wraps")
