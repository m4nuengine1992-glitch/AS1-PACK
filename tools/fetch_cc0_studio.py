#!/usr/bin/env python3
"""Downloads exact verified CC0 1.0 WAV multi-samples from sgossner/VSCO-2-CE
and sgossner/VCSL via GitHub API/raw HTTPS, writes a manifest TSV, and invokes
daw_flac_builder to encode compact 16-bit 44.1 kHz FLAC files into
assets/instruments/.

All 21 instruments are strictly distinct (no WAV file is reused across any
two instruments) and both upstream repositories are licensed under CC0 1.0
Universal.
"""
import json
import os
import re
import subprocess
import sys
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor, as_completed

PITCH = {
    'C': 0, 'C#': 1, 'Db': 1, 'D': 2, 'D#': 3, 'Eb': 3,
    'E': 4, 'F': 5, 'F#': 6, 'Gb': 6, 'G': 7, 'G#': 8,
    'Ab': 8, 'A': 9, 'A#': 10, 'Bb': 10, 'B': 11,
}

# Match note tokens like _C4_, _C#3.wav, -F#2_, _Bb3_
NOTE_RE = re.compile(r'[_\-\s]([A-G][#b]?)(-?\d)(?=[_\-\.\s]|$)')

# Specification tuple:
# (display_name, repo, folder_path, include_substr, exclude_substr,
#  low_key, high_key, step, is_looped, max_sec, latest_attack, octave_offset, fixed_keys)
# Note: fixed_keys (if provided) maps substring -> midi_key for unpitched/custom hits.
SPECS = [
    # --- KEYBOARDS ---
    ('Grand Piano', 'VCSL',
     'Chordophones/Zithers/Grand Piano, Steinway B/NoSus',
     '_vl3_rr1.wav', '', 28, 96, 6, False, 4.0, 0.010, 1, None),

    # --- STRINGS ---
    ('Violin Solo', 'VSCO-2-CE',
     'Strings/Solo Violin/Arco Vib',
     '_f.wav', '', 55, 96, 4, True, 0.0, 0.045, 1, None),
    ('Double Bass', 'VSCO-2-CE',
     'Strings/Solo Contrabass/SusVib',
     '_v3_rr1.wav', '', 28, 60, 4, True, 0.0, 0.045, 2, None),
    ('String Ensemble', 'VSCO-2-CE',
     'Strings/Violin Section/susVib',
     '_v2.wav', '', 55, 91, 4, True, 0.0, 0.050, 2, None),
    ('Strings Legato', 'VSCO-2-CE',
     'Strings/Solo Contrabass/SusNV',
     '_v3_rr1.wav', '', 28, 60, 4, True, 0.0, 0.050, 2, None),

    # --- BRASS ---
    ('Trumpet', 'VSCO-2-CE',
     'Brass/Trumpet/susvib',
     '_v2_rr1.wav', '', 55, 86, 4, True, 0.0, 0.035, 2, None),
    ('Trombone', 'VSCO-2-CE',
     'Brass/Tenor Trombone/sus',
     '_v2_1.wav', '', 34, 72, 4, True, 0.0, 0.040, 2, None),
    ('French Horn', 'VSCO-2-CE',
     'Brass/F Horn/sus',
     '_v3_1.wav', '', 36, 77, 4, True, 0.0, 0.045, 2, None),
    ('Tuba', 'VSCO-2-CE',
     'Brass/Tuba/sus',
     '_v3_rr1_Mid.wav', '', 28, 60, 4, False, 3.5, 0.045, 2, None),

    # --- WOODWINDS ---
    ('Flute', 'VSCO-2-CE',
     'Woodwinds/Flute/susvib',
     '_v1_1.wav', '', 69, 96, 4, True, 0.0, 0.035, 2, None),
    ('Clarinet', 'VSCO-2-CE',
     'Woodwinds/Clarinet/susLong',
     '_v2_rr1_sum.wav', '', 50, 88, 4, True, 0.0, 0.035, 2, None),
    ('Oboe', 'VSCO-2-CE',
     'Woodwinds/Oboe/Sus',
     '_v3_Main.wav', '', 58, 91, 4, True, 0.0, 0.035, 2, None),
    ('Bassoon', 'VSCO-2-CE',
     'Woodwinds/Bassoon/sus',
     '_v2_1.wav', '', 34, 72, 4, True, 0.0, 0.035, 2, None),
    ('Saxophone', 'VCSL',
     'Aerophones/Reed Aerophones/Tenor Saxophone/Non-Vibrato',
     '_vl3_rr1.wav', '', 44, 82, 4, True, 0.0, 0.035, 2, None),

    # --- MALLETS ---
    ('Marimba', 'VSCO-2-CE',
     'Percussion/Marimba',
     '_loud_01.wav', '', 48, 108, 5, False, 2.2, 0.010, 2, None),
    ('Vibraphone', 'VCSL',
     'Idiophones/Struck Idiophones/Vibraphone/Hard Mallets',
     '_v3_rr1_Main.wav', '', 53, 89, 5, False, 3.2, 0.010, 2, None),
    ('Xylophone', 'VSCO-2-CE',
     'Percussion/Xylo',
     '_ff_01_far.wav', '', 72, 112, 4, False, 1.8, 0.010, 2, None),
    ('Glockenspiel', 'VSCO-2-CE',
     'Percussion/Glock',
     '.wav', '', 79, 120, 4, False, 2.5, 0.010, 2, None),

    # --- ORCHESTRAL ---
    ('Timpani', 'VSCO-2-CE',
     'Percussion/Timpani',
     '_Hit_v3_rr1_Sum.wav', 'Roll', 36, 65, 3, False, 3.5, 0.015, 1, None),
    ('Orchestral Percussion', 'VSCO-2-CE',
     'Percussion',
     '.wav', '', 36, 67, 1, False, 2.5, 0.010, 1, 'ORCH_PERC'),

    # --- WORLD ---
    ('Kalimba', 'VCSL',
     'Idiophones/Plucked Idiophones/Kalimba, Kenya',
     '_vl3_rr2.wav', '', 60, 100, 3, False, 2.4, 0.010, 2, None),
]


