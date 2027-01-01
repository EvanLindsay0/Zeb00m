"""Makes the two short test songs. They are synthesised, so nobody's music is in this repository.
Needs numpy, and ffmpeg for the MP3. The results are committed: run this only to change them."""
import subprocess, sys, wave
from pathlib import Path
import numpy as np

RATE = 44100
rng = np.random.default_rng(1)

def song(bpm, notes, seconds=36):
    t = np.arange(int(RATE * seconds)) / RATE
    beat = 60 / bpm
    phase = t % beat
    kick = np.sin(2 * np.pi * (50 * phase + 8 * (1 - np.exp(-phase * 30)))) * np.exp(-phase * 9)
    hat_phase = (t + beat / 2) % beat
    hat = rng.normal(size=len(t)) * np.exp(-hat_phase * 60) * 0.25
    freq = np.array(notes)[(t / (beat * 2)).astype(int) % len(notes)]
    bass = np.tanh(3 * np.sin(2 * np.pi * np.cumsum(freq / 4) / RATE)) * 0.35
    chord = sum(np.sin(2 * np.pi * np.cumsum(freq * r) / RATE) for r in (1, 1.26, 1.5)) * 0.12
    left = 0.5 * kick + hat + bass + chord
    right = 0.5 * kick + hat * 0.7 + bass + chord * 0.8
    out = np.stack([left, right], 1)
    return (out / abs(out).max() * 0.8 * 32767).astype("<i2")

def save(path, data):
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(RATE); w.writeframes(data.tobytes())

folder = Path(sys.argv[1])
for name, ext, data in (("First song", "mp3", song(120, [220, 196, 262, 247])), ("Sécond söng", "flac", song(100, [294, 330, 247, 220]))):
    temp = folder / "temp.wav"
    save(temp, data)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", temp, *(["-b:a", "128k"] if ext == "mp3" else []), folder / f"{name}.{ext}"], check=True)
    temp.unlink()
