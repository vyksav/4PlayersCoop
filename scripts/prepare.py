"""Prepare pinned sources in an empty directory on a short drive."""
from pathlib import Path
import json
import urllib.request
import zipfile
from build import RUST, run, sha256

CORE_TREES = ('scripthook-vi', 'minhook', 'imgui', 'zycore', 'zydis')


def prepare(root, cache):
    src = root / 'source'
    src.mkdir()
    pins = json.loads((root / 'scripts/upstream.json').read_text())

    # 1. VODKA v0.8.1 host source + consolidated co-op patch
    v_repo, v_rev, v_digest = pins['vodka']
    vodka_zip = (cache or root) / 'vodka-upstream.zip'
    if not cache:
        urllib.request.urlretrieve(f'https://codeload.github.com/{v_repo}/zip/{v_rev}', vodka_zip)
    if sha256(vodka_zip.read_bytes()).hexdigest() != v_digest:
        raise ValueError(f'Unexpected upstream archive: {v_repo} {v_rev}')
    with zipfile.ZipFile(vodka_zip) as z:
        if z.comment.decode() != v_rev:
            raise ValueError(v_repo)
        for entry in z.namelist():
            if entry.endswith('/'):
                continue
            relative = Path(entry.split('/', 1)[1])
            if relative.parts[0] in ('.github', '.vscode', '.vs', 'docs', 'launcher', 'linux', 'AGENTS.md', 'CLAUDE.md'):
                continue
            if relative.suffix.lower() in ('.png', '.jpg', '.gif', '.ttf', '.bmp', '.ico'):
                continue
            dest = src / 'vodka' / relative
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(z.read(entry))

    apply = ['git', '--git-dir=.git', '--work-tree=.', 'apply', '--no-index']
    vodka_patch = root / 'patches/vodka-v0.8.1-coop.patch'
    run(*apply, vodka_patch, cwd=src / 'vodka')
    run(*apply, '--reverse', '--check', vodka_patch, cwd=src / 'vodka')

    # 2. Pinned ScriptHook VI, MinHook, Dear ImGui, Zycore, Zydis from v1.1.0 Corresponding Source
    c_repo, c_tag, c_digest, c_asset = pins['core-source']
    core_zip = (cache or root) / c_asset
    if not cache:
        urllib.request.urlretrieve(f'https://github.com/{c_repo}/releases/download/{c_tag}/{c_asset}', core_zip)
    if sha256(core_zip.read_bytes()).hexdigest() != c_digest:
        raise ValueError(f'Unexpected core source archive: {c_asset}')
    prefixes = tuple(f'source/{name}/' for name in CORE_TREES)
    with zipfile.ZipFile(core_zip) as z:
        for entry in z.namelist():
            if entry.endswith('/') or not entry.startswith(prefixes):
                continue
            dest = root / entry
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(z.read(entry))

    # Confirm base co-op patches are present in the extracted trees, then apply the VODKA idle overlay patch.
    run(*apply, '--reverse', '--check', root / 'patches/minhook-coop.patch', cwd=src / 'minhook')
    run(*apply, '--reverse', '--check', root / 'patches/scripthook-vi-coop.patch', cwd=src / 'scripthook-vi')
    idle_patch = root / 'patches/shvi-idle-overlay.patch'
    run(*apply, idle_patch, cwd=src / 'scripthook-vi')
    run(*apply, '--reverse', '--check', idle_patch, cwd=src / 'scripthook-vi')

    sdk = (src / 'scripthook-vi/sdk/include/shvi/shvi.h').read_bytes()
    if not all(token in sdk.splitlines() for token in
               (b'#define SHVI_ABI_MAJOR 1', b'#define SHVI_ABI_MINOR 8')):
        raise ValueError('Expected ScriptHook ABI 1.8')
    if not (src / 'vodka/apps/larp/src/scripthook_host.rs').is_file():
        raise ValueError('Missing patched VODKA host')
    if not (src / 'vodka/crates/larp-hle/src/modules/gameinput/coop_input.rs').is_file():
        raise ValueError('Missing VODKA co-op input bridge')

    run('cargo', RUST, 'vendor', '--locked', '--versioned-dirs', src / 'vendor',
        *(['--offline'] if cache else []), cwd=src / 'vodka')
    (root / '.cargo').mkdir()
    (root / '.cargo/config.toml').write_text(
        '[source.crates-io]\nreplace-with = "vendored-sources"\n'
        '[source.vendored-sources]\ndirectory = "source/vendor"\n')
