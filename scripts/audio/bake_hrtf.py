#!/usr/bin/env python3
"""Bake the KU100 dummy head, Drift's standard ears, into the asset that HrtfSet.cpp loads.

Real people's ears go through the app's own converter instead (tools/bakeears.cpp). It does the same
except for the averaging below, which only suits a head that was built symmetric.

Usage (the SOFA file is an untrusted download, hence -I):
  uv venv ~/.venvs/sofa
  uv pip install --python ~/.venvs/sofa/bin/python numpy scipy h5py
  ~/.venvs/sofa/bin/python -I scripts/audio/bake_hrtf.py D1_48K_24bit_256tap_FIR_SOFA.sofa \\
      resources/hrtf/sadie2_ku100.hrtf

Written for the SADIE II KU100 set (subject D1, 48 kHz), which is already diffuse-field equalised:
https://www.york.ac.uk/sadie-project/database.html

What it does:
  * Decimates the measured latitude/longitude directions to a near-uniform, left/right symmetric grid.
  * Makes the head symmetric: the left ear at azimuth a and the right ear at -a are two measurements
    of one ideal ear, so their log magnitudes are averaged and their arrival times made antisymmetric.
    A source straight ahead then sits exactly in the middle.
  * Rebuilds each ear as a minimum-phase filter from its magnitude (real cepstrum), cut to TAPS.
  * Stores the arrival time separately: the lag that best aligns the minimum-phase filter with the
    measurement below 3 kHz, as an offset from the midpoint between the ears.
  * Scales everything by one factor so that pink noise from straight ahead keeps its level.
  * Triangulates the directions for three-neighbour interpolation.

The file layout is described in src/engine/audio/spatial/HrtfSet.h.
"""

import argparse
import struct
import sys

import h5py
import numpy as np
from scipy.spatial import ConvexHull

VERSION = 2
TAPS = 128
FADE = 16
FFT = 8192
RATE = 48000

# Measured elevation rings and the azimuth step used on each, about 5 degrees of arc apart.
RINGS = {0.0: 5, 15.0: 5, 25.0: 6, 35.3: 6, 45.0: 9, 54.0: 10, 64.8: 12, 75.0: 20, 90.0: 360}


def grid():
    """(azimuth, elevation) in degrees, azimuth positive to the right."""
    points = []
    for elevation, step in RINGS.items():
        for sign in (1, -1) if elevation else (1,):
            points += [(float(a), sign * elevation) for a in range(0, 360, step)]
    return points


def unit(azimuth, elevation):
    a, e = np.radians(azimuth), np.radians(elevation)
    return np.array([np.sin(a) * np.cos(e), np.sin(e), np.cos(a) * np.cos(e)])


def log_magnitude(h):
    return np.log(np.maximum(np.abs(np.fft.rfft(h, FFT)), 1e-6))


