"""Shared audio synthesis, TTS, mixing, and mastering utilities for Wand Studio spell sounds.

Audio standard:
- Output location: web/static/audio/<slug>.mp3
- Format: MP3, 44.1 kHz, stereo, 128 kbps (encoded via bundled imageio-ffmpeg)
- Internal DSP: 44100 Hz float32 stereo, shape (N, 2)
- Mastering: gentle soft-clip safety limiter + peak normalization to -1.0 dBFS (~0.891)
"""

from __future__ import annotations

import asyncio
import json
from pathlib import Path
import re
import subprocess
import tempfile

import edge_tts
import imageio_ffmpeg
import numpy as np
from scipy import signal

ROOT = Path(__file__).resolve().parents[1]
AUDIO_DIR = ROOT / "web/static/audio"
SAMPLE_RATE = 44100
TARGET_PEAK = 10 ** (-1.0 / 20.0)  # -1.0 dBFS (~0.891)


def slugify(name: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")


def ffmpeg_exe() -> str:
    return imageio_ffmpeg.get_ffmpeg_exe()


def _decode_mp3_to_mono(mp3_path: Path, sample_rate: int = SAMPLE_RATE) -> np.ndarray:
    cmd = [
        ffmpeg_exe(),
        "-hide_banner",
        "-loglevel",
        "error",
        "-i",
        str(mp3_path),
        "-ac",
        "1",
        "-ar",
        str(sample_rate),
        "-f",
        "f32le",
        "pipe:1",
    ]
    proc = subprocess.run(cmd, check=True, capture_output=True)
    return np.frombuffer(proc.stdout, dtype=np.float32).copy()


def synthesize_tts(
    text: str,
    *,
    voice: str = "en-GB-OliverNeural",
    rate: str = "+0%",
    pitch: str = "+0Hz",
    volume: str = "+0%",
    trim_db: float = -42.0,
) -> np.ndarray:
    """Synthesize speech with edge-tts and return trimmed mono float32 audio at 44.1 kHz."""
    with tempfile.TemporaryDirectory() as tmp:
        mp3_path = Path(tmp) / "voice.mp3"

        async def _run() -> None:
            communicate = edge_tts.Communicate(
                text=text,
                voice=voice,
                rate=rate,
                pitch=pitch,
                volume=volume,
            )
            await communicate.save(str(mp3_path))

        asyncio.run(_run())
        audio = _decode_mp3_to_mono(mp3_path, SAMPLE_RATE)

    return trim_silence(audio, threshold_db=trim_db)


def trim_silence(audio: np.ndarray, threshold_db: float = -42.0, pad_ms: float = 15.0) -> np.ndarray:
    """Trim leading and trailing silence below threshold_db."""
    if audio.size == 0:
        return audio
    peak = float(np.max(np.abs(audio)))
    if peak < 1e-6:
        return audio
    thresh = peak * (10 ** (threshold_db / 20.0))
    indices = np.flatnonzero(np.abs(audio) >= thresh)
    if indices.size == 0:
        return audio
    pad = int(SAMPLE_RATE * pad_ms / 1000.0)
    start = max(0, int(indices[0]) - pad)
    end = min(audio.size, int(indices[-1]) + pad + 1)
    return audio[start:end].astype(np.float32, copy=False)


def ensure_stereo(audio: np.ndarray, pan: float = 0.0) -> np.ndarray:
    """Convert mono (N,) to stereo (N, 2) with equal-power pan in [-1, 1], or pass stereo through."""
    if audio.ndim == 2 and audio.shape[1] == 2:
        return audio.astype(np.float32, copy=False)
    mono = audio.reshape(-1).astype(np.float32, copy=False)
    angle = (np.clip(pan, -1.0, 1.0) + 1.0) * (np.pi / 4.0)
    left = mono * np.cos(angle)
    right = mono * np.sin(angle)
    return np.stack([left, right], axis=1).astype(np.float32)


def place(canvas: np.ndarray, clip: np.ndarray, start_s: float, gain: float = 1.0) -> None:
    """Mix stereo or mono clip into stereo canvas in-place at start_s seconds."""
    stereo = ensure_stereo(clip)
    start = int(round(start_s * SAMPLE_RATE))
    if start >= canvas.shape[0]:
        return
    src_start = max(0, -start)
    dst_start = max(0, start)
    length = min(stereo.shape[0] - src_start, canvas.shape[0] - dst_start)
    if length <= 0:
        return
    canvas[dst_start : dst_start + length] += stereo[src_start : src_start + length] * gain


def normalize_rms(audio: np.ndarray, target_dbfs: float = -16.0, max_peak: float = 0.92) -> np.ndarray:
    """Normalize audio to a target RMS level with a peak ceiling."""
    rms = float(np.sqrt(np.mean(audio.astype(np.float64) ** 2)) + 1e-12)
    target = 10 ** (target_dbfs / 20.0)
    scaled = audio * (target / rms)
    peak = float(np.max(np.abs(scaled)) + 1e-12)
    if peak > max_peak:
        scaled = scaled * (max_peak / peak)
    return scaled.astype(np.float32)


def fade(audio: np.ndarray, fade_in_s: float = 0.008, fade_out_s: float = 0.04) -> np.ndarray:
    """Apply smooth cosine fade-in and fade-out."""
    out = audio.copy()
    n = out.shape[0]
    fi = min(n, int(round(fade_in_s * SAMPLE_RATE)))
    fo = min(n, int(round(fade_out_s * SAMPLE_RATE)))
    if fi > 1:
        env = 0.5 * (1.0 - np.cos(np.linspace(0.0, np.pi, fi, dtype=np.float32)))
        out[:fi] *= env[:, None] if out.ndim == 2 else env
    if fo > 1:
        env = 0.5 * (1.0 + np.cos(np.linspace(0.0, np.pi, fo, dtype=np.float32)))
        out[-fo:] *= env[:, None] if out.ndim == 2 else env
    return out


def butter_filter(
    audio: np.ndarray,
    cutoff: float | tuple[float, float],
    btype: str = "lowpass",
    order: int = 4,
) -> np.ndarray:
    """Zero-phase-free causal Butterworth filter along axis 0."""
    nyq = SAMPLE_RATE * 0.5
    if isinstance(cutoff, tuple):
        wn = [max(1e-4, min(0.999, c / nyq)) for c in cutoff]
    else:
        wn = max(1e-4, min(0.999, cutoff / nyq))
    sos = signal.butter(order, wn, btype=btype, output="sos")
    return signal.sosfilt(sos, audio, axis=0).astype(np.float32)


def simple_reverb(
    audio: np.ndarray,
    *,
    decay_s: float = 0.8,
    wet: float = 0.25,
    damping_hz: float = 4500.0,
    seed: int = 7,
) -> np.ndarray:
    """Lush stereo convolution reverb using a damped exponential noise impulse response."""
    stereo = ensure_stereo(audio)
    ir_len = max(1, int(round(decay_s * SAMPLE_RATE)))
    rng = np.random.default_rng(seed)
    t = np.linspace(0.0, decay_s, ir_len, dtype=np.float32)
    env = np.exp(-t * (6.0 / max(decay_s, 0.05)))
    # Early reflections + diffuse tail
    ir_l = rng.standard_normal(ir_len).astype(np.float32) * env
    ir_r = rng.standard_normal(ir_len).astype(np.float32) * env
    ir_l = butter_filter(ir_l, damping_hz, "lowpass", order=2)
    ir_r = butter_filter(ir_r, damping_hz, "lowpass", order=2)
    ir_l /= np.sqrt(np.sum(ir_l**2) + 1e-12)
    ir_r /= np.sqrt(np.sum(ir_r**2) + 1e-12)

    wet_l = signal.fftconvolve(stereo[:, 0], ir_l, mode="full")
    wet_r = signal.fftconvolve(stereo[:, 1], ir_r, mode="full")
    out_len = max(stereo.shape[0], wet_l.shape[0])
    out = np.zeros((out_len, 2), dtype=np.float32)
    out[: stereo.shape[0]] += stereo * (1.0 - wet)
    out[: wet_l.shape[0], 0] += wet_l * wet
    out[: wet_r.shape[0], 1] += wet_r * wet
    return out


def envelope_duck(sfx: np.ndarray, voice_track: np.ndarray, amount: float = 0.35) -> np.ndarray:
    """Gently duck SFX when the voice is speaking so spell pronunciation stays crystal clear."""
    n = min(sfx.shape[0], voice_track.shape[0])
    mono_v = np.mean(np.abs(ensure_stereo(voice_track[:n])), axis=1)
    win = int(SAMPLE_RATE * 0.06)
    kernel = np.ones(max(1, win), dtype=np.float32) / max(1, win)
    env = np.convolve(mono_v, kernel, mode="same")
    peak = float(np.max(env) + 1e-6)
    duck = 1.0 - amount * np.clip(env / (peak * 0.65), 0.0, 1.0)
    out = sfx.copy()
    out[:n] *= duck[:, None]
    return out


def master_and_export(stereo: np.ndarray, spell_name: str, *, tail_trim_db: float = -50.0) -> Path:
    """Soft-limit, peak-normalize to -1.0 dBFS, and write web/static/audio/<slug>.mp3."""
    AUDIO_DIR.mkdir(parents=True, exist_ok=True)
    audio = ensure_stereo(stereo).astype(np.float32, copy=True)

    # Remove DC offset
    audio -= np.mean(audio, axis=0, keepdims=True)

    # Trim dead trailing silence while keeping natural decay
    mag = np.max(np.abs(audio), axis=1)
    peak = float(np.max(mag) + 1e-12)
    thresh = peak * (10 ** (tail_trim_db / 20.0))
    active = np.flatnonzero(mag >= thresh)
    if active.size:
        end = min(audio.shape[0], int(active[-1]) + int(0.08 * SAMPLE_RATE))
        audio = audio[:end]

    audio = fade(audio, fade_in_s=0.005, fade_out_s=0.05)

    # Gentle soft clipper if peaks exceed 1.0, then normalize to -1.0 dBFS
    peak = float(np.max(np.abs(audio)) + 1e-12)
    if peak > 0.95:
        audio = np.tanh(audio / max(peak, 1.0) * 1.15).astype(np.float32)
        peak = float(np.max(np.abs(audio)) + 1e-12)
    audio = (audio * (TARGET_PEAK / peak)).astype(np.float32)

    out_path = AUDIO_DIR / f"{slugify(spell_name)}.mp3"
    cmd = [
        ffmpeg_exe(),
        "-hide_banner",
        "-loglevel",
        "error",
        "-y",
        "-f",
        "f32le",
        "-ar",
        str(SAMPLE_RATE),
        "-ac",
        "2",
        "-i",
        "pipe:0",
        "-codec:a",
        "libmp3lame",
        "-b:a",
        "128k",
        str(out_path),
    ]
    subprocess.run(cmd, input=audio.tobytes(), check=True)
    return out_path


def write_manifest() -> Path:
    """Scan web/static/audio/*.mp3 and write web/static/audio/manifest.json."""
    AUDIO_DIR.mkdir(parents=True, exist_ok=True)
    entries = {}
    for mp3 in sorted(AUDIO_DIR.glob("*.mp3")):
        entries[mp3.stem] = f"/audio/{mp3.name}"
    manifest_path = AUDIO_DIR / "manifest.json"
    manifest_path.write_text(json.dumps(entries, indent=2) + "\n", encoding="utf-8")
    return manifest_path
