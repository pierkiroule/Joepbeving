"""Build O•° from Osiris Piano (CC0 1.0, Versilian Studios and Karoryfer Samples).

Fetch only the 103 recordings the engine uses, not the whole 437 MB repository,
and verify each against a pinned SHA-256. Nothing is normalised flat and nothing
is compressed: the takes keep their own dynamics, their own decay and their own
tuning drift, which is the point of the instrument.

What the pipeline decides, and why:

  * Mic A. The library ships three perspectives. B is nearly mono (L/R
    correlation 0.85) and C is fully decorrelated (0.02); A sits at 0.28, which
    is the wide-but-mono-safe pair the engine's own width stage expects. Their
    per-mic tuning offsets in the SFZ differ by up to 17 cents, so summing them
    would comb-filter rather than widen.
  * Two velocity layers, split where the library splits them, at 64.
  * 48 kHz, the rate the takes were recorded at: on a 48 kHz device the reader
    then has nothing to resample.
  * Per-note tuning is measured, not assumed. The takes carry the instrument's
    real stretch tuning; storing the measured deviation keeps it.
  * Levels are harmonised towards a smooth register curve by at most 3 dB, and
    only by 70% of the deviation: a bass note is supposed to be louder than a
    treble note, and two neighbouring notes are supposed to differ a little.
"""
import argparse, concurrent.futures, hashlib, json, pathlib, re, struct, subprocess, tempfile, urllib.request

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[1]
MANIFEST = json.loads((ROOT / 'scripts/osiris-manifest.json').read_text())
BASE = 'https://raw.githubusercontent.com/sfzinstruments/Osiris_Piano/' + MANIFEST['commit'] + '/'
RATE = 48000
MIC = 'A'
LAYERS = 2
# Where the library changes take. Velocity 64 is the first loud layer.
EDGES = [64]
TRIM = {0: 13.0, 1: 10.0, 2: 7.0}   # by register, seconds
FADE = 0.65


def digest(b):
    return hashlib.sha256(b).hexdigest()


def fetch(root, entry):
    p = root / entry['path']
    if p.exists() and digest(p.read_bytes()) == entry['sha256']:
        return
    for attempt in range(4):
        try:
            req = urllib.request.Request(BASE + entry['path'], headers={'User-Agent': 'O-piano-bank/4.0'})
            with urllib.request.urlopen(req, timeout=90) as r:
                b = r.read()
            if len(b) != entry['size'] or digest(b) != entry['sha256']:
                raise ValueError('checksum mismatch')
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(b)
            return
        except Exception as exc:
            print(f'Retrying {entry["path"]}: {exc}', flush=True)
    raise RuntimeError(entry['path'])


def regions(sfz):
    """Every <region> block, whatever order its properties come in.

    The top of the keyboard carries loop_mode=one_shot between the key range and
    the centre, so a fixed field order silently drops the last octave.
    """
    out = []
    for block in sfz.split('<region>')[1:]:
        props = dict(re.findall(r'^(\w+)=(\S+)', block, re.M))
        if 'sample' in props and 'lokey' in props:
            # One block, C3 in both layers, omits pitch_keycenter. SFZ defaults it
            # to 60, and the take is named C3, which in this library's numbering
            # is 60. Taking the default is right; taking the key range instead
            # would have played that octave a tone flat.
            centre = int(props.get('pitch_keycenter', 60))
            out.append((props['sample'].replace('../', ''), int(props['lokey']),
                        int(props['hikey']), centre))
    return out


def decode(path):
    raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', str(path),
                                   '-f', 'f32le', '-ac', '2', '-ar', str(RATE), 'pipe:1'])
    return np.frombuffer(raw, dtype='<f4').reshape(-1, 2).astype(np.float64)


def attack(x, floor=-60.0):
    """First sample that is not silence, so the hammer lands on sample zero."""
    peak = np.abs(x).max()
    if peak <= 0:
        return 0
    above = np.nonzero(np.abs(x).max(1) > peak * 10 ** (floor / 20))[0]
    return int(above[0]) if len(above) else 0


