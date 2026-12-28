"""Check the SDK's DS window, the TWL overlay and the ARM7 stack."""
from pathlib import Path
import os
import subprocess

tool = Path(os.environ["WONDERFUL_TOOLCHAIN"]) / "toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-nm"

def table(core):
    listing = subprocess.check_output([tool, f"player/build/arm{core}.elf"], text=True)
    return {row[2]:int(row[0],16) for line in listing.splitlines() if len(row:=line.split())==3}

seven, nine = table(7), table(9)
room = seven["__sp_usr"] - seven["__end__"]
reserve = 0x2380000 - nine["__end__"]
assert room >= 16384 and reserve >= 8192
# With WRAM-A at 037c0000 the ARM7i image, BSS and heap have just
# 32 KiB at 03000000. Leave at least 4 KiB for the heap in either layout.
available = 0x03008000 - seven["__twl_end__"]
assert seven["__arm7i_start__"] == 0x03000000 and available >= 4096
base, end = seven["__wifi_workspace_start"], seven["__wifi_workspace_end"]
assert base == 0x02ff0000 and base < end <= 0x02ff4000
print("ARM7 heap before WRAM mirror:", available, "bytes, Wi-Fi in main RAM:", end - base, "bytes")
# Decoders and the drawer live in the DSi-only area. The gap below
# ARM7 Wi-Fi must hold an 8 MiB song for USB (experiments/usb).
assert nine["__twl_end__"] < 0x2760000 and base - nine["__twl_end__"] >= 8 * 1024**2
for name in ("Wifi_ConnectWfcAP","link_session","link_request","mbedtls_ssl_handshake","session"):
    assert nine["__end__"] <= nine[name] < nine["__twl_end__"], name
assert nine["session"] % 32 == 0
print("ARM7 gap to stack top:",room,"bytes")
print("ARM9 DS link window remaining:",reserve,"bytes, TWL static end:",hex(nine["__twl_end__"]),
      "room below ARM7 Wi-Fi:",base - nine["__twl_end__"])
print("ARM9 network libraries, worker code and aligned transfer buffer in TWL area")
