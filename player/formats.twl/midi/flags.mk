$(F)/midi/bank_data.o $(F)/midi/bank_data.c.o: CFLAGS += -DMIDI_DIR='"$(FP)formats.twl/midi/"'
$(F)/midi/bank_data.o $(F)/midi/bank_data.c.o: $(wildcard $(FP)formats.twl/midi/*.bin)
# These readers run only at open/probe. Keep the resident codec small.
ifeq ($(FP),)
$(F)/midi/dos.o $(F)/midi/dos.c.o $(F)/midi/xmi.o $(F)/midi/xmi.c.o: CFLAGS += -mthumb -Os
endif