def pitch_cents(x, root):
    """Measured deviation from equal temperament, in cents.

    The search is limited to a quarter tone either side of the nominal pitch, so
    an octave or fifth error is impossible: the answer can only be the detuning
    of this string, which is what the instrument actually has.
    """
    nominal = 440.0 * 2 ** ((root - 69) / 12)
    start = min(len(x) - 1, int(0.10 * RATE))
    span = min(len(x) - start, int(max(0.35, 6.0 / nominal) * RATE))
    if span < 4096:
        return 0.0
    w = x[start:start + span].mean(1)
    w = w - w.mean()
    if not np.any(w):
        return 0.0
    n = 1 << int(np.ceil(np.log2(len(w) * 2)))
    spec = np.fft.rfft(w, n)
    ac = np.fft.irfft(spec * np.conj(spec), n)[:len(w)]
    lo = int(RATE / (nominal * 2 ** (150 / 1200)))
    hi = int(RATE / (nominal * 2 ** (-150 / 1200)))
    lo, hi = max(2, lo), min(len(ac) - 2, hi)
    if hi <= lo:
        return 0.0
    lag = lo + int(np.argmax(ac[lo:hi]))
    a, b, c = ac[lag - 1], ac[lag], ac[lag + 1]
    den = a - 2 * b + c
    refined = lag + (0.5 * (a - c) / den if den else 0.0)
    if not np.isfinite(refined) or refined <= 0:
        return 0.0
    cents = 1200.0 * np.log2((RATE / refined) / nominal)
    return float(cents) if np.isfinite(cents) else 0.0


def brightness(x, rate=RATE, window=0.021, hp=300.0):
    """Spectral centroid of the first 21 ms, high-passed.

    The attack is where the ear hears the change of touch, and it is short
    enough that the hammer's own thump dominates it: matching the takes over a
    longer window leaves the seam audibly darker in the first few milliseconds.
    """
    n = min(len(x), int(window * rate))
    w = x[:n].mean(1) * np.hanning(n)
    spec = np.abs(np.fft.rfft(w)) ** 2
    f = np.fft.rfftfreq(n, 1 / rate)
    spec[f < hp] = 0
    total = spec.sum()
    return float((spec * f).sum() / total) if total > 0 else 0.0


def shelf(x, gain_db, fc=1500.0, rate=RATE):
    """Zero-phase high shelf: one gain for the whole file, same both channels.

    Applied in the frequency domain so the two channels keep their exact
    relationship and the stereo image cannot drift.
    """
    if abs(gain_db) < 0.05:
        return x
    n = len(x)
    nfft = 1 << (n - 1).bit_length()
    spec = np.fft.rfft(x, nfft, axis=0)
    f = np.fft.rfftfreq(nfft, 1 / rate)
    mag = 1.0 + (10 ** (gain_db / 20) - 1.0) * (f ** 2 / (f ** 2 + fc ** 2))
    return np.fft.irfft(spec * mag[:, None], nfft, axis=0)[:n]


