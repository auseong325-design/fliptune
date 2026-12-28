.section .rodata
.balign 4
.global font12_bin
font12_bin:
#ifdef MUSIC_LANGUAGES
.incbin "build/font12.bin"
#else
.incbin "../arm9/data/font12.bin"
#endif
.balign 4
.global font16_bin
font16_bin:
#ifdef MUSIC_LANGUAGES
.incbin "build/font16.bin"
#else
.incbin "../arm9/data/font16.bin"
#endif
#ifdef MUSIC_LANGUAGES
.balign 4
.global world_twl_bin
world_twl_bin:
.incbin "../arm9/data/world.twl.bin"
.balign 32
.global curtain_twl_bin
curtain_twl_bin:
.incbin "../arm9/data/curtain.twl.bin"
#endif
.section .note.GNU-stack,"",@progbits
