"""Candidate achievement sounds as WAV files, to pick the built-in one (SDK patch 0009).
usage: python -I tools/achievement_sounds.py <out_dir>
Every sound is synthesized (sines with envelopes); nothing is copied from a console.
"""
import math
import os
import struct
import sys
import wave

RATE = 44100


def tone(buf, start, freq, amp, decay, length, partials=((1.0, 1.0),), glide=0.0, attack=0.004,
         cut=None):
    """Adds a decaying tone. partials: (ratio, gain); glide: relative pitch drop at the start;
    cut: seconds after which the tone is damped to silence over 30 ms (no overlap with the next)."""
    s0 = int(start * RATE)
    for i in range(int(length * RATE)):
        t = i / RATE
        env = min(1.0, t / attack) * math.exp(-t / decay)
        if cut is not None:
            env *= max(0.0, min(1.0, (cut - t) / 0.03))
        f = freq * (1.0 + glide * math.exp(-t / 0.03))
        v = sum(g * math.sin(2 * math.pi * f * r * t) for r, g in partials)
        k = s0 + i
        if k < len(buf):
            buf[k] += amp * env * v


def save(path, buf, peak=0.8):
    m = max(1e-9, max(abs(x) for x in buf))
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b''.join(struct.pack('<h', int(x / m * peak * 32767)) for x in buf))


def make(seconds):
    return [0.0] * int(seconds * RATE)


GLASS = ((1.0, 1.0), (3.0, 0.12))
BELL = ((1.0, 1.0), (2.0, 0.4), (2.76, 0.45), (5.4, 0.12))

SOUNDS = {}

# 1. Soft two-note glass chime, rising a fifth.
b = make(1.0)
tone(b, 0.00, 1046.5, 0.8, 0.30, 0.9, GLASS)
tone(b, 0.11, 1568.0, 1.0, 0.45, 0.9, GLASS)
SOUNDS['1_soft_chime'] = b

# 2. Short trophy-like "ding": bright, short ring.
b = make(0.8)
tone(b, 0.00, 1760.0, 1.0, 0.28, 0.8, ((1.0, 1.0), (2.0, 0.35), (3.0, 0.1)))
SOUNDS['2_short_ding'] = b

# 3. Quick ascending three-note sparkle.
b = make(1.1)
for k, f in enumerate((1318.5, 1661.2, 1975.5)):
    tone(b, 0.07 * k, f, 0.7 + 0.15 * k, 0.35, 1.0, GLASS)
SOUNDS['3_sparkle'] = b

# 4. Warm low "pop" with a soft tail.
b = make(0.9)
tone(b, 0.00, 523.3, 1.0, 0.22, 0.9, ((1.0, 1.0), (2.0, 0.3)), glide=0.35)
tone(b, 0.06, 1046.5, 0.35, 0.30, 0.8, GLASS)
SOUNDS['4_warm_pop'] = b

# 5. Two quick dings an octave apart (bright, lively).
b = make(1.0)
tone(b, 0.00, 1174.7, 0.9, 0.25, 0.9, BELL)
tone(b, 0.09, 2349.3, 0.6, 0.35, 0.9, BELL)
SOUNDS['5_double_ding'] = b

# 6. Mellow marimba-like pair (lower, rounded).
b = make(1.0)
tone(b, 0.00, 659.3, 1.0, 0.18, 0.9, ((1.0, 1.0), (4.0, 0.25)))
tone(b, 0.10, 987.8, 1.0, 0.25, 0.9, ((1.0, 1.0), (4.0, 0.25)))
SOUNDS['6_marimba'] = b

# 7-10. The owner's two-note motif (MIDI: B5 then C6, 0.29 s apart, General MIDI Music Box),
# rendered as a synthesized music box tine, at its own pitch and lower.
MUSIC_BOX = ((1.0, 1.0), (2.0, 0.22), (3.0, 0.10), (5.93, 0.12))


def midi_hz(note):
    return 440.0 * 2 ** ((note - 69) / 12)


for name, shift in (('7_musicbox_B5_C6', 0), ('8_musicbox_G5_Gs5', -4), ('9_musicbox_E5_F5', -7),
                    ('10_musicbox_B4_C5', -12)):
    b = make(1.9)
    # First note damped before the second starts (0.29 s); the second one rings out.
    tone(b, 0.00, midi_hz(83 + shift), 1.0, 0.30, 0.29, MUSIC_BOX, attack=0.0015, cut=0.27)
    tone(b, 0.29, midi_hz(84 + shift), 1.0, 0.90, 1.6, MUSIC_BOX, attack=0.0015)
    SOUNDS[name] = b

# 11-14. Approximations of the Xbox 360 achievement "bloop" made by description (a short, soft,
# rounded pop that sweeps upward), not from the original audio.


def sweep(buf, start, f0, f1, sweep_time, amp, decay, length, partials=((1.0, 1.0), (2.0, 0.15)),
          attack=0.003):
    """A tone whose pitch glides exponentially from f0 to f1 within sweep_time."""
    s0 = int(start * RATE)
    phase = 0.0
    for i in range(int(length * RATE)):
        t = i / RATE
        k = min(1.0, t / sweep_time)
        f = f0 * (f1 / f0) ** (1 - (1 - k) ** 2)
        phase += 2 * math.pi * f / RATE
        env = min(1.0, t / attack) * math.exp(-t / decay)
        v = sum(g * math.sin(r * phase) for r, g in partials)
        j = s0 + i
        if j < len(buf):
            buf[j] += amp * env * v


b = make(0.7)
sweep(b, 0.00, 330, 700, 0.07, 1.0, 0.16, 0.7)
SOUNDS['11_bloop_single'] = b

b = make(0.8)
sweep(b, 0.00, 300, 520, 0.05, 0.9, 0.10, 0.4)
sweep(b, 0.10, 450, 780, 0.05, 1.0, 0.20, 0.7)
SOUNDS['12_bloop_double'] = b

b = make(0.8)
sweep(b, 0.00, 220, 520, 0.08, 1.0, 0.18, 0.8, partials=((1.0, 1.0), (2.0, 0.25), (3.0, 0.08)))
sweep(b, 0.03, 880, 1040, 0.06, 0.18, 0.25, 0.7, partials=((1.0, 1.0),))
SOUNDS['13_bloop_deep'] = b

b = make(0.9)
sweep(b, 0.00, 260, 620, 0.06, 1.0, 0.14, 0.6)
sweep(b, 0.12, 520, 930, 0.05, 0.8, 0.30, 0.8, partials=((1.0, 1.0), (2.0, 0.1)))
SOUNDS['14_bloop_bright'] = b

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
for name, buf in SOUNDS.items():
    save(os.path.join(out, name + '.wav'), buf)
    print(os.path.join(out, name + '.wav'))
