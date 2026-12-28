#!/usr/bin/env python3
"""Makes src/effects/steelplate/PlateOnset.h: the first 60 ms of the steel plate reverb, worked out from the plate's physics.

    python3 tools/make_plate_onset.py            writes the header
    python3 tools/make_plate_onset.py --check    also prints how well the finished reverb keeps to the plate's figures

NEVER EDIT PlateOnset.h BY HAND: change this file and run it again (it needs only numpy).

What it does (docs/effects.md, "The steel plate reverb"):

  The reverb plate of the late 1950s is a sheet of cold-rolled steel, 2 m x 1 m and half a millimetre thick, hung by its
  corners in a frame. A coil in the middle shakes it, two pickups listen to it, and a porous damping plate beside it is
  moved nearer to shorten the reverb. A thin sheet carries high notes much faster than low ones, so a click arrives at
  a pickup as a quick downward chirp, and within a few thousandths of a second it has bounced off the edges so often
  that the sound is a dense wash: that start is what makes a plate sound like a plate.

  This tool adds up every way the sheet can ring below 22.5 kHz (about 29,000 of them: the modes of a simply supported
  plate) to get what each pickup hears in the first 60 ms after a click. The app plays that start exactly (a short
  convolution) and hands over to a network of 32 delay lines for the tail, the way the makers of the best-known plug-in
  copy of this plate published in 2009. The network is fed the first 31 ms of this start, so the tail is made of the
  plate's own sound.

  Three plates are made (the plug-in has three, A, B and C): the same sheet with the driver and pickups in other places,
  and each with its own tone.

The figures marked MEASURED below were taken from fifteen impulse responses of a real plate (three tone settings, five
damper settings, 48 kHz, shared under a Creative Commons licence). The recordings themselves are not in the repository
and are not needed to run this tool: only what was read off them is here.
"""

import sys
import numpy as np

SR = 48000
BLOCK = 32                      # the app's convolution works in pieces of 32 samples
SECONDS = 0.060                 # how much of the start is kept
FEED_END = 0.031                # the tail network is fed the start up to here ...
FADE_END = 0.059                # ... and the start has faded away by here, the network having filled in

# ---- the sheet ----
YOUNG, POISSON, DENSITY = 2.0e11, 0.3, 7872.0      # cold-rolled carbon steel
LX, LY, THICK = 2.0, 1.0, 0.0005
TENSION = 600.0                                     # N/m: the corner clamps (it only matters below about 60 Hz)
TOP_HZ = 22500.0

def stiffness():
    return THICK * np.sqrt (YOUNG / (12.0 * DENSITY * (1.0 - POISSON ** 2)))

# ---- how fast each part of the sound dies away, in dB per second ----
# MEASURED, by octave band, on the real plate: the sheet itself with the damper far away (63 Hz: 4 dB/s ... 12 kHz: 78 dB/s),
# and what the damper adds at a short setting (32 dB/s at the bottom, 10 at the top). Both are well described (within about
# a tenth) by a level and two first-order shelves, which is also what each delay line of the app's network can do:
#     rate (f) = c0 + c1 * shelf (f, FC1) + c2 * shelf (f, FC2),    shelf (f, fc) = (f/fc)^2 / (1 + (f/fc)^2)
FC1, FC2 = 448.6, 6910.3
SHEET  = np.array ([4.516, 18.520, 73.616])
DAMPER = np.array ([34.246, -19.932, -7.481])

def shelf (f, fc):
    return (f / fc) ** 2 / (1.0 + (f / fc) ** 2)

def rate (f, c):
    return c[0] + c[1] * shelf (f, FC1) + c[2] * shelf (f, FC2)