TREE_CACHE = {}


def load_tree_cache(repo, json_path):
    with open(json_path, 'rb') as f:
        raw = f.read()
    if raw[:2] in (b'\xff\xfe', b'\xfe\xff'):
        text = raw.decode('utf-16')
    else:
        text = raw.decode('utf-8-sig')
    data = json.loads(text)
    by_dir = {}
    for it in data.get('tree', []):
        if it.get('type') != 'blob':
            continue
        path = it['path']
        parent = os.path.dirname(path).replace('\\', '/')
        name = os.path.basename(path)
        by_dir.setdefault(parent, []).append({
            'type': 'file',
            'name': name,
            'path': path,
            'size': it.get('size', 0),
        })
    TREE_CACHE[repo] = by_dir


def gh_list_dir(repo, path):
    norm = path.strip('/').replace('\\', '/')
    if repo in TREE_CACHE:
        return TREE_CACHE[repo].get(norm, [])
    encoded = urllib.parse.quote(norm, safe='/')
    url = f'https://api.github.com/repos/sgossner/{repo}/contents/{encoded}?ref=master'
    req = urllib.request.Request(url, headers={
        'User-Agent': 'AS1-PAC-CC0-Fetcher/1.0',
        'Accept': 'application/vnd.github.v3+json',
    })
    with urllib.request.urlopen(req, timeout=30) as resp:
        return json.loads(resp.read().decode('utf-8'))


def parse_midi_key(filename, octave_offset=1):
    # Remove extension first
    stem = os.path.splitext(filename)[0]
    matches = NOTE_RE.findall(stem)
    if not matches:
        return None
    # Prefer the first clear note token (most VSCO/VCSL files place note before velocity/rr).
    note_name, octave_str = matches[0]
    if note_name not in PITCH:
        return None
    return PITCH[note_name] + 12 * (int(octave_str) + octave_offset)


