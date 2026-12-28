#!/usr/bin/env python3
"""Capture labeled casts, replay the firmware matchers, and report spell coverage."""

import argparse
from collections import Counter
from datetime import datetime, timezone
import json
import math
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
from tempfile import TemporaryDirectory
from uuid import uuid4

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "web"))
from gesture_coverage import CATALOG, REFERENCES, ROOT, SAMPLE_PATHS, canonical, coverage_report
from telemetry import parse_line

NEGATIVE = "no-gesture"
DEMO = "demo-curve"


def read_records(paths):
    seen = set()
    for path in paths:
        with path.open() as source:
            for number, line in enumerate(source, 1):
                if not line.strip():
                    continue
                try:
                    cast = json.loads(line)
                    if cast["schema"] != 1 or cast["origin"] != "hardware":
                        raise ValueError("expected a version 1 hardware capture")
                    points = cast["points"]
                    count = cast["sample_count"]
                    if (
                        not 0 <= count <= 1000
                        or cast["resolution"] not in {"full", "decimated"}
                        or cast["resolution"] == "full" and len(points) != count
                        or cast["split"] not in {"train", "test"}
                        or cast["label"] not in CATALOG_LABELS | {NEGATIVE}
                        or not cast["session"]
                        or any(len(point) != 2 or not all(math.isfinite(v) for v in point) for point in points)
                    ):
                        raise ValueError("invalid capture metadata or points")
                    for field in ("matcher", "reported_match", "native_reports"):
                        cast[field]
                    if cast["id"] not in seen:
                        seen.add(cast["id"])
                        yield cast
                except (KeyError, TypeError, ValueError) as error:
                    raise ValueError(f"{path}:{number}: {error}") from error


CATALOG_LABELS = {spell["name"] for spell in json.loads(CATALOG.read_text())}


def casts(lines, label, session, split):
    active = None
    for line in lines:
        event = parse_line(line)
        if event is None:
            continue
        kind, value = event
        if kind == "start":
            active = dict(schema=1, id=uuid4().hex, origin="hardware", label=label,
                          session=session, split=split, matcher=value, reported_match=None,
                          reported_score=None, native_reports=[], points=[])
            indexed, sequential, mixed = False, True, False
        elif active is not None:
            points = active["points"]
            if kind == "invalid" or (kind == "status" and value == "scanning"):
                print("Skipped an interrupted or invalid cast.", file=sys.stderr)
                active = None
            elif kind == "sample":
                mixed |= not indexed and bool(points)
                indexed = True
                sequential &= value[0] == len(points)
                if sequential and not mixed:
                    points.append(value[1:])
            elif kind == "point":
                mixed |= indexed
                if not indexed and len(points) < 1000:
                    points.append(value)
            elif (active["matcher"], kind) in {
                ("baseline", "match"), ("path-v1", "candidate"), ("path-v2", "candidate")
            }:
                active["reported_match"], active["reported_score"] = value
            elif kind == "native":
                active["native_reports"].append(value)
            elif kind == "end":
                if mixed or (indexed and (not sequential or len(points) != value)):
                    print("Skipped a cast with missing or mixed point telemetry.", file=sys.stderr)
                elif points or value == 0:
                    active.update(sample_count=value, resolution="full" if indexed or value == 0 else "decimated",
                                  recorded_at=datetime.now(timezone.utc).isoformat(timespec="seconds"))
                    yield active
                active = None


def capture(args):
    # Opening a serial port is specific to this command. No Studio server or webhook runs here.
    if args.port:
        import serial

        def serial_lines(board):
            while True:
                line = board.read_until(b"\n", 512)
                if line.endswith(b"\n"):
                    yield line.decode("utf-8", errors="replace")

        if not stat.S_ISCHR(args.port.stat().st_mode):
            raise ValueError("--port must identify a serial device")
        board = serial.Serial(baudrate=115200, timeout=0.5, exclusive=True)
        board.port, board.dtr, board.rts = str(args.port), False, False
        with board:
            print(f"Ready for {args.count} casts labeled {args.label!r}.", file=sys.stderr)
            save_casts(args, serial_lines(board), require_full=True)
    else:
        source = args.log.open() if args.log else sys.stdin
        try:
            save_casts(args, source)
        finally:
            if args.log:
                source.close()