def minimum_phase(log_mag):
    cepstrum = np.fft.irfft(log_mag, FFT)
    cepstrum[1:FFT // 2] *= 2.0
    cepstrum[FFT // 2 + 1:] = 0.0
    return np.fft.irfft(np.exp(np.fft.rfft(cepstrum, FFT)), FFT)


def cut(h):
    out = h[:TAPS].copy()
    out[-FADE:] *= 0.5 + 0.5 * np.cos(np.pi * (np.arange(FADE) + 0.5) / FADE)
    return out


def low_pass_spectrum(h, hz):
    f = np.fft.rfftfreq(FFT, 1.0 / RATE)
    return np.fft.rfft(h, FFT) * np.exp(-0.5 * (f / hz) ** 4)


def lag(a, b, hz):
    """Samples by which a trails b, from the peak of their low-passed cross-correlation."""
    up = 16
    cross = low_pass_spectrum(a, hz) * np.conj(low_pass_spectrum(b, hz))
    c = np.fft.irfft(cross, FFT * up)
    i = int(np.argmax(c))
    y0, y1, y2 = c[i - 1], c[i], c[(i + 1) % len(c)]
    p = i + 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2)
    return (p - len(c) if p > len(c) / 2 else p) / up


def db(x):
    return 20.0 * np.log10(np.maximum(x, 1e-9))


def erb_levels(h):
    """Level in dB per ERB-wide band, 200 Hz to 16 kHz."""
    power = np.abs(np.fft.rfft(h, FFT)) ** 2
    f = np.fft.rfftfreq(FFT, 1.0 / RATE)
    number = lambda hz: 21.4 * np.log10(1 + 0.00437 * hz)
    edges = (10 ** (np.arange(np.ceil(number(200)), number(16000)) / 21.4) - 1) / 0.00437
    return np.array([10 * np.log10(power[(f >= lo) & (f < hi)].mean() + 1e-12)
                     for lo, hi in zip(edges[:-1], edges[1:])])


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("sofa")
    parser.add_argument("output")
    args = parser.parse_args()

    with h5py.File(args.sofa, "r") as sofa:
        if int(sofa["Data.SamplingRate"][0]) != RATE:
            sys.exit("expected a 48 kHz set")
        if sofa["ReceiverPosition"][0, 1, 0] <= 0:
            sys.exit("expected receiver 0 to be the left ear")
        source = sofa["SourcePosition"][:]
        irs = sofa["Data.IR"][:]
    # SOFA azimuth runs to the left.
    index = {(round(-a % 360, 1) % 360, round(e, 1)): i for i, (a, e, _) in enumerate(source)}

    points = grid()
    vectors = np.array([unit(*p) for p in points])
    originals, targets, filters, itds = [], [], [], []
    for azimuth, elevation in points:
        left, right = irs[index[azimuth, elevation]]
        mirror_left, mirror_right = irs[index[-azimuth % 360, elevation]]
        target = 0.5 * (log_magnitude(left) + log_magnitude(mirror_right))
        originals.append((left, right))
        targets.append(target)
        filters.append(minimum_phase(target))

        def arrival(h):
            return lag(h, minimum_phase(log_magnitude(h)), 3000.0)

        # Positive: the left ear is later.
        itds.append(0.5 * ((arrival(left) - arrival(right)) + (arrival(mirror_right) - arrival(mirror_left))))
    filters = np.array([cut(h) for h in filters])
    offsets = 0.5 * np.array(itds) / RATE

    front = points.index((0.0, 0.0))
    f = np.fft.rfftfreq(FFT, 1.0 / RATE)
    band = (f >= 60) & (f <= 16000)
    pink = np.sum(np.abs(np.fft.rfft(filters[front], FFT))[band] ** 2 / f[band]) / np.sum(1.0 / f[band])
    gain = 1.0 / np.sqrt(pink)
    filters *= gain

    lookup = {p: i for i, p in enumerate(points)}
    mirrored = [lookup[-azimuth % 360, elevation] for azimuth, elevation in points]
    hull = ConvexHull(vectors)
    triangles = []
    for a, b, c in hull.simplices:
        if np.dot(np.cross(vectors[b] - vectors[a], vectors[c] - vectors[a]), vectors[a]) < 0:
            b, c = c, b
        triangles.append((a, b, c))
    # Four directions on one plane can be cut either way. Cut them on the left as on the right.
    right = [t for t in triangles if vectors[list(t), 0].min() > -1e-9]
    triangles = right + [(mirrored[a], mirrored[c], mirrored[b]) for a, b, c in right]
    if len(triangles) != 2 * len(points) - 4:
        sys.exit("triangulation does not close")

    scales = np.abs(filters).max(axis=1) / 32767.0
    quantised = np.round(filters / scales[:, None]).astype("<i2")
    with open(args.output, "wb") as out:
        out.write(b"DHRT" + struct.pack("<5I", VERSION, RATE, TAPS, len(points), len(triangles)))
        out.write(vectors.astype("<f4").tobytes())
        # Then the right ear: the left one at the mirrored direction.
        for ears in (offsets, scales):
            out.write(ears.astype("<f4").tobytes() + ears[mirrored].astype("<f4").tobytes())
        out.write(np.array(triangles, "<u2").tobytes())
        out.write(quantised.tobytes() + quantised[mirrored].tobytes())
        size = out.tell()

    # Report: how far the baked filters are from the measurement.
    baked = quantised * scales[:, None] / gain
    bins = (f >= 200) & (f <= 16000)
    target_error, erb_error, original_erb, ear_erb, itd_error = [], [], [], [], []
    for i, (azimuth, elevation) in enumerate(points):
        j = lookup[-azimuth % 360, elevation]
        left, right = originals[i]
        target = np.fft.irfft(np.exp(targets[i]), FFT)
        target_error.append((db(np.abs(np.fft.rfft(baked[i], FFT))) - targets[i] * 20 / np.log(10))[bins])
        power_target = erb_levels(target)
        erb_error.append(erb_levels(baked[i]) - power_target)
        original_erb += [erb_levels(baked[i]) - erb_levels(left), erb_levels(baked[j]) - erb_levels(right)]
        ear_erb.append(erb_levels(left) - erb_levels(originals[j][1]))
        # What a listener gets from filter plus delay against the measured pair, both below 1.5 kHz.
        itd_error.append((lag(baked[i], baked[j], 1500.0) + itds[i] - lag(left, right, 1500.0)) / RATE * 1e6)
    rms = lambda e: np.sqrt(np.mean(np.square(e)))
    print(f"{len(points)} directions, {len(triangles)} triangles, {size} bytes, gain {db(gain):.2f} dB")
    print(f"baked vs symmetric target, 200 Hz-16 kHz: per bin {rms(target_error):.2f} dB rms, "
          f"per ERB band {rms(erb_error):.2f} dB rms, {np.abs(erb_error).max():.2f} dB worst")
    print(f"baked vs each measured ear, per ERB band: {rms(original_erb):.2f} dB rms "
          f"(the two measured ears differ from each other by {rms(ear_erb):.2f} dB rms)")
    print(f"ITD below 1.5 kHz vs measured pair: {rms(itd_error):.1f} us rms, {np.abs(itd_error).max():.1f} us worst")
    print("azimuth  ITD us (right ear leads)  measured us   ILD dB  measured dB")
    for azimuth in (0.0, 30.0, 60.0, 90.0, 135.0, 180.0):
        i, j = lookup[azimuth, 0.0], lookup[-azimuth % 360, 0.0]
        left, right = originals[i]
        energy = lambda h: 10 * np.log10(np.sum(np.square(h)))
        print(f"{azimuth:7.0f}  {(lag(baked[i], baked[j], 1500.0) + itds[i]) / RATE * 1e6:10.0f}"
              f"  {lag(left, right, 1500.0) / RATE * 1e6:26.0f}"
              f"  {energy(baked[j]) - energy(baked[i]):7.1f}  {energy(right) - energy(left):7.1f}"
              f"   stored {itds[i] / RATE * 1e6:.0f}")


if __name__ == "__main__":
    main()
