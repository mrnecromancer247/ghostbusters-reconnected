"""Built-in PS3-style trophy sound (gbmp, achievement toast with gbmp.buttons=playstation), as a WAV
to listen to. usage: python -I tools/trophy_sound.py <out.wav> [volume]
Synthesized; pitches, order and decay were measured from a reference clip (nothing is copied):
a bell-like arpeggio C5 (with its octave and a low F4) -> C7 (with F6) 50 ms later -> G5 (with a strong
octave) 90 ms after the start, each a pair of sines 3 Hz apart (the slow beating of the reference),
decaying over ~0.7 s and damped at 0.74 s. Same numbers as SynthesizeTrophy in
work/gbmp/src/nr/toast_bitmap.cpp.
"""
import math
import struct
import sys
import wave

RATE = 44100
SECONDS = 0.76
# start s, frequency Hz, amplitude, decay s, partials (ratio, gain)
NOTES = [
    (0.000, 523.0, 0.045, 0.30, ((1.0, 1.0), (2.0, 0.55), (0.667, 0.38), (4.0, 0.22))),
    (0.000, 4186.0, 0.009, 0.03, ((1.0, 1.0),)),
    (0.050, 2093.0, 0.045, 0.16, ((1.0, 1.0), (0.667, 0.33))),
    (0.090, 785.0, 0.060, 0.28, ((1.0, 1.0), (2.0, 0.92))),
]
BEAT = 3.0  # Hz between the two sines of a partial
CUT = 0.74


def synth(volume=0.6):
    n = int(RATE * SECONDS)
    buf = [0.0] * n
    for start, freq, amp, decay, partials in NOTES:
        s0 = int(start * RATE)
        for i in range(n - s0):
            t = i / RATE
            env = min(1.0, t / 0.003) * math.exp(-t / decay)
            env *= max(0.0, min(1.0, (CUT - start - t) / 0.02))
            v = 0.0
            for r, g in partials:
                f = freq * r
                v += g * 0.5 * (math.sin(2 * math.pi * f * t) + math.sin(2 * math.pi * (f + BEAT) * t))
            buf[s0 + i] += amp * env * v
    peak = max(1e-9, max(abs(x) for x in buf))
    gain = 0.8 * max(0.0, min(1.0, volume)) / peak
    return [x * gain for x in buf]


def main():
    out = sys.argv[1]
    volume = float(sys.argv[2]) if len(sys.argv) > 2 else 0.6
    buf = synth(volume)
    with wave.open(out, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b''.join(struct.pack('<h', int(round(x * 32767))) for x in buf))


if __name__ == '__main__':
    main()