# ---- the three plates ----
# Where the driver and the two pickups sit (metres from one corner), how its own decay differs (multipliers on SHEET),
# and its tone: dB against 1 kHz at third-octave steps from 50 Hz to 20 kHz. MEASURED: tone B is the real plate at its
# brightest setting against the bare physics (a pickup that reads the sheet's speed would be flat): the driver, the
# pickups and the amplifiers roll the top off from about 3 kHz and the bottom off under 150 Hz. C is the same plate at
# its middle setting. A is B with a little more top, as a brighter plate of the same make.
THIRDS = 1000.0 * 2.0 ** (np.arange (-13, 14) / 3.0)
TONE_B = np.array ([-15.0, -11.0, -8.0, -6.0, -4.0, -2.0, -1.0, 0.0, 1.5, 2.0, 2.0, 1.0, 0.0, 0.0, 0.0, -0.5, -1.0, -1.5, -2.5, -4.5, -7.5, -10.5, -12.5, -15.5, -17.5, -19.5, -21.0])
TONE_C = np.array ([-13.5, -9.5, -7.0, -5.0, -3.0, -1.5, 0.0, 1.5, 2.5, 3.0, 3.0, 1.5, 0.3, 0.0, -0.5, -1.5, -3.5, -4.5, -6.8, -10.5, -15.0, -18.5, -20.5, -23.5, -25.0, -27.0, -28.0])
TONE_A = TONE_B + np.interp (np.log (THIRDS), np.log ([2000.0, 6000.0, 20000.0]), [0.0, 4.0, 6.0])

PLATES = [
    { 'name': 'A', 'drive': (1.05, 0.52), 'left': (0.27, 0.30), 'right': (1.83, 0.74), 'sheet': (1.0, 1.0, 0.9),  'tone': TONE_A },
    { 'name': 'B', 'drive': (0.62, 0.45), 'left': (1.38, 0.68), 'right': (1.84, 0.76), 'sheet': (1.0, 1.0, 1.0),  'tone': TONE_B },
    { 'name': 'C', 'drive': (0.80, 0.56), 'left': (1.52, 0.20), 'right': (1.82, 0.82), 'sheet': (1.0, 1.05, 1.1), 'tone': TONE_C },
]

# ---- the tail network, as the app has it (SteelPlate.cpp must hold the same figures) ----
LINES = 32

def primes_between (lo, hi):
    sieve = np.ones (hi + 1, bool)
    sieve[:2] = False
    for i in range (2, int (hi ** 0.5) + 1):
        if sieve[i]:
            sieve[i * i::i] = False
    return [p for p in range (lo, hi + 1) if sieve[p]]

def line_lengths():
    """32 lengths from 30 to 75 ms, evenly spread in log time, each moved to the nearest prime."""
    want = np.geomspace (0.030 * SR, 0.075 * SR, LINES)
    ps = np.array (primes_between (int (0.030 * SR) - 50, int (0.075 * SR) + 50))
    out = []
    for w in want:
        for p in ps[np.argsort (np.abs (ps - w))]:
            if p not in out:
                out.append (int (p))
                break
    return np.array (out)

def hadamard (n):
    h = np.array ([[1.0]])
    while h.shape[0] < n:
        h = np.block ([[h, h], [h, -h]])
    return h / np.sqrt (n)

def line_shelf (g, fc):
    """First-order high shelf: gain g at the top, 1 at the bottom, half its dB at fc whatever g is."""
    k = np.tan (np.pi * fc / SR) * np.sqrt (g)
    return (g + k) / (1.0 + k), (k - g) / (1.0 + k), (k - 1.0) / (1.0 + k)

def setting (seconds, sheet):
    """Reverberation Time (seconds at 500 Hz) -> how much of the sheet's own decay and of the damper's."""
    ri, rd = rate (500.0, sheet), rate (500.0, DAMPER)
    need = 60.0 / seconds
    if need >= ri:
        return 1.0, (need - ri) / rd
    return need / ri, 0.0

