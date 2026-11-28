#!/usr/bin/env python3
"""Full validation driver for CyOrbe (Debug + Release + ASan + Install + Measurements)."""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from build import ROOT, run_cmd


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate CyOrbe across presets and run benchmarks.")
    parser.add_argument(
        "--presets",
        nargs="+",
        default=["debug", "release", "asan"],
        choices=["debug", "release", "asan"],
        help="Presets to build and test",
    )
    parser.add_argument("--skip-benchmarks", action="store_true", help="Skip CyOrbeMeasurements run")
    parser.add_argument("--install-release", action="store_true", help="Install release package to build/install")
    parser.add_argument("--cykive-prefix", type=str, default=None, help="Path to CyKive install prefix")
    args = parser.parse_args()

    for preset in args.presets:
        print(f"\n=== Validating preset: {preset} ===")
        cfg_cmd = ["cmake", "--preset", preset]
        if args.cykive_prefix and preset != "debug":
            cfg_cmd.extend([
                f"-DCMAKE_PREFIX_PATH={Path(args.cykive_prefix).resolve()}",
                "-DCYORBE_ENABLE_CYKIVE=ON",
            ])
        elif preset == "debug":
            cfg_cmd.append("-DCYORBE_ENABLE_CYKIVE=OFF")
        run_cmd(cfg_cmd)
        run_cmd(["cmake", "--build", "--preset", preset])
        run_cmd(["ctest", "--preset", preset, "--output-on-failure"])

    if args.install_release and "release" in args.presets:
        install_prefix = ROOT / "build" / "install"
        run_cmd(["cmake", "--install", str(ROOT / "build" / "release"), "--prefix", str(install_prefix)])

    if not args.skip_benchmarks and "release" in args.presets:
        exe_name = "CyOrbeMeasurements.exe" if sys.platform.startswith("win") else "CyOrbeMeasurements"
        bench_exe = ROOT / "build" / "release" / exe_name
        if bench_exe.exists():
            print("\n=== Running Core Measurements (Release) ===")
            run_cmd([str(bench_exe)])

    print("\n[CyOrbe] Validation PASSED.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
