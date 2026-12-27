"""Made-up collector/healer .wav files for run.sh's voice checks: good ones, and
ones the merge must refuse. Usage: makewavs.py <folder>"""
import math
import os
import struct
import sys
import wave

NAMES = ("collector_complete.wav", "healer_complete.wav")


def tone(path, channels=1, rate=22050, seconds=0.5, width=2):
    n = int(rate * seconds)
    with wave.open(path, "wb") as w:
        w.setnchannels(channels), w.setsampwidth(width), w.setframerate(rate)
        if width == 2:
            w.writeframes(b"".join(struct.pack("<h", int(12000 * math.sin(k * 0.12))) * channels for k in range(n)))
        else:
            w.writeframes(bytes(128 for _ in range(n * channels)))


def folder(kind):
    d = os.path.join(sys.argv[1], kind)
    os.makedirs(d, exist_ok=True)
    return [os.path.join(d, n) for n in NAMES]


a, b = folder("good")
tone(a), tone(b, channels=2, rate=44100)
tone(folder("one")[0])  # only one of the two
for f in folder("bits8"):
    tone(f, width=1)
for f in folder("empty"):
    open(f, "wb").close()
for f in folder("long"):
    tone(f, rate=8000, seconds=31)
for f in folder("junk"):  # a header whose sizes lie
    open(f, "wb").write(b"RIFF\xff\xff\xff\xffWAVEfmt \xff\xff\xff\x7f" + bytes(40))
