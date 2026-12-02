#!/usr/bin/env python3
"""CySkalyr and CySokl packages for each CyOrbe configuration.

CyOrbe links CySkalyr (maths), which brings CySokl (foundation). Both are installed as Release
packages in their own checkouts (`<repo>/build/install`, `install-shared`, `install-linux`...).
Two configurations cannot use those packages:

- MSVC Debug: the debug CRT (/MDd) cannot link a Release (/MD) static library;
- AddressSanitizer: wants an instrumented CySokl and CySkalyr.

For those, both libraries are built from the sibling checkouts (../CySokl, ../CySkalyr, or
CYSOKL_SOURCE_DIR / CYSKALYR_SOURCE_DIR) OUT OF THEIR TREES, into build/deps/<host>-<variant>/ of
this repository. Nothing is ever written inside the CySokl or CySkalyr checkouts. The sources are
those of the COMMITTED HEAD of each checkout (exported with `git archive`), never uncommitted work in
progress: the variants match the installed packages, which are built from commits. A variant is
rebuilt only when the HEAD commit of either checkout changes.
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

REQUIRED_CYSKALYR = (0, 6)
REQUIRED_CYSOKL = (0, 2)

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


def require_version(prefix: Path, package: str, required: tuple[int, int], how_to_fix: str) -> Path:
    version = installed_version(prefix, package)
    if version is None or version[0] != required[0] or version[:2] < required:
        found = ".".join(map(str, version)) if version else "nothing"
        raise SystemExit(f"error: {package} {required[0]}.{required[1]} or a later 0.x is needed in {prefix} "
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


def build_variant(variant: str) -> Path:
    """Builds (if needed) and returns the prefix holding CySokl + CySkalyr for 'debug' or 'asan'."""
    if variant not in ("debug", "asan"):
        raise ValueError(variant)
    (cysokl_src, cysokl_commit), (cyskalyr_src, cyskalyr_commit) = committed_source("CySokl"), committed_source("CySkalyr")
    variant_dir = ROOT / "build" / "deps" / f"{host_tag()}-{variant}"
    prefix = variant_dir / "prefix"
    stamp = variant_dir / "state.txt"
    state = f"CySokl {cysokl_commit}\nCySkalyr {cyskalyr_commit}\n{MSVC_ASAN_DEFINES}"
    if (stamp.exists() and stamp.read_text(encoding="utf-8").strip() == state.strip()
            and installed_version(prefix, "CySkalyr") and installed_version(prefix, "CySokl")):
        return prefix

    print(f"[CyOrbe] building CySokl {cysokl_commit[:12]} + CySkalyr {cyskalyr_commit[:12]} ({variant}) into {variant_dir.relative_to(ROOT)}")
    for stale in (variant_dir / "cysokl", variant_dir / "cyskalyr", prefix):
        if stale.exists():
            shutil.rmtree(stale)

    config = "Debug" if variant == "debug" else "RelWithDebInfo"
    asan = variant == "asan"
    common = ["-G", "Ninja", f"-DCMAKE_BUILD_TYPE={config}", f"-DCMAKE_INSTALL_PREFIX={prefix.as_posix()}"]
    if asan and is_windows():
        common.append(f"-DCMAKE_CXX_FLAGS_INIT={MSVC_ASAN_DEFINES}")

    _cmake(["-S", str(cysokl_src), "-B", str(variant_dir / "cysokl"), *common,
            "-DCYSOKL_BUILD_TESTS=OFF", "-DCYSOKL_BUILD_EXAMPLES=OFF", "-DCYSOKL_BUILD_MEASUREMENTS=OFF",
            "-DCYSOKL_INSTALL=ON", "-DCYSOKL_BUILD_SHARED=OFF", f"-DCYSOKL_SANITIZE_ADDRESS={'ON' if asan else 'OFF'}"])
    _cmake(["--build", str(variant_dir / "cysokl")])
    _cmake(["--install", str(variant_dir / "cysokl")])

    _cmake(["-S", str(cyskalyr_src), "-B", str(variant_dir / "cyskalyr"), *common,
            f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}",
            "-DCYSKALYR_BUILD_TESTS=OFF", "-DCYSKALYR_BUILD_EXAMPLES=OFF", "-DCYSKALYR_BUILD_MEASUREMENTS=OFF",
            "-DCYSKALYR_INSTALL=ON", "-DCYSKALYR_BUILD_SHARED=OFF",
            f"-DCYSKALYR_SANITIZE_ADDRESS={'ON' if asan else 'OFF'}"])
    _cmake(["--build", str(variant_dir / "cyskalyr")])
    _cmake(["--install", str(variant_dir / "cyskalyr")])

    require_version(prefix, "CySokl", REQUIRED_CYSOKL, "The CySokl checkout is too old.")
    require_version(prefix, "CySkalyr", REQUIRED_CYSKALYR, "The CySkalyr checkout is too old.")
    stamp.write_text(state + "\n", encoding="utf-8")
    return prefix


def preinstalled(package: str, shared: bool) -> Path:
    suffix = "" if is_windows() else f"-{host_tag()}"
    prefix = source_dir(package) / "build" / f"install{suffix}{'-shared' if shared else ''}"
    required = REQUIRED_CYSKALYR if package == "CySkalyr" else REQUIRED_CYSOKL
    flag = " --shared" if shared else ""
    return require_version(prefix, package, required,
                           f"Run 'python scripts/build.py{flag} --install-prefix {prefix.relative_to(prefix.parents[1]).as_posix()}' "
                           f"in {prefix.parents[1]}.")


def prefix_path(preset: str, cykive_prefix: str | None = None) -> list[Path]:
    """CMAKE_PREFIX_PATH entries for a CyOrbe preset (debug, release, asan, shared, trace)."""
    if preset in ("debug", "asan"):
        paths = [build_variant(preset)]
    elif preset in ("release", "shared", "trace"):
        shared = preset == "shared"
        paths = [preinstalled("CySkalyr", shared), preinstalled("CySokl", shared)]
    else:
        raise SystemExit(f"error: unknown preset {preset}")
    if cykive_prefix:
        paths.append(Path(cykive_prefix).resolve())
    return paths


def prefix_path_arg(paths: list[Path]) -> str:
    return "-DCMAKE_PREFIX_PATH=" + ";".join(p.as_posix() for p in paths)


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description="Print (building if needed) the CMAKE_PREFIX_PATH of a preset.")
    parser.add_argument("preset", choices=["debug", "release", "asan", "shared", "trace"])
    parser.add_argument("--cykive-prefix", default=None)
    print(";".join(p.as_posix() for p in prefix_path(**vars(parser.parse_args()))))
