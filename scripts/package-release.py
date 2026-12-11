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
AMD_FILES = ('AMD.md', 'Play-Coop-AMD.cmd', 'scripts/amd-options.ps1', 'patches/larp-amd-4.6-coop.patch')
AMD_NOTICES = {
    'LICENSE.txt': 'LICENSE',
    'UPSTREAM-README.md': 'README.md',
    'D3D12MA-LICENSE.txt': 'crates/larp-gpu/d3d12ma/LICENSE.txt',
    'D3D12MA-NOTICES.txt': 'crates/larp-gpu/d3d12ma/NOTICES.txt',
    'NIS-LICENSE.txt': 'crates/larp-gpu/src/nis/LICENSE.txt',
}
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


def amd_shaders(larp):
    directory = larp / 'target/shader-replace'
    files = {
        f'bin/shader-replace-coop-amd/{path.name}': path
        for path in directory.glob('*')
        if path.is_file() and path.suffix.lower() in {'.dxil', '.views', '.interface'}
    }
    if not any(name.endswith('.dxil') for name in files):
        raise SystemExit('Missing AMD shader replacements. Build the AMD host before packaging.')
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True, help='Clean staging directory from BUILD.md')
    parser.add_argument('--version', required=True, help='Version label for the two new ZIPs')
    parser.add_argument('--amd', action='store_true', help='Package the amd-4.6 staging tree from AMD.md')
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
    larp = sources / 'larp'
    if args.amd:
        common.update({name: ROOT / name for name in AMD_FILES})
        common.update({f'licenses/larp-amd/{name}': larp / path for name, path in AMD_NOTICES.items()})
    notices, license_index = rust_notices(sources)
    common.update(notices)
    runtime = 'runtime-coop-amd' if args.amd else 'runtime'
    executable = 'larp-coop-amd.exe' if args.amd else 'larp-coop.exe'
    outputs = {
        f'bin/{executable}': work / 'rust/x86_64-pc-windows-msvc/release/larp.exe',
        f'{runtime}/shvi/shvi_core.dll': work / 'core/Release/shvi_core.dll',
        f'{runtime}/shvi/plugins/story_probe.asi': work / 'plugin/Release/story_probe.asi',
    }
    if args.amd and b'4PlayersCoop-amd-4.6' not in outputs[f'bin/{executable}'].read_bytes():
        raise SystemExit('The host is missing the AMD 4.6 build stamp. Follow AMD.md before packaging.')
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

    binary_files = {**common, **outputs}
    if args.amd:
        for name in ('runtime/shvi/coop.ini', 'runtime/shvi/natives/1794606036.json'):
            binary_files[name.replace('runtime/', f'{runtime}/', 1)] = binary_files.pop(name)
        binary_files.pop('Play-Coop.cmd')
        binary_files.update(amd_shaders(larp))
    archive(release, binary_files, metadata)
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
