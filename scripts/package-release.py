"""Package a clean 4PlayersCoop build and its source as separate ZIP files."""

import argparse
from hashlib import sha256
from pathlib import Path
import re
import tomllib
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
RELEASE_FILES = (
    'Play-Coop.cmd', 'README.md', 'BUILD.md', 'LICENSE', 'THIRD_PARTY_NOTICES.md',
    'scripts/launch-coop.ps1', 'runtime/shvi/coop.ini',
    'runtime/shvi/natives/1794606036.json',
    'patches/larp-v1.0.0-reconstructed.patch', 'patches/larp-v1.2.4-coop.patch',
    'patches/scripthook-vi-coop.patch',
    'patches/minhook-coop.patch',
)
SOURCE_FILES = (
    'scripts/package-release.py', 'probe/CMakeLists.txt',
    'probe/coop_camera_core.cmake', 'probe/coop_camera_bridge.inl',
    'probe/coop_camera_view.h', 'probe/coop_spawn_bridge.inl', 'probe/coop_menu.h',
    'probe/coop_input_bridge.cpp', 'probe/coop_input_bridge.h', 'probe/story_probe.cpp',
    'probe/build/bridge_regression.cpp', 'probe/build/coop_regression.cpp',
)
UPSTREAM_DIRS = ('larp', 'scripthook-vi', 'minhook', 'imgui', 'zycore', 'zydis')
EXCLUDED = {'.git', '.github', '.vs', '.env', '.aws', '.codex', '__pycache__', 'target'}
NON_SOURCE = {'.exe', '.dll', '.asi', '.pdb', '.obj', '.lib', '.so', '.log', '.jpg',
              '.png', '.gif', '.ico', '.ttf', '.bmp', '.zip', '.pem', '.pfx'}
NOTICE_PREFIXES = ('LICENSE', 'LICENCE', 'NOTICE', 'COPYRIGHT', 'COPYING', 'UNLICENSE')


def source_entries(directory, *, vendored=False):
    for path in sorted(directory.rglob('*')):
        relative = path.relative_to(directory)
        if not path.is_file() or path.is_symlink() or EXCLUDED.intersection(relative.parts):
            continue
        if not vendored and path.suffix.lower() in NON_SOURCE:
            continue
        yield path


def rust_notices(sources):
    with (sources / 'larp/Cargo.lock').open('rb') as lock_file:
        packages = tomllib.load(lock_file)['package']
    entries = {}
    index = ['# Rust dependency notices', '', '| Package | SPDX license expression |',
             '| --- | --- |']
    for package in packages:
        if not package.get('source', '').startswith('registry+'):
            continue
        crate = f"{package['name']}-{package['version']}"
        directory = sources / 'vendor' / crate
        with (directory / 'Cargo.toml').open('rb') as manifest:
            metadata = tomllib.load(manifest)['package']
        index.append(f"| {crate} | `{metadata.get('license', 'See upstream license file')}` |")
        for path in source_entries(directory, vendored=True):
            if path.name.upper().startswith(NOTICE_PREFIXES):
                name = path.relative_to(directory).as_posix()
                entries[f'licenses/rust/{crate}/{name}'] = path
    return entries, '\n'.join(index) + '\n'


def archive(output, entries, generated):
    missing = [str(path) for path in entries.values() if not path.is_file()]
    if missing:
        raise SystemExit('Missing package inputs:\n' + '\n'.join(missing))
    with ZipFile(output, 'x', compression=ZIP_DEFLATED, compresslevel=6) as bundle:
        for name, path in sorted(entries.items()):
            bundle.write(path, name)
        for name, content in sorted(generated.items()):
            bundle.writestr(name, content)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True, help='Clean staging directory from BUILD.md')
    parser.add_argument('--version', required=True, help='Version label for the two new ZIPs')
    args = parser.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._-]*', args.version):
        parser.error('--version must be a filename-safe version label')

    work = args.work.resolve()
    sources = work / 'source'
    output = work / 'dist'
    output.mkdir(exist_ok=True)
    name = f'4PlayersCoop-{args.version}'
    release = output / f'{name}-Windows-x64.zip'
    source = output / f'{name}-Corresponding-Source.zip'
    if release.exists() or source.exists():
        raise SystemExit('Use a new version label or a clean output directory.')

    common = {name: ROOT / name for name in RELEASE_FILES}
    common.update({p.relative_to(ROOT).as_posix(): p for p in (ROOT / 'licenses').iterdir() if p.is_file()})
    notices, license_index = rust_notices(sources)
    common.update(notices)
    outputs = {
        'bin/larp-coop.exe': work / 'rust/x86_64-pc-windows-msvc/release/larp.exe',
        'runtime/shvi/shvi_core.dll': work / 'core/Release/shvi_core.dll',
        'runtime/shvi/plugins/story_probe.asi': work / 'plugin/Release/story_probe.asi',
    }
    hashes = ''.join(f'{sha256(path.read_bytes()).hexdigest()}  {name}\n'
                     for name, path in sorted(outputs.items()))
    metadata = {'licenses/rust/INDEX.md': license_index, 'SHA256SUMS.txt': hashes}
    bundled_source = {name: ROOT / name for name in SOURCE_FILES}
    for tree in (*UPSTREAM_DIRS, 'vendor'):
        directory = sources / tree
        if not directory.is_dir():
            raise SystemExit(f'Missing prepared source tree: {tree}')
        for path in source_entries(directory, vendored=tree == 'vendor'):
            bundled_source[path.relative_to(work).as_posix()] = path

    archive(release, {**common, **outputs}, metadata)
    archive(source, {**common, **bundled_source}, metadata)
    print(hashes, end='')
    for path in (release, source):
        with path.open('rb') as stream:
            print(f'{sha256_stream(stream)}  {path.name}')


def sha256_stream(stream):
    digest = sha256()
    for chunk in iter(lambda: stream.read(1024 * 1024), b''):
        digest.update(chunk)
    return digest.hexdigest()


if __name__ == '__main__':
    main()