def save_casts(args, lines, require_full=False):
    saved = 0
    for cast in casts(lines, args.label, args.session, args.split):
        if require_full and cast["resolution"] != "full":
            raise ValueError("The device is streaming decimated points. Use the gesture lab firmware.")
        with os.fdopen(os.open(args.output, os.O_CREAT | os.O_APPEND | os.O_WRONLY, 0o600), "a") as out:
            out.write(json.dumps(cast, separators=(",", ":")) + "\n")
        saved += 1
        print(f"{saved}: {cast['label']} · {cast['resolution']} · {cast['sample_count']} points · "
              f"C6 reported {cast['reported_match'] or 'no match'}", file=sys.stderr)
        if saved >= args.count:
            break
    if saved < args.count:
        raise ValueError(f"Input ended after {saved} of {args.count} requested casts")


def host_replay(operation, records, sample_header=None):
    with TemporaryDirectory(prefix="wand-replay-") as directory:
        directory = Path(directory)
        binary = directory / "gesture_replay"
        flags = []
        if sample_header:
            generated = directory / "generated"
            generated.mkdir()
            shutil.copyfile(sample_header, generated / "SamplePaths.h")
            version = sample_path_version(sample_header)
            flags = ["-DWAND_SAMPLE_TEMPLATES", f"-DWAND_SAMPLE_PATH_VERSION={version}", "-I", str(directory)]
        subprocess.run([
            os.environ.get("CXX", "g++"), "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
            *flags, "-I", str(ROOT / "c6/src"), str(ROOT / "tools/gesture_replay.cpp"),
            str(ROOT / "c6/src/GestureMatcher.cpp"), "-o", str(binary),
        ], check=True)
        commands = []
        for cast in records:
            points = cast["points"]
            commands.append(f"{operation} {len(points)} " + " ".join(f"{x} {y}" for x, y in points))
        return subprocess.run([binary], input="\n".join(commands), text=True,
                              capture_output=True, check=True).stdout.splitlines()


def write_templates(output, records, version=2):
    # Keep example paths in flash. Limit the bank to three prototypes per catalog spell.
    counts = Counter(cast["label"] for cast in records)
    if not counts or max(counts.values()) > 3:
        raise ValueError("Supply one to three usable training casts per spell")
    descriptions = host_replay("describe-motion" if version == 2 else "describe", records)
    sessions = sorted({cast["session"] for cast in records})
    lines = ["// Generated by gesture_lab.py. Do not edit.",
             "// Training sessions: " + json.dumps(sessions),
             '#pragma once', '#include "GestureMatcher.h"',
             f"static constexpr int kSamplePathVersion = {version};",
             "static constexpr gesture::PathReference kSamplePaths[] = {"]
    for cast, line in zip(records, descriptions, strict=True):
        coordinates = line.split()
        if not coordinates:
            raise ValueError(f"Training cast {cast['id']} is too short or has too little motion")
        points = ", ".join(f"{{{float(x):.9e}f, {float(y):.9e}f}}"
                           for x, y in zip(coordinates[::2], coordinates[1::2], strict=True))
        lines.append(f"    {{{json.dumps(cast['label'])}, {{{{{points}}}}}}},")
    output.write_text("\n".join(lines + ["};", ""]))


def sample_path_version(header):
    version = re.search(r"\bkSamplePathVersion = (\d+);", header.read_text())
    if not version:
        return 1
    if version[1] not in {"1", "2"}:
        raise ValueError("Unsupported sample path version")
    return int(version[1])


def training_sessions(header):
    for line in header.read_text().splitlines():
        if line.startswith("// Training sessions: "):
            return set(json.loads(line.removeprefix("// Training sessions: ")))
    raise ValueError("Sample header has no training session provenance")


def make_templates(args):
    records = list(read_records(args.captures))
    test_sessions = {cast["session"] for cast in records if cast["split"] == "test"}
    training = [cast for cast in records if cast["split"] == "train" and cast["resolution"] == "full"
                and cast["label"] != NEGATIVE]
    if {cast["session"] for cast in training} & test_sessions:
        raise ValueError("Use separate session IDs for training and test casts")
    write_templates(args.output, training, args.path_version)
    print(f"Wrote {len(training)} sample templates to {args.output}")


def metrics(records, results):
    summary = {}
    for index, name in ((0, "baseline"), (2, "path-v1"), (4, "path-v2")):
        counts = dict(correct=0, rejected_positive=0, wrong_spell=0, false_positive=0, rejected_negative=0)
        by_spell = {}
        for cast, result in zip(records, results, strict=True):
            label = canonical(cast["label"])
            actual = canonical(result.split("\t")[index]) or NEGATIVE
            if label == NEGATIVE:
                outcome = "false_positive" if actual != NEGATIVE else "rejected_negative"
            elif actual == label:
                outcome = "correct"
            else:
                outcome = "rejected_positive" if actual == NEGATIVE else "wrong_spell"
            counts[outcome] += 1
            by_spell.setdefault(label, Counter())[actual] += 1
        summary[name] = {**counts, "predictions_by_label": by_spell}
    return summary


