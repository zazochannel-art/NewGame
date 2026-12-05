# Synthesises LOST ISLAND's own sound effects (no recordings, nothing borrowed) as 16-bit mono WAV files:
# engine loop, footsteps on grass / sand / wood, birds by day, crickets at night, wind, breaking wood and
# farm animal calls. Runs in Blender's bundled Python, which has numpy:
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Audio\make_sounds.py
# Output: Tools/Audio/Export/*.wav; import with Tools/Audio/import_sounds.py (-> /Game/Audio/SW_<name>).
# Loops ("_loop") are built circularly (every event wraps around the end), so they repeat without a click.
import math
import os
import wave

import numpy as np

SR = 44100
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "Export")
rng = np.random.default_rng(1729)


def t_axis(seconds):
    return np.arange(int(seconds * SR)) / SR


def shape_noise(n, gain_of_hz, circular=True):
    """White noise shaped in the frequency domain (circular, so a loop stays seamless)."""
    spec = np.fft.rfft(rng.standard_normal(n))
    freqs = np.fft.rfftfreq(n, 1.0 / SR)
    out = np.fft.irfft(spec * gain_of_hz(freqs), n)
    return out / (np.max(np.abs(out)) + 1e-9)


def band(lo, hi, soft=0.3):
    """Smooth band-pass gain curve (log-frequency edges)."""
    def gain(f):
        f = np.maximum(f, 1.0)
        rise = 1.0 / (1.0 + np.exp(-(np.log(f / lo)) / soft))
        fall = 1.0 / (1.0 + np.exp((np.log(f / hi)) / soft))
        return rise * fall
    return gain


def filt(x, gain_of_hz):
    spec = np.fft.rfft(x)
    freqs = np.fft.rfftfreq(len(x), 1.0 / SR)
    return np.fft.irfft(spec * gain_of_hz(freqs), len(x))


def env(n, attack, decay):
    t = np.arange(n) / SR
    return np.minimum(t / max(attack, 1e-4), 1.0) * np.exp(-np.maximum(t - attack, 0.0) / decay)


def add_at(buf, sig, start, circular=False):
    start = int(start)
    if circular:
        idx = (np.arange(len(sig)) + start) % len(buf)
        np.add.at(buf, idx, sig)
    else:
        end = min(len(buf), start + len(sig))
        if end > start:
            buf[start:end] += sig[:end - start]


def resonance(freq, decay, seconds, phase=0.0):
    t = t_axis(seconds)
    return np.sin(2 * math.pi * freq * t + phase) * np.exp(-t / decay)


def fm_tone(f_start, f_end, seconds, curve=1.0):
    t = t_axis(seconds)
    k = (t / seconds) ** curve
    freq = f_start + (f_end - f_start) * k
    return np.sin(2 * math.pi * np.cumsum(freq) / SR)


def save(name, x, peak=0.89):
    x = np.asarray(x, dtype=np.float64)
    x = x - np.mean(x)
    x = x / (np.max(np.abs(x)) + 1e-9) * peak
    data = (np.clip(x, -1, 1) * 32767).astype("<i2")
    path = os.path.join(OUT, name + ".wav")
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(data.tobytes())
    print("LISound %s %.2f s" % (name, len(x) / SR))


# ---------------------------------------------------------------- vehicles
def engine_loop():
    """One second of a chugging four-stroke diesel at idle (30 firings/s); the game raises the pitch with speed."""
    n = SR
    out = np.zeros(n)
    firing = 30
    for i in range(firing):
        start = i * n / firing + rng.uniform(-30, 30)
        level = 1.0 + rng.uniform(-0.18, 0.18)
        pop = env(int(0.03 * SR), 0.001, 0.007) * level
        body = resonance(95 + rng.uniform(-6, 6), 0.012, 0.03) * 0.8 + resonance(240, 0.006, 0.03) * 0.35
        hiss = rng.standard_normal(len(pop)) * 0.25
        add_at(out, (body + hiss) * pop, start, circular=True)
    t = t_axis(1.0)
    rumble = sum(np.sin(2 * math.pi * 30 * k * t + rng.uniform(0, 6.28)) / k ** 1.1 for k in range(1, 9))
    out = out + rumble * 0.25 + shape_noise(n, band(70, 500)) * 0.12
    save("engine_loop", filt(out, band(25, 1600, 0.25)), 0.8)


