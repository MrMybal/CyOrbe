#!/usr/bin/env python3
"""CySokl, CySkalyr and CyKive packages for each CyOrbe configuration.

CyOrbe links CySkalyr (maths), which brings CySokl (foundation), and CyOrbe::CyKive links CyKive
with its CySkalyr adapter. CyOrbe always builds against the LATEST COMMIT of each of the three
sibling checkouts (../CySokl, ../CySkalyr, ../CyKive, or CYSOKL_SOURCE_DIR / CYSKALYR_SOURCE_DIR /
CYKIVE_SOURCE_DIR): the sources of the committed HEAD are exported with `git archive` (never
uncommitted work in progress) and built OUT OF THEIR TREES, into build/deps/<host>-<variant>/ of this
repository, with the configuration of the preset (Debug CRT for debug, AddressSanitizer for asan,
shared CySokl and CySkalyr for shared). Nothing is ever written inside the checkouts. A variant is
rebuilt only when the HEAD commit of one of the three checkouts changes.

The minimum versions below are those of the latest commits: CyOrbe is validated against them.
"""

from __future__ import annotations

import hashlib
import os
import platform
import io
import shutil
import subprocess
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

REQUIRED_CYSOKL = (0, 5, 0)
REQUIRED_CYSKALYR = (0, 12, 1)
REQUIRED_CYKIVE = (0, 6, 0)
DEPENDENCIES = ("CySokl", "CySkalyr", "CyKive")

# Must match what CyOrbe's own ASan translation units define (see cyorbe_apply_compile_options):
# CyKive is a non-instrumented package, so every library in an MSVC ASan process turns the STL
# container annotations off, otherwise the linker reports an annotate_vector mismatch.
MSVC_ASAN_DEFINES = "/D_DISABLE_VECTOR_ANNOTATION /D_DISABLE_STRING_ANNOTATION"


def host_tag() -> str:
    return {"Windows": "windows", "Linux": "linux", "Darwin": "macos"}.get(platform.system(), platform.system().lower())


def is_windows() -> bool:
    return platform.system() == "Windows"


def source_dir(name: str) -> Path:
    env_name = f"{name.upper()}_SOURCE_DIR"
    candidate = os.environ.get(env_name)
    path = Path(candidate).resolve() if candidate else (ROOT.parent / name)
    if not (path / "CMakeLists.txt").exists():
        raise SystemExit(f"error: {name} sources not found at {path} (set {env_name})")
    return path


def installed_version(prefix: Path, package: str) -> tuple[int, ...] | None:
    for version_file in prefix.rglob(f"{package}ConfigVersion.cmake"):
        for line in version_file.read_text(encoding="utf-8").splitlines():
            if line.startswith('set(PACKAGE_VERSION "'):
                return tuple(int(x) for x in line.split('"')[1].split("."))
    return None


def require_version(prefix: Path, package: str, required: tuple[int, ...], how_to_fix: str) -> Path:
    version = installed_version(prefix, package)
    if version is None or version[0] != required[0] or version[:len(required)] < required:
        found = ".".join(map(str, version)) if version else "nothing"
        raise SystemExit(f"error: {package} {'.'.join(map(str, required))} or a later 0.x is needed in {prefix} "
                         f"(found {found}). {how_to_fix}")
    return prefix


def _git(repo: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True, check=True).stdout.strip()


def committed_source(name: str) -> tuple[Path, str]:
    """Exports the HEAD commit of a checkout into build/deps/src/ (read-only for the checkout)."""
    repo = source_dir(name)
    commit = _git(repo, "rev-parse", "HEAD")
    if _git(repo, "status", "--porcelain", "--untracked-files=no"):
        print(f"[CyOrbe] note: {name} has uncommitted changes; they are ignored, building commit {commit[:12]}")
    dest = ROOT / "build" / "deps" / "src" / f"{name}-{commit[:12]}"
    if not (dest / "CMakeLists.txt").exists():
        tmp = dest.parent / (dest.name + ".tmp")
        if tmp.exists():
            shutil.rmtree(tmp)
        tmp.mkdir(parents=True)
        archive = subprocess.run(["git", "-C", str(repo), "archive", "--format=tar", "HEAD"], capture_output=True, check=True).stdout
        with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
            tar.extractall(tmp, filter="data")
        if dest.exists():
            shutil.rmtree(dest)
        tmp.rename(dest)
    return dest, commit


def _cmake(args: list[str]) -> None:
    from build import run_cmd  # local import: build.py imports this module
    run_cmd(["cmake", *args])


VARIANTS = {
    # variant: (CMake build type, AddressSanitizer, shared CySokl and CySkalyr)
    "debug": ("Debug", False, False),
    "release": ("Release", False, False),
    "asan": ("RelWithDebInfo", True, False),
    "shared": ("Release", False, True),
}
# The trace preset (RelWithDebInfo, release CRT) links the release packages.
PRESET_VARIANT = {"debug": "debug", "release": "release", "asan": "asan", "shared": "shared", "trace": "release"}


def dependency_commits() -> dict[str, str]:
    """HEAD commit of each sibling checkout (what every variant is built from)."""
    return {name: _git(source_dir(name), "rev-parse", "HEAD") for name in DEPENDENCIES}


def _on_off(flag: bool) -> str:
    return "ON" if flag else "OFF"


