#!/usr/bin/env python3
"""Android ARM64 cross-compilation driver for CyOrbe."""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

import deps
import install_prefix
from build import ROOT, run_cmd


def package_dir(prefix: Path, package: str) -> Path:
    """<package>Config.cmake directory: the NDK toolchain restricts find_package to the sysroot."""
    config = next(prefix.rglob(f"{package}Config.cmake"), None)
    if config is None:
        raise SystemExit(f"error: no {package} package in {prefix}")
    return config.parent


def main() -> int:
    parser = argparse.ArgumentParser(description="Build CyOrbe static libraries for Android arm64-v8a.")
    parser.add_argument("--ndk", type=str, default=os.environ.get("ANDROID_NDK_HOME"), help="Path to Android NDK")
    parser.add_argument("--build-type", default="Release", choices=["Debug", "Release", "RelWithDebInfo"])
    parser.add_argument("--api-level", default="android-26")
    parser.add_argument("--cyskalyr-prefix", type=str, default=None,
                        help="CySkalyr Android package (default: ../CySkalyr/build/install-android-arm64-v8a)")
    parser.add_argument("--cysokl-prefix", type=str, default=None,
                        help="CySokl Android package (default: ../CySokl/build/install-android-arm64-v8a)")
    args = parser.parse_args()

    if not args.ndk:
        print("Error: set ANDROID_NDK_HOME or pass --ndk <path>.", file=sys.stderr)
        return 1

    build_dir = ROOT / "build" / "android-arm64"
    install_dir = ROOT / "build" / "install" / "android-arm64"
    toolchain = ROOT / "cmake" / "toolchains" / "android-arm64.cmake"

    hint = "Build it with the package's own scripts/build_android.py."
    cyskalyr = deps.require_version(
        Path(args.cyskalyr_prefix).resolve() if args.cyskalyr_prefix
        else deps.source_dir("CySkalyr") / "build" / "install-android-arm64-v8a",
        "CySkalyr", deps.REQUIRED_CYSKALYR, hint)
    cysokl = deps.require_version(
        Path(args.cysokl_prefix).resolve() if args.cysokl_prefix
        else deps.source_dir("CySokl") / "build" / "install-android-arm64-v8a",
        "CySokl", deps.REQUIRED_CYSOKL, hint)

    run_cmd([
        "cmake",
        "-S", str(ROOT),
        "-B", str(build_dir),
        "-G", "Ninja",
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain}",
        f"-DANDROID_NDK={args.ndk}",
        f"-DANDROID_PLATFORM={args.api_level}",
        f"-DCMAKE_BUILD_TYPE={args.build_type}",
        "-DCYORBE_BUILD_TESTS=OFF",
        "-DCYORBE_BUILD_EXAMPLES=OFF",
        "-DCYORBE_BUILD_MEASUREMENTS=OFF",
        f"-DCMAKE_INSTALL_PREFIX={install_dir}",
        f"-DCySkalyr_DIR={package_dir(cyskalyr, 'CySkalyr').as_posix()}",
        f"-DCySokl_DIR={package_dir(cysokl, 'CySokl').as_posix()}",
    ])
    run_cmd(["cmake", "--build", str(build_dir)])
    install_prefix.install(build_dir, install_dir)  # staged, checked, stale files removed
    print(f"[CyOrbe] Android arm64-v8a build installed to {install_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
