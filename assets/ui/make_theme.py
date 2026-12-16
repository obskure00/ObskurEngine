#!/usr/bin/env python3
"""Draws the engine's stock UI theme (ARCHITECTURE.md §12, roadmap M9.5).

Writes theme.png (the 9-slices and icons) and theme.json (the theme the toolkit reads,
ui/theme.hpp): a dusk palette that matches the showcase, gold edges for focus.

Run from the repository root: python3 assets/ui/make_theme.py
"""
import json
import os
import struct
import zlib

W, H = 64, 16
px = [[(0, 0, 0, 0)] * W for _ in range(H)]

GOLD = (214, 182, 120, 255)
GOLD_DARK = (140, 108, 70, 255)
RIM = (66, 50, 44, 255)
INK = (24, 20, 34, 240)
BUTTON = (52, 42, 68, 255)
BUTTON_EDGE = (88, 74, 106, 255)
FOCUS = (86, 64, 104, 255)
DISABLED = (36, 32, 44, 255)
DISABLED_EDGE = (54, 50, 62, 255)
TRACK = (18, 14, 24, 255)
FILL = (196, 150, 84, 255)
TEXT = (220, 212, 196, 255)
CLEAR = (0, 0, 0, 0)


def box(x0, y0, w, h, edge, fill, corner=CLEAR, inner=None, bottom=True):
    for y in range(h):
        for x in range(w):
            on_edge = x in (0, w - 1) or y == 0 or (bottom and y == h - 1)
            c = edge if on_edge else fill
            if inner and not on_edge and (x in (1, w - 2) or y == 1 or (bottom and y == h - 2)):
                c = inner
            if (x in (0, w - 1)) and (y in (0, h - 1)) and (bottom or y == 0):
                c = corner
            px[y0 + y][x0 + x] = c


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    box(0, 0, 9, 9, GOLD, INK, inner=RIM)                 # panel
    box(9, 0, 7, 7, BUTTON_EDGE, BUTTON)                  # button
    box(16, 0, 7, 7, GOLD, FOCUS)                         # button.focused
    box(23, 0, 7, 7, DISABLED_EDGE, DISABLED)             # button.disabled
    box(30, 0, 7, 7, BUTTON_EDGE, BUTTON, bottom=False)   # tab
    box(37, 0, 7, 7, GOLD_DARK, FOCUS, bottom=False)      # tab.active
    box(44, 0, 7, 7, GOLD, FOCUS, bottom=False)           # tab.focused
    box(51, 0, 5, 3, TRACK, TRACK)                        # track
    box(56, 0, 5, 3, FILL, FILL)                          # fill
    box(0, 9, 7, 7, TEXT, TRACK)                          # check.off
    box(7, 9, 7, 7, TEXT, TRACK)                          # check.on
    for y in range(2, 5):
        for x in range(2, 5):
            px[9 + y][7 + x] = GOLD
    box(14, 9, 3, 7, TEXT, TEXT)                          # knob
    box(17, 9, 3, 7, GOLD, (255, 244, 214, 255))          # knob.focused

    raw = b"".join(b"\x00" + bytes(v for p in row for v in p) for row in px)

    def chunk(tag, data):
        c = tag + data
        return struct.pack(">I", len(data)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    with open(os.path.join(here, "theme.png"), "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(raw, 9)))
        f.write(chunk(b"IEND", b""))

    theme = {
        "font": "ui/pixel5x7.json",
        "image": "ui/theme.png",
        "padding": 4,
        "gap": 2,
        "colours": {
            "text": "#dcd4c4",
            "textFocused": "#fff4d6",
            "textDisabled": "#6e6878",
            "title": "#d6b678",
            "accent": "#d6b678",
            "track": "#120e18",
            "dim": "#0c0a14a0",
        },
        "slices": {
            "panel": {"src": [0, 0, 9, 9], "border": [3, 3, 3, 3]},
            "modal": {"src": [0, 0, 9, 9], "border": [3, 3, 3, 3]},
            "button": {"src": [9, 0, 7, 7], "border": [2, 2, 2, 2]},
            "button.focused": {"src": [16, 0, 7, 7], "border": [2, 2, 2, 2]},
            "button.disabled": {"src": [23, 0, 7, 7], "border": [2, 2, 2, 2]},
            "tab": {"src": [30, 0, 7, 7], "border": [2, 2, 2, 1]},
            "tab.active": {"src": [37, 0, 7, 7], "border": [2, 2, 2, 1]},
            "tab.focused": {"src": [44, 0, 7, 7], "border": [2, 2, 2, 1]},
            "track": {"src": [51, 0, 5, 3], "border": [1, 1, 1, 1]},
            "fill": {"src": [56, 0, 5, 3], "border": [1, 1, 1, 1]},
        },
        "icons": {
            "check.off": [0, 9, 7, 7],
            "check.on": [7, 9, 7, 7],
            "knob": [14, 9, 3, 7],
            "knob.focused": [17, 9, 3, 7],
        },
        "sounds": {},
    }
    with open(os.path.join(here, "theme.json"), "w") as f:
        json.dump(theme, f, indent=2)
        f.write("\n")


if __name__ == "__main__":
    main()
