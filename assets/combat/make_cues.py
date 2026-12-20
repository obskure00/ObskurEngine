"""Synthesize the engine's five combat cues. No external samples or dependencies."""

import math
from pathlib import Path
import random
import struct
import wave

RATE = 24000


def write(name, duration, voice):
    frames = bytearray()
    for i in range(round(duration * RATE)):
        t = i / RATE
        x = t / duration
        envelope = min(t * 400, 1) * (1 - x) ** 2
        frames.extend(struct.pack("<h", round(5800 * envelope * voice(t, x))))
    with wave.open(str(Path(__file__).with_name(name + ".wav")), "wb") as wav:
        wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        wav.writeframes(frames)


def tone(hz, t):
    return math.sin(math.tau * hz * t)


if __name__ == "__main__":
    noise = random.Random(224)
    # A descending blade, an ascending string and a low repeated ground pulse.
    write("sweep", .18, lambda t, x: .8 * tone(720 - 290 * x, t) + .2 * noise.uniform(-1, 1))
    write("bow", .22, lambda t, x: tone(490 + 510 * x, t))
    write("pulse", .32, lambda t, x: tone(225, t) * (.55 + .45 * tone(10, t)))
    # Blunt contact with a separate metallic overtone on critical hits.
    write("impact", .13, lambda t, x: .7 * tone(180 - 80 * x, t) + .3 * noise.uniform(-1, 1))
    write("ring", .24, lambda t, x: .5 * tone(1210, t) + .25 * tone(1690, t))
