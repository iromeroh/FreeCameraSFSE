"""Build a Vortex / manual-install ZIP of FreeCameraSFSE from the build that is deployed (tested) in the game.

Layout (Data/ at the ZIP root, as Vortex expects):
  Data/SFSE/Plugins/FreeCameraSFSE.dll
  Data/SFSE/Plugins/FreeCameraSFSE.ini           the game's INI as tested (--example-ini: the repo example instead)
  Data/SFSE/Plugins/FreeCameraSFSE.ini.example
  README_FreeCameraSFSE.txt

Every file must equal the game's copy (the tested build); --allow-untested skips that check.
Writes <out>/FreeCameraSFSE_<version>_<date>.zip plus .zip.sha256 and .validation.json.

Usage: python tools/package_vortex.py --version 0.1 [--out DIR] [--example-ini] [--allow-untested]
"""
import argparse
import datetime
import hashlib
import json
import subprocess
import zipfile
from pathlib import Path

import mod  # tools/mod.py: BUILT (source, game destination), GAME, INI, EXAMPLE, ROOT

DEFAULT_OUT = mod.ROOT.parent / 'Distribution'
SHA = lambda b: hashlib.sha256(b).hexdigest()

README = """FreeCameraSFSE {version} ({date}, commit {commit})

A floating camera that leaves your character exactly where it is, even seated or dancing in furniture
(Starfield 1.16.244, SFSE plugin). Requires: SFSE, Address Library for SFSE Plugins.

- Home toggles it. Mouse looks, WASD moves along the view, Space / C up / down, Shift is 4x.
- Menus keep working; the camera pauses while the cursor is shown.
- Settings: Data\\SFSE\\Plugins\\FreeCameraSFSE.ini. Log: Documents\\My Games\\Starfield\\SFSE\\Logs\\FreeCameraSFSE.log

Work-in-progress snapshot.
"""


def collect(check_deployed, example_ini):
    files = {}
    for src, dst in mod.BUILT:
        data = src.read_bytes()
        if check_deployed:
            assert dst.exists() and dst.read_bytes() == data, f'{dst} differs from the build (not the tested one)'
        files['Data/' + dst.relative_to(mod.GAME / 'Data').as_posix()] = data
    ini = mod.EXAMPLE if example_ini or not mod.INI.exists() else mod.INI
    files['Data/SFSE/Plugins/FreeCameraSFSE.ini'] = ini.read_bytes()
    return files, ini


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--version', required=True)
    ap.add_argument('--out', type=Path, default=DEFAULT_OUT)
    ap.add_argument('--example-ini', action='store_true', help='ship the repo example as FreeCameraSFSE.ini')
    ap.add_argument('--allow-untested', action='store_true')
    a = ap.parse_args()

    files, ini = collect(not a.allow_untested, a.example_ini)
    assert b'\xef\xbb\xbf' not in files['Data/SFSE/Plugins/FreeCameraSFSE.ini'], 'BOM in FreeCameraSFSE.ini'
    commit = subprocess.run(['git', '-C', str(mod.ROOT), 'rev-parse', '--short', 'HEAD'],
                            capture_output=True, text=True).stdout.strip() or 'unknown'
    now = datetime.datetime.now()
    files['README_FreeCameraSFSE.txt'] = README.format(
        version=a.version, date=now.strftime('%Y-%m-%d'), commit=commit).replace('\n', '\r\n').encode()

    name = f'FreeCameraSFSE_{a.version}_{now.strftime("%Y-%m-%d_%H%M%S")}'
    a.out.mkdir(parents=True, exist_ok=True)
    archive = a.out / (name + '.zip')
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for path in sorted(files):
            z.writestr(path, files[path])
    data = archive.read_bytes()
    with zipfile.ZipFile(archive) as z:
        assert z.testzip() is None and sorted(z.namelist()) == sorted(files)
    (a.out / (name + '.zip.sha256')).write_text(f'{SHA(data)}  {archive.name}\n')
    report = {
        'archive': archive.name, 'version': a.version, 'commit': commit, 'sha256': SHA(data), 'bytes': len(data),
        'files': len(files), 'tested_build_matches_game': not a.allow_untested,
        'ini_from': str(ini), 'file_hashes': {p: SHA(files[p]) for p in sorted(files)},
    }
    (a.out / (name + '.validation.json')).write_text(json.dumps(report, indent=2) + '\n')
    print(archive)
    for path in sorted(files):
        print(f'  {len(files[path]):>9}  {path}')


if __name__ == '__main__':
    main()