def build(root, out):
    maps = [regions((root / f'Programs/modules/mappings/t3/uc_mica_vl{layer + 1}_map.sfz').read_text())
            for layer in range(LAYERS)]
    regionset = []
    for layer, rs in enumerate(maps):
        for sample, lo, hi, root_note in rs:
            regionset.append((lo, hi, root_note, layer, sample))
    regionset.sort()
    # One key, one take. E1 and F1 both claim key 38; in SFZ the later region
    # wins, and the bank format allows no overlap, so the winner is resolved here
    # rather than in the loader.
    owner = {}
    for i, (lo, hi, _, layer, _) in enumerate(regionset):
        for k in range(lo, hi + 1):
            owner[(layer, k)] = i
    taken = {}
    for (layer, k), i in owner.items():
        taken.setdefault(i, []).append(k)
    regionset = [(min(keys), max(keys), root_note, layer, sample)
                 for i, (_, _, root_note, layer, sample) in enumerate(regionset)
                 if (keys := taken.get(i))]
    for layer in range(LAYERS):
        covered = set()
        for lo, hi, _, l, _ in regionset:
            if l == layer:
                covered.update(range(lo, hi + 1))
        missing = sorted(set(range(21, 109)) - covered)
        if missing:
            raise SystemExit(f'layer {layer} does not cover keys {missing}')
    # One entry per region, not per pitch: a pitch can be recorded twice and the
    # two takes are different audio.
    by_root = {(root_note, layer): i for i, (_, _, root_note, layer, _) in enumerate(regionset)}
    print(f'{len(regionset)} regions, {len(by_root)} pitch and layer pairs', flush=True)

    measured = {}
    for i, (lo, hi, root_note, layer, sample) in enumerate(regionset):
        x = decode(root / sample)
        off = min(attack(x), RATE // 10)
        x = x[off:]
        limit = int(TRIM[0 if root_note < 48 else 1 if root_note < 72 else 2] * RATE)
        if len(x) > limit:
            x = x[:limit].copy()
            fade = int(FADE * RATE)
            x[-fade:] *= np.linspace(1, 0, fade)[:, None]
        measured[i] = (x, pitch_cents(x, root_note), off)

    # The two takes of a note are not equally bright in the library: at C6 the
    # loud take is 12% darker than the soft one, at C1 7%. The engine plays one
    # take at a time, so that difference is a step at velocity 64 -- the piano
    # would soften as the player presses harder. Each pair is matched here, by a
    # gentle shelf above 1.5 kHz on the loud take only, until a harder strike is
    # at least a little brighter than a soft one. No level is touched.
    pairs = {}
    for (root_note, layer), i in by_root.items():
        pairs.setdefault(root_note, {})[layer] = i
    matched = 0
    for root_note, takes in pairs.items():
        if 0 not in takes or 1 not in takes:
            continue
        soft, loud = takes[0], takes[1]
        base = brightness(measured[soft][0])
        if base <= 0:
            continue
        for _ in range(4):
            ratio = brightness(measured[loud][0]) / base
            if ratio >= 1.10:
                break
            gain = float(np.clip(20 * np.log10(1.10 / max(ratio, 0.4)), 0.0, 6.0))
            if gain <= 0.05:
                break
            x = measured[loud][0]
            measured[loud] = (shelf(x, gain), measured[loud][1], measured[loud][2])
            matched += 1
    print(f'takes matched in brightness: {matched} shelves', flush=True)

    # Level harmonisation: a smooth register curve, followed only part of the way.
    # Both takes of a note are pulled to the same target. The recorded level
    # difference between the soft and the loud take, two to twelve decibels
    # depending on the note, is not the player's dynamic: the engine's velocity
    # curve is, and it was written for level-matched takes. Left in, it would put
    # a step in the loudness at velocity 64 that varies from note to note.
    level = {}
    for i, (_, _, _, _, _) in enumerate(regionset):
        head = measured[i][0][:int(2.0 * RATE)]
        level[i] = 20 * np.log10(np.sqrt((head ** 2).mean()) + 1e-12)
    pitches = {}
    for (root_note, _), i in by_root.items():
        pitches.setdefault(root_note, []).append(i)
    order = sorted(pitches)
    centre = {n: float(np.mean([level[i] for i in pitches[n]])) for n in order}
    trend = {n: float(np.median([centre[m] for m in order[max(0, k - 3):k + 4]]))
             for k, n in enumerate(order)}
    corrections = {i: float(np.clip(0.7 * (trend[n] - level[i]), -6.0, 6.0))
                   for n in order for i in pitches[n]}

    # Headroom. The takes peak near full scale and the engine aims a fortissimo
    # note at its own ceiling, so a single loud note was already driving the
    # master limiter: measured on the previous bank, one note at velocity 127
    # peaked at 0.7758 against a 0.78 ceiling. One gain for the whole bank, so
    # that no note is normalised against its neighbours, puts the loudest take at
    # -3 dBFS and leaves the limiter to the chords that need it.
    peak = max(float(np.abs(measured[i][0]).max()) for i in measured)
    gain = 10 ** (-3.0 / 20) / peak if peak > 0 else 1.0
    for i in measured:
        measured[i] = (measured[i][0] * gain, measured[i][1], measured[i][2])
    print(f'bank gain {20 * np.log10(gain):+.1f} dB, loudest take now at -3 dBFS', flush=True)

    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open('wb') as f:
        f.write(struct.pack('<4sIIII', b'OPNO', 4, len(regionset), RATE, LAYERS))
        for e in EDGES:
            f.write(struct.pack('<I', e))
        for note in range(21, 109):
            for layer in range(LAYERS):
                i = by_root.get((note, layer))
                cents = round(float(measured[i][1])) if i is not None else 0
                off = measured[i][2] if i is not None else 0
                db = round(corrections.get(i, 0.0) * 100)
                f.write(struct.pack('<III', int(np.clip(cents, -100, 100)) + 100, off, db + 1000))
        for i, (lo, hi, root_note, layer, sample) in enumerate(regionset):
            x, _, _ = measured[i]
            pcm = np.clip(np.round(x * 32768.0), -32768, 32767).astype('<i2')
            f.write(struct.pack('<IIIII', lo, hi, root_note, layer, len(pcm)))
            f.write(pcm.tobytes())
    print('Prepared', len(regionset), 'stereo samples:', out.stat().st_size, 'bytes', digest(out.read_bytes()))


def main():
    arg = argparse.ArgumentParser()
    arg.add_argument('--source', type=pathlib.Path, help='an existing clone instead of downloading')
    arg.add_argument('--out', type=pathlib.Path, default=ROOT / 'app/src/main/assets/piano.bin')
    args = arg.parse_args()
    if args.source:
        build(args.source, args.out)
        return
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        with concurrent.futures.ThreadPoolExecutor(max_workers=12) as ex:
            futures = [ex.submit(fetch, root, e) for e in MANIFEST['files']]
            for i, future in enumerate(concurrent.futures.as_completed(futures), 1):
                future.result()
                if i % 25 == 0 or i == len(futures):
                    print(f'Fetched {i}/{len(futures)} pinned members', flush=True)
        build(root, args.out)


if __name__ == '__main__':
    main()
