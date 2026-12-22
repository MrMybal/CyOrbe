#!/usr/bin/env python3
"""Cross-platform build & install helper for CyOrbe."""

from __future__ import annotations

import argparse
import os
import platform
import shutil
import subprocess
import sys
from pathlib import Path

import deps

ROOT = Path(__file__).resolve().parent.parent


def find_vs_vcvars64() -> Path | None:
    if platform.system() != "Windows":
        return None
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / (
        r"Microsoft Visual Studio\Installer\vswhere.exe"
    )
    if vswhere.exists():
        out = subprocess.check_output(
            [str(vswhere), "-latest", "-products", "*", "-property", "installationPath"],
            text=True,
        ).strip()
        if out:
            candidate = Path(out) / r"VC\Auxiliary\Build\vcvars64.bat"
            if candidate.exists():
                return candidate
    return None


def run_cmd(cmd: list[str], cwd: Path = ROOT) -> None:
    if platform.system() == "Windows" and shutil.which("cmake") is None:
        vcvars = find_vs_vcvars64()
        if vcvars is None:
            raise RuntimeError("cmake not found in PATH and Visual Studio vcvars64.bat not located.")
        cmdline = subprocess.list2cmdline(cmd)
        full = f'call "{vcvars}" >nul && {cmdline}'
        print(f"[CyOrbe] > {cmdline}")
        subprocess.run(full, cwd=cwd, shell=True, check=True)
    else:
        print(f"[CyOrbe] > {' '.join(cmd)}")
        subprocess.run(cmd, cwd=cwd, check=True)


def main() -> int:
    parser = argparse.ArgumentParser(description="Configure, build, and optionally install CyOrbe.")
    parser.add_argument(
        "--preset",
        choices=["debug", "release", "asan", "shared", "trace"],
        default="release",
        help="CMake preset to build (default: release; 'trace' enables CyInsightLib)",
    )
    parser.add_argument("--install", action="store_true",
                        help="Install after building (staged beside the prefix, checked, stale files removed)")
    parser.add_argument("--install-prefix", type=str, default=None, help="Custom install prefix")
    parser.add_argument("--cykive-prefix", type=str, default=None, help="CyKive install prefix to use instead of the one built from ../CyKive")
    args = parser.parse_args()

    # CySokl + CySkalyr + CyKive built from the latest commit of each checkout (build/deps/).
    cfg_cmd = ["cmake", "--preset", args.preset, *deps.prefix_path_args(deps.prefix_path(args.preset, args.cykive_prefix)),
               "-DCYORBE_ENABLE_CYKIVE=ON"]
    run_cmd(cfg_cmd)
    run_cmd(["cmake", "--build", "--preset", args.preset])

    if args.install:
        import install_prefix  # local import: install_prefix.py imports this module

        build_dir = ROOT / "build" / args.preset
        if args.install_prefix:
            prefix = Path(args.install_prefix)
        else:
            cache = (build_dir / "CMakeCache.txt").read_text(encoding="utf-8")
            prefix = Path(next(line.split("=", 1)[1] for line in cache.splitlines()
                               if line.startswith("CMAKE_INSTALL_PREFIX:")))
        # Installed beside the prefix, checked, then swapped in file by file (stale files removed).
        install_prefix.install(build_dir, prefix)

    return 0


if __name__ == "__main__":
    sys.exit(main())
