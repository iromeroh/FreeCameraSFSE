"""Install / retire FreeCameraSFSE in the game folder. Run with the game closed.

    python FreeCameraSFSEPlugin/tools/mod.py install [--check]   copy the DLL and INI example (INI only if missing)
    python FreeCameraSFSEPlugin/tools/mod.py retire  [--check]   back up INI + log, remove the plugin's files
    python FreeCameraSFSEPlugin/tools/mod.py status              what is in the game now

Shortcuts: FreeCameraSFSEPlugin/install.cmd, FreeCameraSFSEPlugin/retire.cmd.
The game's FreeCameraSFSE.ini may carry the player's edits: install never overwrites it; when the game has none,
install restores the newest retire backup (else the example). Both refuse to run while Starfield.exe is running.
"""
import argparse
import filecmp
import json
import shutil
import subprocess
import sys
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GAME = Path(json.loads((ROOT / 'config' / 'paths.json').read_text(encoding='utf-8'))['game_root'])
PLUGINS = GAME / 'Data' / 'SFSE' / 'Plugins'
LOG = Path.home() / 'OneDrive' / 'Documentos' / 'My Games' / 'Starfield' / 'SFSE' / 'Logs' / 'FreeCameraSFSE.log'
BACKUPS = ROOT / 'backups'
INI = PLUGINS / 'FreeCameraSFSE.ini'
EXAMPLE = ROOT / 'config' / 'FreeCameraSFSE.ini.example'

BUILT = [  # (source, destination)
    (ROOT / 'build-vs' / 'Release' / 'FreeCameraSFSE.dll', PLUGINS / 'FreeCameraSFSE.dll'),
    (EXAMPLE, PLUGINS / 'FreeCameraSFSE.ini.example'),
]
GAME_FILES = [dst for _, dst in BUILT] + [INI]


def game_running():
    out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq Starfield.exe', '/NH'], capture_output=True, text=True)
    return 'starfield.exe' in out.stdout.lower()


def newest_backup_ini():
    candidates = sorted(BACKUPS.glob('retired_*/FreeCameraSFSE.ini'), key=lambda p: p.stat().st_mtime)
    return candidates[-1] if candidates else None


def install(check):
    for src, _ in BUILT:
        if not src.exists():
            sys.exit(f'missing build output: {src}  (run build_windows.cmd)')
    if not PLUGINS.is_dir():
        sys.exit(f'SFSE plugin folder not found: {PLUGINS}')
    verb = 'would copy' if check else 'copy    '
    for src, dst in BUILT:
        if dst.exists() and filecmp.cmp(src, dst, shallow=False):
            print(f'same     {dst.name}')
        else:
            print(f'{verb} {dst.name}')
            if not check:
                shutil.copy2(src, dst)
    if INI.exists():
        print(f'kept     {INI.name} (existing, may carry your edits)')
    else:
        src = newest_backup_ini() or EXAMPLE
        print(f'{verb} {INI.name} from {src.relative_to(ROOT)}')
        if not check:
            shutil.copy2(src, INI)


def retire(check):
    present = [f for f in GAME_FILES if f.exists()]
    keep = BACKUPS / f'retired_{datetime.now().strftime("%Y-%m-%d_%H%M%S")}'
    for src in (INI, LOG):
        if src.exists():
            print(f'{"would back up" if check else "back up "} {src.name} -> backups/{keep.name}/')
            if not check:
                keep.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src, keep / src.name)
    for f in present:
        print(f'{"would remove" if check else "remove  "} {f.relative_to(GAME)}')
        if not check:
            f.unlink()
    if not present:
        print('nothing  no FreeCameraSFSE files in the game folder')


def status():
    for f in GAME_FILES:
        print(f'{"present" if f.exists() else "absent "}  {f.relative_to(GAME)}')
    newest = newest_backup_ini()
    print(f'backup   {newest.relative_to(ROOT) if newest else "none"}')


def main():
    ap = argparse.ArgumentParser(description='Install / retire FreeCameraSFSE in the game folder.')
    ap.add_argument('command', choices=['install', 'retire', 'status'])
    ap.add_argument('--check', action='store_true', help='show what would change, write nothing')
    a = ap.parse_args()
    if a.command == 'status':
        return status()
    if game_running() and not a.check:
        sys.exit('Starfield is running: close the game first.')
    install(a.check) if a.command == 'install' else retire(a.check)


if __name__ == '__main__':
    main()