# ---------------------------------------------------------------- footsteps
def step_grass(seed):
    """Soft thud plus the swish and crackle of grass blades."""
    n = int(0.3 * SR)
    thud = resonance(70 + seed * 6, 0.025, 0.3) * 0.5
    swish = filt(rng.standard_normal(n), band(1200, 7000)) * env(n, 0.012, 0.06)
    crackle = np.zeros(n)
    for _ in range(18):
        add_at(crackle, rng.standard_normal(60) * env(60, 0.0005, 0.0008) * rng.uniform(0.3, 1.0), rng.uniform(0, 0.12) * SR)
    crackle = filt(crackle, band(2000, 9000))
    return thud + swish * 0.9 + crackle * 0.5


def step_sand(seed):
    """Crunch: lots of tiny grains in the first 150 ms, plus a muffled thump."""
    n = int(0.3 * SR)
    grains = np.zeros(n)
    for _ in range(220):
        at = abs(rng.normal(0.04, 0.035)) * SR
        add_at(grains, rng.standard_normal(30) * env(30, 0.0002, 0.0005) * rng.uniform(0.2, 1.0), at)
    grains = filt(grains, band(1500, 8000)) * env(n, 0.008, 0.07)
    thump = resonance(60 + seed * 5, 0.03, 0.3) * 0.45
    hush = filt(rng.standard_normal(n), band(400, 3000)) * env(n, 0.01, 0.05) * 0.3
    return grains * 1.3 + thump + hush


def step_wood(seed):
    """Heel then toe on boards: two hollow knocks."""
    n = int(0.35 * SR)
    out = np.zeros(n)
    for hit, level in ((0.0, 1.0), (0.055 + seed * 0.008, 0.55)):
        knock = (resonance(165 + seed * 9, 0.05, 0.25) * 0.8 + resonance(410 + seed * 15, 0.03, 0.25) * 0.5
                 + resonance(930, 0.012, 0.25) * 0.3)
        click = filt(rng.standard_normal(int(0.25 * SR)), band(1500, 6000)) * env(int(0.25 * SR), 0.0005, 0.004) * 0.6
        add_at(out, (knock + click) * env(int(0.25 * SR), 0.0008, 0.06) * level, hit * SR)
    return out


# ---------------------------------------------------------------- ambience
def birds_loop():
    """Twelve seconds of a few different birds: quick trills, a two-note whistle, a warble. Gaps in between."""
    seconds = 12.0
    out = np.zeros(int(seconds * SR))
    at = 0.3
    while at < seconds:
        kind = rng.integers(0, 3)
        level = rng.uniform(0.25, 1.0)
        if kind == 0:  # trill of rising chirps
            base = rng.uniform(2600, 3600)
            for i in range(rng.integers(3, 7)):
                d = rng.uniform(0.035, 0.06)
                chirp = fm_tone(base, base * 1.45, d, 0.7) * np.sin(np.linspace(0, math.pi, int(d * SR))) ** 2
                add_at(out, chirp * level, (at + i * 0.075) * SR, circular=True)
        elif kind == 1:  # two-note whistle
            hi = rng.uniform(2200, 2800)
            for i, (f, d) in enumerate(((hi, 0.18), (hi * 0.8, 0.26))):
                tone = fm_tone(f, f * 0.98, d) * np.sin(np.linspace(0, math.pi, int(d * SR))) ** 1.5
                add_at(out, tone * level * 0.8, (at + i * 0.22) * SR, circular=True)
        else:  # warble
            d = rng.uniform(0.4, 0.7)
            t = t_axis(d)
            freq = rng.uniform(3000, 4200) + 600 * np.sin(2 * math.pi * rng.uniform(18, 28) * t)
            tone = np.sin(2 * math.pi * np.cumsum(freq) / SR) * np.sin(np.linspace(0, math.pi, len(t)))
            add_at(out, tone * level * 0.6, at * SR, circular=True)
        at += rng.uniform(0.5, 1.6)
    leaves = shape_noise(len(out), band(800, 6000)) * 0.025
    save("birds_loop", filt(out, band(1500, 9000)) + leaves, 0.6)


