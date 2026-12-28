"""Renamed ROM with no argv or loose .toy files."""
from PIL import Image
from toy_moves.rings import check as check_tank

TOY = "rings"
INSIDE = "roms/nds/Fliptune.nds"
ENGLISH = True


def moves(t):
    t.wait(120).shot("calm").tap(92, 158, 20).shot("pressed")


def check(card):
    check_tank(card)
    with Image.open(card.out / "calm.png") as image:
        # Both yellow pump buttons and the blue body, not an error dialog.
        for x in (92, 160):
            r, g, b = image.getpixel((x, 192 + 158))
            assert min(r, g) > b + 40, (r, g, b)
        r, g, b = image.getpixel((81, 192 + 93))
        assert b > r + 32, (r, g, b)
