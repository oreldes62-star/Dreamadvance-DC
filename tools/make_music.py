#!/usr/bin/env python3
"""Generate the menu music loops of the DreamAdvance themes (original, synthesized).

    python3 tools/make_music.py cd/themes

Each theme gets a seamless chiptune loop as music.ogg (needs ffmpeg with
libvorbis). The music is made from scratch here: square / triangle / noise
voices playing a chord progression, a bass line, arpeggios and a melody
built from the chord tones with a fixed random seed.
"""
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

SR = 44100
NOTE = {n: i for i, n in enumerate(["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"])}


def midi(name, octave):
    return 12 * (octave + 1) + NOTE[name]


def freq(m):
    return 440.0 * 2 ** ((m - 69) / 12.0)


def chord(root, minor, octave=3):
    r = midi(root, octave)
    return [r, r + (3 if minor else 4), r + 7]


def osc(kind, f, n, duty=0.5):
    t = np.arange(n) / SR
    ph = (t * f) % 1.0
    if kind == "square":
        # band-limited pulse: a few harmonics, warm rather than harsh
        out = np.zeros(n)
        for k in range(1, 8):
            out += np.sin(np.pi * k * duty) / k * np.cos(2 * np.pi * k * ph - np.pi * k * duty)
        return out * 1.2
    if kind == "tri":
        return 4 * np.abs(ph - 0.5) - 1
    if kind == "saw":
        return sum(np.sin(2 * np.pi * k * f * t) / k for k in range(1, 6)) * 0.6
    if kind == "sine":
        return np.sin(2 * np.pi * ph)
    raise ValueError(kind)


def env(n, a=0.005, d=0.08, s=0.6, r=0.05):
    e = np.full(n, s)
    na, nd, nr = int(a * SR), int(d * SR), int(r * SR)
    na = min(na, n)
    e[:na] = np.linspace(0, 1, na, endpoint=False)
    nd = min(nd, n - na)
    e[na:na + nd] = np.linspace(1, s, nd, endpoint=False)
    nr = min(nr, n)
    e[n - nr:] *= np.linspace(1, 0, nr)
    return e


class Song:
    def __init__(self, bpm, bars, seed):
        self.beat = 60.0 / bpm
        self.n = int(round(bars * 4 * self.beat * SR))
        self.L = np.zeros(self.n)
        self.R = np.zeros(self.n)
        self.rng = np.random.default_rng(seed)

    def add(self, sig, start_beats, pan=0.0, vol=1.0):
        i = int(round(start_beats * self.beat * SR)) % self.n
        n = len(sig)
        idx = (np.arange(n) + i) % self.n          # wrap: seamless loop
        np.add.at(self.L, idx, sig * vol * (1 - max(pan, 0)))
        np.add.at(self.R, idx, sig * vol * (1 + min(pan, 0)))

    def note(self, m, start, beats, kind="square", vol=0.2, pan=0.0, duty=0.5, **e):
        n = int(beats * self.beat * SR)
        if n <= 0:
            return
        self.add(osc(kind, freq(m), n, duty) * env(n, **e), start, pan, vol)

    def kick(self, start, vol=0.6):
        n = int(0.18 * SR)
        t = np.arange(n) / SR
        f = 120 * np.exp(-t * 25) + 45
        self.add(np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t * 18), start, 0, vol)

    def snare(self, start, vol=0.25):
        n = int(0.15 * SR)
        t = np.arange(n) / SR
        self.add(self.rng.uniform(-1, 1, n) * np.exp(-t * 28), start, 0.1, vol)

    def hat(self, start, vol=0.035):
        n = int(0.04 * SR)
        noise = self.rng.uniform(-1, 1, n)
        noise = np.diff(noise, prepend=0)       # brighter
        self.add(noise * np.exp(-np.arange(n) / SR * 90), start, -0.2, vol)

    def save(self, path):
        st = np.stack([self.L, self.R], axis=1)
        # gentle echo for space (wraps around: still seamless)
        d = int(self.beat * 0.75 * SR)
        st = st + 0.25 * np.roll(st[:, ::-1], d, axis=0)
        # soften the top end (one-pole low-pass at ~6 kHz), applied twice
        # around the loop so the filter state is continuous at the seam
        from scipy.signal import lfilter
        a = np.exp(-2 * np.pi * 6000 / SR)
        twice = np.concatenate([st, st])
        twice = lfilter([1 - a], [1, -a], twice, axis=0)
        st = twice[len(st):]
        st /= max(1e-9, np.abs(st).max()) / 0.85
        pcm = (st * 32767).astype(np.int16)
        with wave.open(path, "wb") as w:
            w.setnchannels(2)
            w.setsampwidth(2)
            w.setframerate(SR)
            w.writeframes(pcm.tobytes())


