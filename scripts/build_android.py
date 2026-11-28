#!/usr/bin/env python3
"""Android ARM64 cross-compilation driver for CyOrbe."""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

from build import ROOT, run_cmd


def main() -> int:
    parser = argparse.ArgumentParser(description="Build CyOrbe static libraries for Android arm64-v8a.")
    parser.add_argument("--ndk", type=str, default=os.environ.get("ANDROID_NDK_HOME"), help="Path to Android NDK")
    parser.add_argument("--build-type", default="Release", choices=["Debug", "Release", "RelWithDebInfo"])
    parser.add_argument("--api-level", default="android-26")
    args = parser.parse_args()

    if not args.ndk:
        print("Error: set ANDROID_NDK_HOME or pass --ndk <path>.", file=sys.stderr)
        return 1

    build_dir = ROOT / "build" / "android-arm64"
    install_dir = ROOT / "build" / "install" / "android-arm64"
    toolchain = ROOT / "cmake" / "toolchains" / "android-arm64.cmake"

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
    ])
    run_cmd(["cmake", "--build", str(build_dir)])
    run_cmd(["cmake", "--install", str(build_dir)])
    print(f"[CyOrbe] Android arm64-v8a build installed to {install_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
