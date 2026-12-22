#!/usr/bin/env python3
"""Full validation driver for CyOrbe (Debug + Release + ASan + Install + Measurements)."""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import deps
import install_prefix
from build import ROOT, run_cmd


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate CyOrbe across presets and run benchmarks.")
    parser.add_argument(
        "--presets",
        nargs="+",
        default=["debug", "release", "asan", "shared"],
        choices=["debug", "release", "asan", "shared", "trace"],
        help="Presets to build and test ('shared' links the shared CySkalyr and CySokl)",
    )
    parser.add_argument("--skip-benchmarks", action="store_true", help="Skip CyOrbeMeasurements run")
    parser.add_argument("--install-release", action="store_true",
                        help="Install the release package to build/install (staged, checked, stale files removed)")
    parser.add_argument("--cykive-prefix", type=str, default=None, help="CyKive install prefix to use instead of the one built from ../CyKive")
    args = parser.parse_args()

    for preset in args.presets:
        print(f"\n=== Validating preset: {preset} ===")
        # CySokl + CySkalyr + CyKive built from the latest commit of each checkout (build/deps/).
        paths = deps.prefix_path(preset, args.cykive_prefix)
        cfg_cmd = ["cmake", "--preset", preset, *deps.prefix_path_args(paths), "-DCYORBE_ENABLE_CYKIVE=ON"]
        run_cmd(cfg_cmd)
        run_cmd(["cmake", "--build", "--preset", preset])
        run_cmd(["ctest", "--preset", preset, "--output-on-failure"])

    if args.install_release and "release" in args.presets:
        # Installed beside build/install, checked, then swapped in file by file (stale files removed).
        install_prefix.install(ROOT / "build" / "release", ROOT / "build" / "install")

    if not args.skip_benchmarks and "release" in args.presets:
        exe_name = "CyOrbeMeasurements.exe" if sys.platform.startswith("win") else "CyOrbeMeasurements"
        bench_exe = ROOT / "build" / "release" / exe_name
        if bench_exe.exists():
            print("\n=== Running Core Measurements (Release) ===")
            run_cmd([str(bench_exe)])

    commits = deps.dependency_commits()
    print("\n[CyOrbe] Validated against " + ", ".join(f"{name} {commit[:12]}" for name, commit in commits.items()))
    print("[CyOrbe] Validation PASSED.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