def crickets_loop():
    """Six seconds of two crickets chirping at different pitches and rates."""
    seconds = 6.0
    out = np.zeros(int(seconds * SR))
    for carrier, period, pulses, level in ((4700, 0.5, 3, 1.0), (4200, 0.375, 4, 0.6)):  # periods divide 6 s exactly
        pulse = np.sin(2 * math.pi * carrier * t_axis(0.016)) * np.sin(np.linspace(0, math.pi, int(0.016 * SR)))
        at = rng.uniform(0, period)
        while at < seconds + period:
            for p in range(pulses):
                add_at(out, pulse * level, (at + p * 0.028) * SR, circular=True)
            at += period
    night = shape_noise(len(out), band(200, 2000)) * 0.03
    save("crickets_loop", out + night, 0.5)


def wind_loop():
    """Eight seconds of soft wind with slow gusts (gust rates divide the loop length, so it loops cleanly)."""
    seconds = 8.0
    n = int(seconds * SR)
    t = t_axis(seconds)
    gust = 0.55 + 0.3 * np.sin(2 * math.pi * 0.25 * t) + 0.15 * np.sin(2 * math.pi * 0.625 * t + 1.3)
    low = shape_noise(n, band(60, 450, 0.4))
    whistle = shape_noise(n, band(500, 1100, 0.15)) * 0.25
    save("wind_loop", (low + whistle * gust) * gust, 0.6)


# ---------------------------------------------------------------- physics and animals
def wood_smash():
    """A crate or fence giving way: sharp cracks, then planks clattering down."""
    n = int(0.9 * SR)
    out = np.zeros(n)
    for _ in range(9):  # splintering
        d = int(0.12 * SR)
        crack = filt(rng.standard_normal(d), band(800, 7000)) * env(d, 0.0005, 0.02)
        add_at(out, crack * rng.uniform(0.5, 1.0), rng.uniform(0, 0.08) * SR)
    add_at(out, resonance(120, 0.06, 0.3) * 0.9, 0)  # the big crunch
    for _ in range(7):  # planks landing
        knock = resonance(rng.uniform(220, 520), 0.03, 0.15) * env(int(0.15 * SR), 0.0005, 0.04)
        add_at(out, knock * rng.uniform(0.25, 0.6), rng.uniform(0.18, 0.7) * SR)
    save("wood_smash", out)


def _hit_click(n, lo, hi, decay):
    return filt(rng.standard_normal(n), band(lo, hi)) * env(n, 0.0003, decay)


def impact_metal():
    """A steel drum knocked or dropped: a dull bong with inharmonic ringing partials and a short rattle."""
    seconds = 1.1
    n = int(seconds * SR)
    out = np.zeros(n)
    for freq, decay, level in ((142, 0.45, 1.0), (331, 0.3, 0.6), (587, 0.22, 0.45), (911, 0.14, 0.3), (1460, 0.08, 0.2)):
        out += resonance(freq * rng.uniform(0.98, 1.02), decay, seconds, rng.uniform(0, 6.28)) * level
    out *= env(n, 0.0008, 0.35)
    out += _hit_click(n, 900, 6000, 0.006) * 0.7
    for _ in range(4):  # the lid and bung rattling
        add_at(out, resonance(rng.uniform(1800, 2600), 0.01, 0.05) * 0.15, rng.uniform(0.03, 0.15) * SR)
    save("impact_metal", out, 0.8)


def impact_plastic():
    """A hollow plastic traffic cone hitting the ground: a short, light, rubbery tok."""
    n = int(0.3 * SR)
    out = (resonance(380, 0.035, 0.3) + resonance(920, 0.015, 0.3) * 0.5) * env(n, 0.0005, 0.05)
    out += _hit_click(n, 1500, 7000, 0.003) * 0.5
    save("impact_plastic", out, 0.7)


def impact_hay():
    """A heavy hay bale landing: a deep soft thump and a rustle of straw."""
    n = int(0.6 * SR)
    thump = resonance(55, 0.07, 0.6) * env(n, 0.003, 0.09)
    rustle = filt(rng.standard_normal(n), band(1500, 8000)) * env(n, 0.01, 0.12) * 0.35
    save("impact_hay", thump + rustle, 0.8)


def impact_wood():
    """A crate or pallet knocking the ground: a hollow box knock."""
    n = int(0.4 * SR)
    knock = (resonance(118, 0.06, 0.4) * 0.9 + resonance(290, 0.04, 0.4) * 0.6 + resonance(640, 0.02, 0.4) * 0.3)
    out = knock * env(n, 0.0006, 0.08) + _hit_click(n, 1200, 6000, 0.004) * 0.5
    save("impact_wood", out, 0.8)