def build(bpm, prog, seed, style):
    """prog: list of (root, minor) chords, one per bar. 2 passes, 2nd with melody."""
    bars = len(prog) * 2
    s = Song(bpm, bars, seed)
    melody_scale = []
    for bar in range(bars):
        root, minor = prog[bar % len(prog)]
        c = chord(root, minor, 3)
        b0 = bar * 4
        second = bar >= len(prog)
        # pad / chord
        if style["pad"]:
            for k, m in enumerate(c):
                s.note(m + 12, b0, 4, style["pad"], vol=0.06, pan=(k - 1) * 0.5, a=0.3, d=0.5, s=0.7, r=0.5)
        # bass
        for q in range(style["bass_hits"]):
            step = 4 / style["bass_hits"]
            m = c[0] - 12 + (7 if (q % 4 == 2 and style["bass_fifth"]) else 0)
            s.note(m, b0 + q * step, step * 0.9, "tri", vol=0.32, d=0.05, s=0.8)
        # arpeggio
        if style["arp"]:
            pat = [0, 1, 2, 1] if style["arp"] == "updown" else [0, 1, 2, 3]
            tones = c + [c[0] + 12]
            for q in range(16):
                m = tones[pat[q % 4]] + 12
                s.note(m, b0 + q * 0.25, 0.22, "square", vol=0.07, pan=0.4 if q % 2 else -0.4,
                       duty=0.25, d=0.06, s=0.3, r=0.03)
        # drums
        for q in range(4):
            if style["kick"] and (q % 2 == 0 or style["kick"] == "four"):
                s.kick(b0 + q)
            if style["snare"] and q % 2 == 1:
                s.snare(b0 + q)
            if style["hat"]:
                for h in range(style["hat"]):
                    s.hat(b0 + q + h / style["hat"])
        # melody on the second pass
        if second and style["lead"]:
            tones = [m + 24 for m in c] + [c[0] + 36]
            q = 0.0
            while q < 4:
                dur = s.rng.choice(style["rhythm"])
                if q + dur > 4:
                    dur = 4 - q
                if s.rng.random() > style["rest"]:
                    m = int(s.rng.choice(tones))
                    s.note(m, b0 + q, dur * 0.92, style["lead"], vol=0.14, duty=0.5,
                           a=0.01, d=0.1, s=0.6, r=0.06)
                q += dur
    return s


SONGS = {
    "Midnight": dict(bpm=84, seed=7, prog=[("A", 1), ("F", 0), ("C", 0), ("G", 0)] * 2,
                     style=dict(pad="sine", bass_hits=2, bass_fifth=False, arp="updown",
                                kick="half", snare=False, hat=2, lead="sine",
                                rhythm=[1.0, 0.5, 1.5, 2.0], rest=0.35)),
    "Sunset": dict(bpm=108, seed=21, prog=[("D", 1), ("A#", 0), ("F", 0), ("C", 0)] * 2,
                   style=dict(pad="saw", bass_hits=8, bass_fifth=False, arp="up",
                              kick="four", snare=True, hat=2, lead="square",
                              rhythm=[0.5, 0.5, 1.0, 1.5], rest=0.2)),
    "RetroGris": dict(bpm=128, seed=3, prog=[("C", 0), ("A", 1), ("F", 0), ("G", 0)] * 2,
                      style=dict(pad=None, bass_hits=4, bass_fifth=True, arp="updown",
                                 kick="half", snare=True, hat=2, lead="square",
                                 rhythm=[0.5, 0.5, 1.0, 0.25], rest=0.15)),
    "default": dict(bpm=120, seed=88, prog=[("G", 0), ("E", 1), ("C", 0), ("D", 0)] * 2,
                    style=dict(pad="sine", bass_hits=4, bass_fifth=True, arp="updown",
                               kick="half", snare=True, hat=2, lead="square",
                               rhythm=[0.5, 0.5, 1.0, 1.0], rest=0.15)),
    "Plaines16": dict(bpm=140, seed=31, prog=[("F", 0), ("D", 1), ("A#", 0), ("C", 0)] * 2,
                      style=dict(pad=None, bass_hits=4, bass_fifth=True, arp="updown",
                                 kick="half", snare=True, hat=2, lead="square",
                                 rhythm=[0.5, 0.5, 0.25, 1.0], rest=0.1)),
    "Donjon": dict(bpm=76, seed=41, prog=[("D", 1), ("A#", 0), ("G", 1), ("A", 0)] * 2,
                   style=dict(pad="sine", bass_hits=2, bass_fifth=False, arp="up",
                              kick=False, snare=False, hat=0, lead="tri",
                              rhythm=[1.0, 1.0, 2.0, 0.5], rest=0.3)),
    "Circuit7": dict(bpm=150, seed=51, prog=[("E", 1), ("C", 0), ("D", 0), ("B", 0)] * 2,
                     style=dict(pad=None, bass_hits=8, bass_fifth=True, arp="up",
                                kick="four", snare=True, hat=2, lead="square",
                                rhythm=[0.5, 0.25, 0.25, 1.0], rest=0.1)),
    "Galaxie": dict(bpm=118, seed=61, prog=[("A", 1), ("F", 0), ("G", 0), ("E", 1)] * 2,
                    style=dict(pad="saw", bass_hits=8, bass_fifth=False, arp="updown",
                               kick="four", snare=True, hat=4, lead="saw",
                               rhythm=[0.5, 1.0, 0.5, 2.0], rest=0.2)),
}


if __name__ == "__main__":
    root = sys.argv[1] if len(sys.argv) > 1 else "cd/themes"
    for name, spec in SONGS.items():
        folder = os.path.join(root, name)
        if not os.path.isdir(folder):
            continue
        song = build(spec["bpm"], spec["prog"], spec["seed"], spec["style"])
        with tempfile.TemporaryDirectory() as tmp:
            wav = os.path.join(tmp, "m.wav")
            song.save(wav)
            subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", wav, "-c:a", "libvorbis",
                            "-q:a", "3", os.path.join(folder, "music.ogg")], check=True)
        print("music", name, "%.1f s" % (song.n / SR))