def build_variant(variant: str) -> Path:
    """Builds (if needed) and returns the prefix holding CySokl + CySkalyr + CyKive for a variant."""
    if variant not in VARIANTS:
        raise ValueError(variant)
    config, asan, shared = VARIANTS[variant]
    sources = {name: committed_source(name) for name in DEPENDENCIES}
    variant_dir = ROOT / "build" / "deps" / f"{host_tag()}-{variant}"
    prefix = variant_dir / "prefix"
    stamp = variant_dir / "state.txt"
    state = "\n".join(f"{name} {commit}" for name, (_, commit) in sources.items()) + f"\n{MSVC_ASAN_DEFINES}"
    if (stamp.exists() and stamp.read_text(encoding="utf-8").strip() == state.strip()
            and all(installed_version(prefix, name) for name in DEPENDENCIES)):
        return prefix

    built = " + ".join(f"{name} {commit[:12]}" for name, (_, commit) in sources.items())
    print(f"[CyOrbe] building {built} ({variant}) into {variant_dir.relative_to(ROOT)}")
    for stale in [variant_dir / name.lower() for name in DEPENDENCIES] + [prefix]:
        if stale.exists():
            shutil.rmtree(stale)

    common = ["-G", "Ninja", f"-DCMAKE_BUILD_TYPE={config}", f"-DCMAKE_INSTALL_PREFIX={prefix.as_posix()}",
              f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}", "-DFETCHCONTENT_FULLY_DISCONNECTED=ON"]
    if asan and is_windows():
        common.append(f"-DCMAKE_CXX_FLAGS_INIT={MSVC_ASAN_DEFINES}")

    def build(name: str, options: list[str]) -> None:
        build_dir = variant_dir / name.lower()
        _cmake(["-S", str(sources[name][0]), "-B", str(build_dir), *common, *options])
        _cmake(["--build", str(build_dir)])
        _cmake(["--install", str(build_dir)])

    build("CySokl", ["-DCYSOKL_BUILD_TESTS=OFF", "-DCYSOKL_BUILD_EXAMPLES=OFF", "-DCYSOKL_BUILD_MEASUREMENTS=OFF",
                     "-DCYSOKL_INSTALL=ON", "-DCYSOKL_TRACE=OFF", f"-DCYSOKL_BUILD_SHARED={_on_off(shared)}",
                     f"-DCYSOKL_SANITIZE_ADDRESS={_on_off(asan)}"])
    build("CySkalyr", ["-DCYSKALYR_BUILD_TESTS=OFF", "-DCYSKALYR_BUILD_EXAMPLES=OFF",
                       "-DCYSKALYR_BUILD_MEASUREMENTS=OFF", "-DCYSKALYR_INSTALL=ON", "-DCYSKALYR_TRACE=OFF",
                       f"-DCYSKALYR_BUILD_SHARED={_on_off(shared)}", f"-DCYSKALYR_SANITIZE_ADDRESS={_on_off(asan)}"])
    # CyKive is a static library only, built with its CySkalyr adapter (the shared
    # cykive::TypeSchema of the cyskalyr:: types that CyOrbe::CyKive stores).
    build("CyKive", ["-DCYKIVE_BUILD_TESTS=OFF", "-DCYKIVE_BUILD_EXAMPLES=OFF", "-DCYKIVE_BUILD_MEASUREMENTS=OFF",
                     "-DCYKIVE_BUILD_CLI=OFF", "-DCYKIVE_TRACE=OFF", "-DCYKIVE_WITH_CYSKALYR=ON",
                     f"-DCYKIVE_SANITIZE_ADDRESS={_on_off(asan)}"])

    require_version(prefix, "CySokl", REQUIRED_CYSOKL, "The CySokl checkout is too old.")
    require_version(prefix, "CySkalyr", REQUIRED_CYSKALYR, "The CySkalyr checkout is too old.")
    require_version(prefix, "CyKive", REQUIRED_CYKIVE, "The CyKive checkout is too old.")
    stamp.write_text(state + "\n", encoding="utf-8")
    return prefix


def prefix_path(preset: str, cykive_prefix: str | None = None) -> list[Path]:
    """CMAKE_PREFIX_PATH entries for a CyOrbe preset (debug, release, asan, shared, trace).

    A CyKive prefix given explicitly comes first, so that it wins over the one built from ../CyKive."""
    if preset not in PRESET_VARIANT:
        raise SystemExit(f"error: unknown preset {preset}")
    paths = [build_variant(PRESET_VARIANT[preset])]
    if cykive_prefix:
        paths.insert(0, Path(cykive_prefix).resolve())
    return paths


def prefix_path_args(paths: list[Path]) -> list[str]:
    """Configuration arguments that make CMake use these prefixes, and nothing else.

    CMake keeps the directory of each package it found (<package>_DIR) in the cache of the build
    directory and looks there before CMAKE_PREFIX_PATH: a build directory configured once with another
    prefix kept linking that one. Seen on 2026-12-22: CySokl 0.4.0 of ../CySokl/build/install under the
    headers of 0.5.0. The three entries are forgotten at every configuration."""
    forget = [arg for name in DEPENDENCIES for arg in ("-U", f"{name}_DIR")]
    return [*forget, "-DCMAKE_PREFIX_PATH=" + ";".join(p.as_posix() for p in paths)]


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description="Print (building if needed) the CMAKE_PREFIX_PATH of a preset.")
    parser.add_argument("preset", choices=["debug", "release", "asan", "shared", "trace"])
    parser.add_argument("--cykive-prefix", default=None)
    print(";".join(p.as_posix() for p in prefix_path(**vars(parser.parse_args()))))
