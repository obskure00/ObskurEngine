"""Synthesize the engine's combat cues. No external samples or dependencies."""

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
    # A short bright contact, a lower double pulse for injury and a critical overtone.
    write("impact", .15, lambda t, x: .8 * tone(240 - 92 * x, t) + .26 * tone(960, t)
          + .28 * noise.uniform(-1, 1))
    write("hurt", .23, lambda t, x: (.78 + .34 * tone(16, t)) * tone(154 - 44 * x, t)
          + .32 * tone(295 - 70 * x, t) + .18 * noise.uniform(-1, 1))
    write("ring", .24, lambda t, x: .5 * tone(1210, t) + .25 * tone(1690, t))
