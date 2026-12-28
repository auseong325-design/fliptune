# Xiph Speex 1.2.1, private fixed-point decoder subset. VBR *decoding*
# is unaffected by DISABLE_VBR, which removes the encoder's rate control.
$(F)/speex/%.o: CFLAGS += -I$(FP)formats.twl/speex/libspeex \
    -DFIXED_POINT -DDISABLE_ENCODER -DDISABLE_FLOAT_API -DDISABLE_VBR \
    -DDISABLE_WARNINGS -DDISABLE_NOTIFICATIONS -DEXPORT=
