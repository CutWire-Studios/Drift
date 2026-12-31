#!/usr/bin/env python3
"""Write the small SOFA files that tst_ears.cpp imports. A ball for a head, no ears worth the name:

  uv pip install --python ~/.venvs/sofa/bin/python numpy netCDF4
  ~/.venvs/sofa/bin/python -I tests/data/ears/make_fixtures.py tests/data/ears
"""

import sys
from pathlib import Path

import netCDF4
import numpy as np

HEAD = 0.0875
SOUND = 343.0
TAPS = 96


def grid(lowest=-90):
    """(azimuth to the left, elevation), about 20 degrees apart."""
    points = []
    for elevation in range(-80, 81, 20):
        if elevation >= lowest:
            count = max(3, round(18 * np.cos(np.radians(elevation))))
            points += [(360.0 * i / count, float(elevation)) for i in range(count)]
    return points + [(0.0, 90.0)]


def ear(azimuth, elevation, side, rate):
    """Impulse response and arrival time at one ear, side +1 for the left one."""
    towards = np.sin(np.radians(azimuth)) * np.cos(np.radians(elevation)) * side
    late = HEAD / SOUND * (-towards if towards > 0 else np.arcsin(-towards))
    # The far ear loses treble, and sound from behind a little.
    behind = max(0.0, -np.cos(np.radians(azimuth)) * np.cos(np.radians(elevation)))
    pole = 0.05 + 0.5 * max(0.0, -towards) + 0.2 * behind + (0.05 if side > 0 else 0.0)
    f = np.fft.rfftfreq(1024, 1 / rate)
    z = np.exp(-2j * np.pi * f / rate)
    spectrum = (1 - pole) / (1 - pole * z) * np.exp(-2j * np.pi * f * (late + 0.0006))
    spectrum *= 1 / (1 + (f / (0.42 * rate)) ** 16)
    return np.fft.irfft(spectrum)[:TAPS], late


def write(path, points, rate=48000, convention="SimpleFreeFieldHRIR", cartesian=False, separate_delays=False):
    responses = np.zeros((len(points), 2, TAPS))
    delays = np.zeros((len(points) if separate_delays else 1, 2))
    # A file that is unusual in one way is unusual in all: the right ear comes first in it.
    sides = (-1, 1) if cartesian else (1, -1)
    for m, (azimuth, elevation) in enumerate(points):
        for r, side in enumerate(sides):
            h, late = ear(azimuth, elevation, side, rate)
            if separate_delays:
                f = np.fft.rfftfreq(1024, 1 / rate)
                h = np.fft.irfft(np.fft.rfft(h, 1024) * np.exp(2j * np.pi * f * late))[:TAPS]
                delays[m, r] = (late + 0.0005) * rate
            responses[m, r] = np.round(h, 4)
    a, e = np.radians(np.array(points)).T
    position = np.array([(p[0], p[1], 1.2) for p in points])
    if cartesian:
        position = 1.2 * np.stack([np.cos(a) * np.cos(e), np.sin(a) * np.cos(e), np.sin(e)], 1)

    with netCDF4.Dataset(path, "w", format="NETCDF4") as out:
        out.setncatts({"Conventions": "SOFA", "Version": "1.0", "SOFAConventions": convention,
                       "SOFAConventionsVersion": "1.0", "DataType": "FIR", "RoomType": "free field",
                       "APIName": "make_fixtures.py", "Title": "Synthetic test head", "License": "GPL-3.0"})
        for name, size in {"M": len(points), "R": 2, "E": 1, "N": TAPS, "C": 3, "I": 1}.items():
            out.createDimension(name, size)

        def put(name, dimensions, values, **attributes):
            variable = out.createVariable(name, "f8", dimensions, zlib=True, complevel=9)
            variable[:] = values
            variable.setncatts(attributes)

        plain = {"Type": "cartesian", "Units": "metre"}
        put("ListenerPosition", ("I", "C"), [[0, 0, 0]], **plain)
        put("ListenerView", ("I", "C"), [[1, 0, 0]], **plain)
        put("ListenerUp", ("I", "C"), [[0, 0, 1]])
        put("ReceiverPosition", ("R", "C", "I"), np.array([[0, HEAD * s, 0] for s in sides])[:, :, None], **plain)
        put("EmitterPosition", ("E", "C", "I"), np.zeros((1, 3, 1)), **plain)
        put("SourcePosition", ("M", "C"), position,
            **(plain if cartesian else {"Type": "spherical", "Units": "degree, degree, metre"}))
        put("Data.IR", ("M", "R", "N"), responses)
        put("Data.SamplingRate", ("I",), [rate], Units="hertz")
        put("Data.Delay", ("M" if separate_delays else "I", "R"), delays)


def main():
    folder = Path(sys.argv[1])
    write(folder / "ball.sofa", grid())
    # The same head in the other notation: no directions below -40 degrees, 44.1 kHz.
    write(folder / "cartesian.sofa", grid(-40), rate=44100, cartesian=True, separate_delays=True)
    write(folder / "convention.sofa", grid()[:4], convention="GeneralFIR")
    write(folder / "sparse.sofa", grid()[::9])
    write(folder / "front.sofa", [p for p in grid() if np.cos(np.radians(p[0])) > -0.1])


if __name__ == "__main__":
    main()