def crash_metal():
    """A vehicle slamming into something: a heavy bang, crumpling sheet metal and bits clattering down."""
    seconds = 1.4
    n = int(seconds * SR)
    out = resonance(48, 0.12, seconds) * env(n, 0.002, 0.15) * 1.2  # the body thump
    out += filt(rng.standard_normal(n), band(200, 5000)) * env(n, 0.001, 0.09) * 0.9  # the bang
    crumple = np.zeros(n)
    for _ in range(40):  # sheet metal buckling: a burst of short metallic crackles
        d = int(0.04 * SR)
        add_at(crumple, resonance(rng.uniform(700, 2400), 0.008, 0.04) * env(d, 0.0003, 0.01) * rng.uniform(0.3, 1.0),
               abs(rng.normal(0.05, 0.05)) * SR)
    out += crumple * 0.6
    for freq, decay in ((210, 0.35), (523, 0.2), (1210, 0.12)):  # panels ringing
        out += resonance(freq, decay, seconds) * env(n, 0.002, 0.4) * 0.25
    for _ in range(6):  # pieces landing
        add_at(out, resonance(rng.uniform(900, 2200), 0.02, 0.1) * 0.2, rng.uniform(0.25, 1.0) * SR)
    save("crash_metal", filt(out, band(30, 9000, 0.3)), 0.85)


def voice(f0_curve, seconds, formants, vibrato=(5.0, 0.01), tremolo=None, breath=0.05, saw_harmonics=30):
    """A cartoon animal call: a buzzy source at a gliding pitch through vowel-like resonances."""
    t = t_axis(seconds)
    f0 = f0_curve(t / seconds) * (1 + vibrato[1] * np.sin(2 * math.pi * vibrato[0] * t))
    phase = 2 * math.pi * np.cumsum(f0) / SR
    src = sum(np.sin(k * phase) / k for k in range(1, saw_harmonics))
    src = src + rng.standard_normal(len(t)) * breath
    shaped = np.zeros(len(t))
    for centre, width, gain in formants:
        shaped += filt(src, band(centre / width, centre * width, 0.12)) * gain
    if tremolo:
        shaped *= 1 - tremolo[1] + tremolo[1] * (0.5 + 0.5 * np.sin(2 * math.pi * tremolo[0] * t))
    edge = np.minimum(np.minimum(t / 0.08, 1.0), np.minimum((seconds - t) / 0.18, 1.0))
    return shaped * edge


def moo():
    # "mm" closed low formant opening into a long "ooo", pitch sliding down
    x = voice(lambda k: 125 - 30 * k, 1.4, ((280, 1.35, 1.0), (750, 1.25, 0.5), (2400, 1.2, 0.06)), (4.5, 0.015), breath=0.03)
    save("moo", x, 0.85)


def baa(seed):
    f = 360 + seed * 30
    x = voice(lambda k: f * (1.05 - 0.15 * k), 0.75, ((800, 1.3, 1.0), (1250, 1.2, 0.7), (2600, 1.2, 0.2)),
              (7.0, 0.02), tremolo=(24.0, 0.75), breath=0.08)
    save("baa%d" % seed, x, 0.8)


def cluck(seed):
    n = int(0.5 * SR)
    out = np.zeros(n)
    for i in range(2 + seed):  # "buk-buk"
        f = 520 + rng.uniform(-40, 60) - i * 25
        c = voice(lambda k: f * (1.0 - 0.35 * k), 0.09, ((1100, 1.4, 1.0), (2300, 1.3, 0.5)), (0, 0), breath=0.2)
        add_at(out, c * (1.0 if i == 0 else 0.8), (i * 0.13) * SR)
    save("cluck%d" % seed, out, 0.8)


def main():
    os.makedirs(OUT, exist_ok=True)
    engine_loop()
    for seed in range(3):
        save("step_grass%d" % seed, step_grass(seed), 0.7)
        save("step_sand%d" % seed, step_sand(seed), 0.7)
        save("step_wood%d" % seed, step_wood(seed), 0.75)
    birds_loop()
    crickets_loop()
    wind_loop()
    wood_smash()
    moo()
    for seed in range(2):
        baa(seed)
    for seed in range(3):
        cluck(seed)
    # added later: built last, so the sounds above keep their exact random draws
    impact_metal()
    impact_plastic()
    impact_hay()
    impact_wood()
    crash_metal()
    print("LISound DONE %s" % OUT)


main()
