"""Stage only reviewed build inputs, never a developer runtime."""
from pathlib import Path
import json
from hashlib import sha256
from build import compile_all, OUTPUTS
from prepare import prepare

BUILD_FILES = """scripts/build.py scripts/prepare.py scripts/stage.py scripts/upstream.json
patches/vodka-v0.8.1-coop.patch patches/scripthook-vi-coop.patch patches/shvi-idle-overlay.patch
patches/minhook-coop.patch
probe/CMakeLists.txt probe/coop_camera_core.cmake probe/coop_camera_bridge.inl
probe/coop_camera_view.h probe/coop_spawn_bridge.inl probe/coop_phone.h
probe/coop_phone_bridge.inl probe/coop_shortcuts.h probe/coop_menu.h probe/coop_health.h
probe/coop_input_bridge.cpp probe/coop_input_bridge.h probe/story_probe.cpp
probe/build/bridge_regression.cpp probe/build/coop_regression.cpp""".split()

REVIEWED_DEPS_FINGERPRINT = 'PENDING_AUDIT'


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def inventory(root):
    files = BUILD_FILES + ['.cargo/config.toml']
    for p in (root / 'source').rglob('*'):
        name = p.relative_to(root).as_posix()
        if name.startswith('source/vodka/target/'):
            continue  # Generated DXIL shader cache
        if p.is_symlink():
            raise ValueError(name)
        if p.is_file():
            files.append(name)
    return {name: digest(root / name) for name in sorted(files)}


def fingerprint(inputs):
    return sha256(json.dumps(inputs, sort_keys=True).encode()).hexdigest()


def stage(root, cache, read, host_build=None):
    for name in BUILD_FILES:
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(read(name).replace(b'\r\n', b'\n'))
    prepare(root, cache)
    inputs = inventory(root)
    # Aggregate lock includes every path and byte, including crates and their Cargo checksums.
    dependencies = {k: v for k, v in inputs.items() if k.startswith('source/')}
    actual = fingerprint(dependencies)
    if REVIEWED_DEPS_FINGERPRINT == 'PENDING_AUDIT' or actual != REVIEWED_DEPS_FINGERPRINT:
        raise ValueError(f'Prepared tree differs from reviewed inventory (actual={actual})')
    (root / 'inputs.json').write_text(json.dumps(inputs, indent=2))
    compile_all(root, host_build=host_build)
    if inventory(root) != inputs:
        raise ValueError('Source changed during compilation')
    return inputs, {name: digest(root / output) for name, output in OUTPUTS.items()}
