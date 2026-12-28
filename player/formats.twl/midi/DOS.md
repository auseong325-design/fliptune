# DOS sequence readers

`dos.c` and `xmi.c` are original implementations based on published format descriptions.
They use the existing sequencer, GM bank and optional SoundFont. No converter source, drivers, game music,
ROM data or instrument libraries were imported for these readers.

- **Doom MUS** uses the DMX signature, a 140 Hz clock, per-channel velocity and MIDI channel 10 for percussion.
  The player stops at the score end. Other formats called MUS and the 70 Hz variation are outside this reader.
  See [MUS Format on ModdingWiki](https://moddingwiki.shikadi.net/wiki/MUS_Format).
- **Miles XMI** accepts a stand-alone `FORM XMID` or a `CAT XMID` with or without `FORM XDIR`.
  The directory is checked against bounded IFF chunks. `file.xmi*2` selects the second song.
  Only the selected `EVNT` payload is buffered. Timing stays at 120 Hz across tempo events.
  Bank select and one FOR/NEXT section are supported. Branch destinations, callbacks, channel protection,
  custom timbres and nested loops are outside the standalone player.
  See [Malvineous's XMI Format on ModdingWiki](https://moddingwiki.shikadi.net/wiki/XMI_Format)
  and the [VGMPF timing notes](https://vgmpf.com/Wiki/index.php?title=XMI).
- **HMI and HMP** accept `HMI-MIDISONG061595`, `HMIMIDIP` and `HMIMIDIP013195`.
  Tracks merge in tick order. HMI notes have durations and HMP uses reversed delay encoding.
  The initial tick rate comes from HMI offset `0xd4` or HMP offset `0x38`. Tempo events use 60 ticks per quarter.
  HMP supports one global controller 110/111 loop. The player skips HMI FE records and does not follow
  conditional branches, emulate hardware-specific track routing or unpack compressed variants.
  See [WHS and Dan Wentz's layout notes](https://github.com/Mindwerks/wildmidi/issues/75)
  and Chris Ison's [HMI](https://github.com/Mindwerks/wildmidi/blob/master/docs/formats/HmiFileFormat.txt)
  and [HMP](https://github.com/Mindwerks/wildmidi/blob/master/docs/formats/HmpFileFormat.txt)
  field descriptions (WildMidi Developers, 2014, CC BY-SA 4.0).

Each input score and its expanded event stream must separately fit in 512 KiB on DS or 3 MiB on DSi.
The readers allow 64 simultaneous tracks, 128 pending note durations, 512 event steps per synth block
and two hours of linear time. The existing player handles the tail and fade. A new strike of the same key
retires its previous duration. Extra state and the input buffer are released before instrument loading.

From `player/tests/formats`, run `python3 test_dos.py DIRECTORY` to generate five synthetic files.
With the host decoders built, `python3 run.py dos midi` checks PCM against equivalent MIDI, subsong
selection, seek accuracy, size limits and malformed inputs. The wet seek comparison uses MIDI as
the reference because the synth rebuilds only a short history of reverb when jumping.