def detect_octave_offset(names):
    # Infer if filenames use C3=60 or C4=60 (standard MIDI: C4=60 => octave_offset=1).
    # In VSCO/VCSL almost all files use scientific pitch (C4 = 60, so (4+1)*12 = 60).
    return 1


def select_files_for_spec(spec):
    (name, repo, folder, inc, exc, low_k, high_k, step,
     is_looped, max_sec, latest_atk, oct_off, fixed_mode) = spec

    if fixed_mode == 'ORCH_PERC':
        # Curated distinct orchestral percussion hits from VSCO-2-CE/Percussion
        picks = [
            (36, 'Percussion/BDrumNewhit_v7_rr1_Sum.wav'),
            (40, 'Percussion/Snare2-HitSN_v9_rr1_Sum.wav'),
            (45, 'Percussion/Tumba-HitN_v3_rr1_Sum.wav'),
            (50, 'Percussion/Conga-HitN_v3_rr1_Sum.wav'),
            (55, 'Percussion/cymbal-crash1_ff_rr1.wav'),
            (60, 'Percussion/gongHit_fff.wav'),
            (64, 'Percussion/Triangle3-Hit_v2_rr1_Sum.wav'),
            (67, 'Percussion/Cowbell1_Hit_v4_rr1_Sum.wav'),
        ]
        items = {it['path']: it for it in gh_list_dir(repo, 'Percussion') if it.get('type') == 'file'}
        selected = []
        for key, path in picks:
            if path in items:
                selected.append((key, repo, path, items[path]['size']))
        return selected

    items = gh_list_dir(repo, folder)
    wavs = [it for it in items if it.get('type') == 'file' and it['name'].lower().endswith('.wav')]
    if inc:
        filtered = [it for it in wavs if inc.lower() in it['name'].lower()]
        if filtered:
            wavs = filtered
    if exc:
        wavs = [it for it in wavs if exc.lower() not in it['name'].lower()]

    if name == 'Timpani':
        # Timpani files are typically named Timpani1_Hit_... (no note name) -> auto-detect via YIN (midiKey=0)
        # Or if note names exist, use them.
        by_key = {}
        auto_idx = 0
        for it in sorted(wavs, key=lambda x: x['name']):
            k = parse_midi_key(it['name'], oct_off)
            if k is not None and low_k <= k <= high_k:
                by_key.setdefault(k, it)
            else:
                # Assign temporary sequential placeholder >= -100; store midiKey=0 for YIN
                by_key[-(auto_idx + 1)] = it
                auto_idx += 1
        if all(k < 0 for k in by_key):
            # Up to 5 distinct timpani hits with YIN detection
            out = []
            for k in sorted(by_key.keys(), reverse=True)[:5]:
                it = by_key[k]
                out.append((0, repo, it['path'], it['size']))
            return out

    by_key = {}
    for it in sorted(wavs, key=lambda x: x['name']):
        k = parse_midi_key(it['name'], oct_off)
        if k is None:
            continue
        if low_k <= k <= high_k:
            by_key.setdefault(k, it)

    if not by_key:
        # Retry with relaxed filter (no inc filter) to see what filenames look like
        all_wavs = [it for it in items if it.get('type') == 'file' and it['name'].lower().endswith('.wav')]
        sample = [it['name'] for it in all_wavs[:6]]
        raise RuntimeError(f'{name}: no matching WAVs in {repo}/{folder} (inc={inc!r}). Sample: {sample}')

    keys = sorted(by_key.keys())
    # Subsample using greedy spacing by `step` semitones (compact yet smooth pitch coverage)
    chosen = [keys[0]]
    while chosen[-1] != keys[-1]:
        within = [k for k in keys if chosen[-1] < k <= chosen[-1] + step]
        if within:
            chosen.append(max(within))
        else:
            chosen.append(min(k for k in keys if k > chosen[-1]))

    # Cap at 11 keys per instrument for lean binary size
    if len(chosen) > 11:
        idxs = [round(i * (len(chosen) - 1) / 10) for i in range(11)]
        chosen = [chosen[i] for i in idxs]

    return [(k, repo, by_key[k]['path'], by_key[k]['size']) for k in chosen]