def benchmark(args):
    if args.synthetic:
        from gesture_fixtures import demo_curve, synthetic_suite

        if args.captures or args.sample_header:
            raise ValueError("Run synthetic and hardware benchmarks separately")
        cases = synthetic_suite(REFERENCES, args.seed)
        report = {name: metrics(records, host_replay("match", records)) for name, records in cases.items()}
        with TemporaryDirectory(prefix="wand-curve-demo-") as directory:
            header = Path(directory) / "SamplePaths.h"
            training = [{"id": "demo-train", "session": "synthetic-demo-train", "label": DEMO,
                         "points": demo_curve(1.0, 0, 73)}]
            curves = [{"label": DEMO, "points": demo_curve(size, tilt, samples)} for size, tilt, samples in
                      [(0.48, -10, 25), (1.5, 8, 90), (0.8, 0, 46), (1.1, 12, 64)]]
            demo = curves + cases["synthetic negatives"]
            write_templates(header, training, version=1)
            results = metrics(demo, host_replay("match", demo, header))
            write_templates(header, training, version=2)
            results["path-v2"] = metrics(demo, host_replay("match", demo, header))["path-v2"]
            report["synthetic curve demo with one training prototype"] = results
    else:
        records = list(read_records(args.captures))
        test = [cast for cast in records if cast["resolution"] == "full" and cast["split"] == "test"]
        if not test:
            raise ValueError("No full-resolution hardware test captures")
        test_sessions = {cast["session"] for cast in test}
        train_sessions = {cast["session"] for cast in records if cast["split"] == "train"}
        if args.sample_header:
            train_sessions |= training_sessions(args.sample_header)
        if test_sessions & train_sessions:
            raise ValueError("Use separate session IDs for training and test casts")
        report = {"hardware held-out casts": metrics(test, host_replay("match", test, args.sample_header))}
    if args.json:
        print(json.dumps(report, indent=2))
        return
    for group, results in report.items():
        print(group)
        for matcher, counts in results.items():
            positives = counts["correct"] + counts["wrong_spell"] + counts["rejected_positive"]
            negatives = counts["false_positive"] + counts["rejected_negative"]
            print(f"  {matcher}: {counts['correct']}/{positives} correct, {counts['wrong_spell']} wrong spell, "
                  f"{counts['rejected_positive']} missed, {counts['false_positive']}/{negatives} false positives")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(required=True)
    record = commands.add_parser("capture", help="Record a batch with a label chosen before casting")
    source = record.add_mutually_exclusive_group()
    source.add_argument("--port", type=Path, help="Exclusive serial device, with Studio stopped")
    source.add_argument("--log", type=Path, help="Import one labeled batch from a text log (default: stdin)")
    record.add_argument("--label", required=True, choices=sorted(CATALOG_LABELS | {NEGATIVE}))
    record.add_argument("--session", required=True)
    record.add_argument("--split", choices=["train", "test"], required=True)
    record.add_argument("--count", type=int, required=True)
    record.add_argument("--output", type=Path, required=True)
    record.set_defaults(run=capture)

    replay = commands.add_parser("benchmark", help="Compare both C++ matchers without serial or network")
    replay.add_argument("captures", nargs="*", type=Path)
    replay.add_argument("--synthetic", action="store_true")
    replay.add_argument("--seed", type=int, default=2718, help="Variation seed for synthetic replay")
    replay.add_argument("--sample-header", type=Path)
    replay.add_argument("--json", action="store_true")
    replay.set_defaults(run=benchmark)

    templates = commands.add_parser("templates", help="Compile optional C6 templates from hardware training casts")
    templates.add_argument("captures", nargs="+", type=Path)
    templates.add_argument("--output", type=Path, default=SAMPLE_PATHS)
    templates.add_argument("--path-version", type=int, choices=[1, 2], default=2)
    templates.set_defaults(run=make_templates)

    coverage = commands.add_parser("coverage", help="Print JSON coverage for all 74 catalog entries")
    coverage.add_argument("captures", nargs="*", type=Path)
    coverage.set_defaults(run=lambda args: print(json.dumps(coverage_report(list(read_records(args.captures))), indent=2)))

    args = parser.parse_args()
    if hasattr(args, "count") and (args.count <= 0 or not args.session.strip()):
        parser.error("Supply a positive capture count and a session ID")
    try:
        args.run(args)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")
    except KeyboardInterrupt:
        parser.exit(130, "Stopped capture. Completed casts are saved.\n")


if __name__ == "__main__":
    main()