def network (feed_m, feed_s, seconds, sheet, n_out):
    lens = line_lengths()
    h = hadamard (LINES)
    s, d = setting (seconds, sheet)
    c = s * sheet + d * DAMPER
    tau = lens / SR
    g0 = 10.0 ** (-tau * c[0] / 20.0)
    a = line_shelf (10.0 ** (-tau * c[1] / 20.0), FC1)
    b = line_shelf (10.0 ** (-tau * c[2] / 20.0), FC2)
    bufs = np.zeros ((LINES, lens.max() + 1))
    pos = np.zeros (LINES, int)
    xa = np.zeros (LINES); ya = np.zeros (LINES); xb = np.zeros (LINES); yb = np.zeros (LINES)
    i = np.arange (LINES)
    sign = np.array ([1.0 if bin (k).count ('1') % 2 == 0 else -1.0 for k in range (LINES)])
    in_m = np.where (i % 2 == 0, sign, 0.0)
    in_s = np.where (i % 2 == 1, sign, 0.0)
    flip = np.where ((i // 4) % 2 == 0, 1.0, -1.0)
    tap_m = np.where ((i // 2) % 2 == 0, flip, 0.0)
    tap_s = np.where ((i // 2) % 2 == 1, flip, 0.0)
    out_m = np.zeros (n_out); out_s = np.zeros (n_out)
    for t in range (n_out):
        o = bufs[i, pos]
        out_m[t] = tap_m @ o
        out_s[t] = tap_s @ o
        y1 = a[0] * o + a[1] * xa - a[2] * ya; xa = o; ya = y1
        y2 = b[0] * y1 + b[1] * xb - b[2] * yb; xb = y1; yb = y2
        v = h @ (y2 * g0)
        if t < len (feed_m):
            v = v + in_m * feed_m[t] + in_s * feed_s[t]
        bufs[i, pos] = v
        pos = (pos + 1) % lens
    return out_m, out_s

# ---- the sheet's modes ----
def modes():
    kap = stiffness()
    k2max = 2.0 * np.pi * TOP_HZ / kap
    m = np.arange (1, int (np.sqrt (k2max) * LX / np.pi) + 2)[:, None]
    n = np.arange (1, int (np.sqrt (k2max) * LY / np.pi) + 2)[None, :]
    k2 = (m * np.pi / LX) ** 2 + (n * np.pi / LY) ** 2
    w = np.sqrt (TENSION / (DENSITY * THICK) * k2 + kap ** 2 * k2 ** 2)
    keep = w < 2.0 * np.pi * TOP_HZ
    return np.broadcast_to (m, k2.shape)[keep], np.broadcast_to (n, k2.shape)[keep], w[keep]

def plate_response (plate, seconds, time500 = None):
    """What the two pickups hear after a click on the driver (each a column), as the sheet's speed there."""
    mm, nn, w = modes()
    f = w / (2.0 * np.pi)
    sheet = SHEET * np.array (plate['sheet'])
    if time500 is None:
        r = rate (f, sheet)
    else:
        s, d = setting (time500, sheet)
        r = rate (f, s * sheet + d * DAMPER)
    sigma = r / 8.685889638
    taper = np.clip ((TOP_HZ - f) / (0.08 * TOP_HZ), 0.0, 1.0)
    taper = 0.5 - 0.5 * np.cos (np.pi * taper)
    def shape (p):
        return np.sin (mm * np.pi * p[0] / LX) * np.sin (nn * np.pi * p[1] / LY)
    amps = [shape (plate['drive']) * shape (plate[side]) * taper for side in ('left', 'right')]
    n = int (round (seconds * SR))
    out = np.zeros ((n, 2))
    turn = np.exp ((-sigma + 1j * w) / SR)
    z = np.ones (len (w), complex)
    for i in range (n):
        out[i, 0] = np.dot (amps[0], z.real)
        out[i, 1] = np.dot (amps[1], z.real)
        z *= turn
    return out * 2.0 / np.sqrt (len (w))

def tone_filter (tone_db, taps = 1024):
    """A minimum-phase filter with the tone curve's response (so nothing sounds before the click)."""
    n = 8192
    f = np.fft.rfftfreq (n, 1.0 / SR)
    lf = np.log (np.maximum (f, 10.0))
    db = np.interp (lf, np.log (THIRDS), tone_db)
    below = f < THIRDS[0]
    db[below] = tone_db[0] + 12.0 * np.log2 (np.maximum (f[below], 5.0) / THIRDS[0])      # 12 dB an octave on down
    logmag = db * np.log (10.0) / 20.0
    cep = np.fft.irfft (logmag, n)
    fold = np.zeros (n)
    fold[0] = cep[0]
    fold[1:n // 2] = 2.0 * cep[1:n // 2]
    fold[n // 2] = cep[n // 2]
    h = np.fft.irfft (np.exp (np.fft.rfft (fold)), n)[:taps]
    return h * np.concatenate ([np.ones (taps // 2), 0.5 + 0.5 * np.cos (np.pi * np.arange (taps // 2) / (taps // 2))])

def fade (n):
    t = np.arange (n) / SR
    u = np.clip ((t - FEED_END) / (FADE_END - FEED_END), 0.0, 1.0)
    return np.cos (0.5 * np.pi * u)

def band (x, lo, hi):
    n = len (x)
    spec = np.fft.rfft (x)
    f = np.fft.rfftfreq (n, 1.0 / SR)
    def edge (fc, up):
        w = fc * (2 ** (1 / 12) - 2 ** (-1 / 12))
        a = np.clip ((f - (fc - w / 2)) / w, 0.0, 1.0)
        s = 0.5 - 0.5 * np.cos (np.pi * a)
        return s if up else 1.0 - s
    return np.fft.irfft (spec * edge (lo, True) * edge (hi, False), n)

def ring_time (x, top = -5.0, bottom = -25.0):
    e = np.cumsum (x[::-1] ** 2)[::-1]
    d = 10.0 * np.log10 (e / e[0] + 1.0e-30)
    i0, i1 = int (np.argmax (d <= top)), int (np.argmax (d <= bottom))
    if i1 <= i0:
        return float ('nan')
    return -60.0 / np.polyfit (np.arange (i0, i1) / SR, d[i0:i1], 1)[0]

def main():
    check = '--check' in sys.argv
    n_keep = int (round (SECONDS * SR))
    feed_n = ((int (FEED_END * SR) - BLOCK) // BLOCK) * BLOCK + BLOCK      # whole pieces of the start, counted as the app counts them
    lines = []
    lines.append ('// MADE BY tools/make_plate_onset.py: NEVER EDIT BY HAND. Change that file and run it again.')
    lines.append ('//')
    lines.append ('// The first 60 ms of the steel plate reverb: what each of the two pickups hears after a click on the driver, added up')
    lines.append ('// from the modes of a 2 m x 1 m x 0.5 mm steel sheet, for each of the three plates, at 48 kHz, with the damper far away.')
    lines.append ('// docs/effects.md, "The steel plate reverb".')
    lines.append ('')
    lines.append ('#pragma once')
    lines.append ('')
    lines.append ('namespace gigrig::fx::plateonset')
    lines.append ('{')
    lines.append ('')
    lines.append (f'constexpr int rate = {SR};')
    lines.append (f'constexpr int length = {n_keep};')
    lines.append (f'constexpr int plates = {len (PLATES)};')
    lines.append (f'constexpr double feedEnd = {FEED_END}, fadeEnd = {FADE_END};      // seconds: the network is fed the start up to feedEnd; the start has faded out by fadeEnd')
    lines.append ('')
    lines.append ('/** How loud the network is put under the start, in dB: levelDb - slopeDb * (the decay at 500 Hz in dB per second). */')
    lines.append ('struct Plate { const float* left; const float* right; float sheet[3]; float levelDb, slopeDb; };')
    lines.append ('')

    table = []
    for plate in PLATES:
        raw = plate_response (plate, SECONDS + 0.001)
        tone = tone_filter (plate['tone'])
        k = np.stack ([np.convolve (raw[:, c], tone)[:n_keep] for c in range (2)], 1)
        # The app's convolution answers one piece late, so the start's first piece must be silence (the sheet's own
        # travelling time, about a thousandth of a second, gives it that): what little is there is faded in after it.
        lead = np.abs (k[:BLOCK + 4]).max() / np.abs (k).max()
        if lead > 5.0e-3:
            raise SystemExit (f"plate {plate['name']}: the start is not silent for its first {BLOCK + 4} samples ({lead:.4f} of its peak): move a pickup further from the driver")
        k[:BLOCK] = 0.0
        k[BLOCK:BLOCK + 16] *= (0.5 - 0.5 * np.cos (np.pi * (np.arange (16) + 0.5) / 16.0))[:, None]

        # How loud the network must be under the start, at three settings, from the plate itself played on for 0.7 s.
        sheet = SHEET * np.array (plate['sheet'])
        gains = []
        report = []
        for seconds in (1.0, 2.5, 4.5):
            full = plate_response (plate, 0.70, seconds)
            full = np.stack ([np.convolve (full[:, c], tone)[:len (full)] for c in range (2)], 1)
            m, s = 0.5 * (full[:, 0] + full[:, 1]), 0.5 * (full[:, 0] - full[:, 1])
            fm, fs = network (m[:feed_n], s[:feed_n], seconds, sheet, len (m))
            a, b = band (m, 300.0, 12000.0), band (fm, 300.0, 12000.0)
            i0, i1 = int (0.10 * SR), int (0.65 * SR)
            gains.append (10.0 * np.log10 (np.mean (a[i0:i1] ** 2) / np.mean (b[i0:i1] ** 2)))
            if check:
                g = 10.0 ** (gains[-1] / 20.0)
                w = fade (len (m))
                hybrid = m * w + g * fm
                row = []
                for fc in (125, 250, 500, 1000, 2000, 4000, 8000, 12000):
                    lo, hi = fc / 2 ** 0.5, min (fc * 2 ** 0.5, 0.98 * SR / 2)
                    hb, pb = band (hybrid, lo, hi), band (m, lo, hi)
                    steps = [10.0 * np.log10 (np.mean (hb[j:j + 480] ** 2) / np.mean (pb[j:j + 480] ** 2)) for j in range (0, i1, 480)]
                    row.append ((fc, 60.0 / rate (fc, setting (seconds, sheet)[0] * sheet + setting (seconds, sheet)[1] * DAMPER), ring_time (hb), ring_time (pb), np.mean (steps[2:8]), np.mean (steps[10:])))
                report.append ((seconds, row))
        rates = np.array ([60.0 / t for t in (1.0, 2.5, 4.5)])
        slope, level = np.polyfit (rates, gains, 1)
        table.append ((plate, k, level, -slope))

        if check:
            print (f"plate {plate['name']}: network level {level:.2f} dB - {-slope:.4f} x rate; fits {[round (float (g), 2) for g in gains]}")
            for seconds, row in report:
                print (f"  time {seconds} s:   band   wanted   hybrid   plate itself   level against the plate at 20-80 ms, after 100 ms (dB)")
                for fc, want, got, itself, early, late in row:
                    print (f"            {fc:6d} {want:8.2f} {got:8.2f} {itself:8.2f} {early:16.1f} {late:8.1f}")

    for plate, k, level, slope in table:
        for c, side in enumerate (('Left', 'Right')):
            lines.append (f"inline constexpr float plate{plate['name']}{side}[length] = {{")
            vals = [(t if ('.' in t or 'e' in t) else t + '.0') + 'f' for t in (f'{v:.6g}' for v in k[:, c])]
            for i in range (0, len (vals), 12):
                lines.append ('    ' + ', '.join (vals[i:i + 12]) + ',')
            lines.append ('};')
            lines.append ('')

    lines.append ('inline constexpr Plate plate[plates] = {')
    for plate, k, level, slope in table:
        s = SHEET * np.array (plate['sheet'])
        lines.append (f"    {{ plate{plate['name']}Left, plate{plate['name']}Right, {{ {s[0]:.4f}f, {s[1]:.4f}f, {s[2]:.4f}f }}, {level:.3f}f, {slope:.5f}f }},      // plate {plate['name']}")
    lines.append ('};')
    lines.append ('')
    lines.append (f'/** The damper, the two shelves every line of the network has, and the lines (docs/effects.md). */')
    lines.append (f'constexpr float damper[3] = {{ {DAMPER[0]:.4f}f, {DAMPER[1]:.4f}f, {DAMPER[2]:.4f}f }};')
    lines.append (f'constexpr double shelfHz[2] = {{ {FC1}, {FC2} }};')
    lines.append (f'constexpr int lines = {LINES};')
    lines.append ('constexpr int lineLength[lines] = { ' + ', '.join (str (int (v)) for v in line_lengths()) + ' };      // samples at 48 kHz')
    lines.append ('')
    lines.append ('} // namespace gigrig::fx::plateonset')
    lines.append ('')

    import os
    here = os.path.dirname (os.path.abspath (__file__))
    path = os.path.join (here, '..', 'src', 'effects', 'steelplate', 'PlateOnset.h')
    with open (path, 'w', newline = '\n') as out:
        out.write ('\n'.join (lines))
    print ('wrote', os.path.normpath (path), f'({sum (len (l) + 1 for l in lines) // 1024} KB)')

if __name__ == '__main__':
    main()
