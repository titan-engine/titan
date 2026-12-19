"""Build and measure both headless simulations; write one JSON report to stdout."""

import argparse
import json
import math
import platform
import statistics
import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
GAMES = ("drift", "dungeon")
METRIC = "median_ns_per_step"


def revision():
    try:
        return subprocess.check_output(
            ["git", "describe", "--always", "--dirty", "--exclude=*"],
            cwd=ROOT, text=True, stderr=subprocess.DEVNULL).strip()
    except (OSError, subprocess.CalledProcessError):
        return None  # Source archive without Git metadata.


def measure():
    subprocess.run(["ninja", "benchmark"], cwd=ROOT, stdout=sys.stderr, check=True)
    config = json.loads(subprocess.check_output([ROOT / "build/static/benchmark"]))
    samples = config.pop("elapsed_ns")
    config.update(system=platform.system(), machine=platform.machine())
    steps = config["steps_per_episode"] * config["episodes_per_trial"]
    results = {}
    for game in GAMES:
        times = samples[game]
        if len(times) != config["trials"] or min(times) <= 0:
            raise ValueError(f"invalid timing samples for {game}")
        results[game] = {
            "elapsed_ns": times,
            "min_ns_per_step": min(times) / steps,
            METRIC: statistics.median(times) / steps,
            "max_ns_per_step": max(times) / steps,
        }
    return {"schema": 1, "revision": revision(), "config": config, "results": results}


def compare(report, baseline, limit):
    if not isinstance(baseline, dict) or baseline.get("schema") != report["schema"]:
        raise ValueError("unsupported benchmark baseline schema")
    previous = baseline.get("config")
    current = report["config"]
    if not isinstance(previous, dict) or previous.keys() != current.keys():
        raise ValueError("invalid baseline configuration")
    differences = [key for key in current if previous[key] != current[key]]
    if differences:
        raise ValueError(f"baseline differs in: {', '.join(differences)}; collect a matching baseline")

    changes = {}
    for game in GAMES:
        try:
            old = baseline["results"][game][METRIC]
            new = report["results"][game][METRIC]
            if type(old) not in (int, float) or not math.isfinite(old) or old <= 0:
                raise ValueError
            delta = (new - old) / old * 100
            if not math.isfinite(delta):
                raise ValueError
        except (KeyError, TypeError, ValueError, OverflowError):
            raise ValueError(f"invalid baseline {METRIC} for {game}") from None
        changes[game] = {"baseline_ns_per_step": old, "change_pct": delta}
    report["comparison"] = {"baseline_revision": baseline.get("revision"), "games": changes,
                            "fail_above_pct": limit}
    return limit is not None and any(row["change_pct"] > limit for row in changes.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, help="compare median step times with a prior JSON report")
    parser.add_argument("--fail-above", type=float, metavar="PCT",
                        help="exit 1 for a slowdown above PCT in either game (default: report only)")
    args = parser.parse_args()
    if args.fail_above is not None:
        if not args.baseline or not math.isfinite(args.fail_above) or args.fail_above < 0:
            parser.error("--fail-above requires --baseline and a finite nonnegative percentage")
    try:
        if args.baseline:
            baseline = json.loads(args.baseline.read_text())
        report = measure()
        failed = args.baseline is not None and compare(report, baseline, args.fail_above)
        print(json.dumps(report, indent=2, allow_nan=False))
        return 1 if failed else 0
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    sys.exit(main())