def download_file(repo, remote_path, local_path):
    if os.path.exists(local_path) and os.path.getsize(local_path) > 1000:
        return local_path
    os.makedirs(os.path.dirname(local_path), exist_ok=True)
    encoded = urllib.parse.quote(remote_path, safe='/')
    url = f'https://raw.githubusercontent.com/sgossner/{repo}/master/{encoded}'
    req = urllib.request.Request(url, headers={'User-Agent': 'AS1-PAC-CC0-Fetcher/1.0'})
    with urllib.request.urlopen(req, timeout=60) as resp:
        data = resp.read()
    with open(local_path, 'wb') as f:
        f.write(data)
    return local_path


def main():
    if len(sys.argv) < 5:
        print('Usage: fetch_cc0_studio.py <raw_dir> <manifest_tsv> <builder_exe> <output_flac_dir>')
        sys.exit(1)

    raw_dir, manifest_path, builder_exe, out_flac_dir = sys.argv[1:5]
    dry_run = '--dry-run' in sys.argv[5:]
    for arg in sys.argv[5:]:
        if arg.startswith('--tree-vsco='):
            load_tree_cache('VSCO-2-CE', arg.split('=', 1)[1])
        elif arg.startswith('--tree-vcsl='):
            load_tree_cache('VCSL', arg.split('=', 1)[1])
    os.makedirs(raw_dir, exist_ok=True)

    all_jobs = []
    seen_remote = set()
    total_raw_bytes = 0

    for spec in SPECS:
        name = spec[0]
        is_looped, max_sec, latest_atk = spec[8], spec[9], spec[10]
        files = select_files_for_spec(spec)
        spec_bytes = sum(sz for _, _, _, sz in files)
        total_raw_bytes += spec_bytes
        print(f'{name:24s} {len(files):2d} keys  {spec_bytes / 1e6:6.2f} MB raw  keys={[k for k,_,_,_ in files]}')
        for key, repo, rpath, sz in files:
            uid = f'{repo}:{rpath}'
            if uid in seen_remote:
                raise RuntimeError(f'Duplicate WAV selected across instruments: {uid}')
            seen_remote.add(uid)
            safe_rel = os.path.join(repo, rpath.replace('/', os.sep))
            lpath = os.path.join(raw_dir, safe_rel)
            all_jobs.append((name, repo, rpath, lpath, key, 1 if is_looped else 0, max_sec, latest_atk))

    print(f'TOTAL SELECTED: {len(all_jobs)} unique WAV files, {total_raw_bytes / 1e6:.2f} MB raw')
    if dry_run:
        return

    print('Downloading WAV files...')
    failed = []
    with ThreadPoolExecutor(max_workers=8) as ex:
        futs = {ex.submit(download_file, repo, rpath, lpath): (name, rpath)
                for (name, repo, rpath, lpath, *_) in all_jobs}
        done = 0
        for fut in as_completed(futs):
            done += 1
            try:
                fut.result()
                if done % 20 == 0 or done == len(all_jobs):
                    print(f'  Downloaded {done}/{len(all_jobs)}')
            except Exception as e:
                failed.append((futs[fut], str(e)))

    if failed:
        print('FAILED DOWNLOADS:')
        for info, err in failed:
            print(' ', info, err)
        sys.exit(2)

    with open(manifest_path, 'w', encoding='utf-8') as f:
        f.write('# name\twavPath\tmidiKey\tisLooped\tmaxSec\tlatestAttackSec\n')
        for (name, repo, rpath, lpath, key, is_looped, max_sec, latest_atk) in all_jobs:
            f.write(f'{name}\t{lpath}\t{key}\t{is_looped}\t{max_sec:.3f}\t{latest_atk:.3f}\n')

    print(f'Manifest written: {manifest_path}')
    print('Running daw_flac_builder...')
    subprocess.run([builder_exe, manifest_path, out_flac_dir], check=True)


if __name__ == '__main__':
    main()
