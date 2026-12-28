"""Regression tests for capture integrity and the live webhook boundary."""

from functools import partial
from http.server import ThreadingHTTPServer
import json
from threading import Event, Thread
import unittest
from urllib.request import urlopen

from gesture_lab import casts, coverage_report, write_templates, host_replay
from gesture_fixtures import demo_curve, stroke
from server import Handler, StudioState
from telemetry import parse_line
from pathlib import Path
from tempfile import TemporaryDirectory


class GestureLabTests(unittest.TestCase):
    def capture(self, lines):
        return list(casts(lines, "Protego", "test-session", "test"))

    def test_full_trace_preserves_label_and_report_sources(self):
        rows = self.capture([
            "MCW\tstart\tpath-v1", "MCW\tsample\t0\t0\t0", "MCW\tsample\t1\t0\t-1",
            "MCW\tcandidate\tLumos\t960", "MCW\tnative\tProtego", "MCW\tend\t2",
        ])
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["label"], "Protego")
        self.assertEqual(rows[0]["reported_match"], "Lumos")
        self.assertEqual(rows[0]["native_reports"], ["Protego"])
        self.assertEqual(rows[0]["points"], [(0, 0), (0, -1)])
        self.assertEqual(rows[0]["resolution"], "full")

    def test_incomplete_or_interrupted_samples_are_discarded(self):
        rows = self.capture([
            "MCW\tstart\tpath-v1", "MCW\tsample\t1\t0\t0", "MCW\tend\t2",
            "MCW\tstart\tpath-v1", "MCW\tsample\t0\t0\t0", "MCW\tinvalid", "MCW\tend\t1",
            "MCW\tstart\tpath-v1", "MCW\tsample\t0\t0\t0", "MCW\tstatus\tscanning", "MCW\tend\t1",
            "MCW\tstart\tpath-v1", "MCW\tsample\t0\t0\t0",
        ])
        self.assertEqual(rows, [])

    def test_legacy_trace_is_marked_decimated(self):
        rows = self.capture(["MCW\tstart", "MCW\tpoint\t0\t-1", "MCW\tend\t21"])
        self.assertEqual(rows[0]["resolution"], "decimated")

    def test_only_baseline_casts_complete_for_webhook(self):
        state = StudioState()
        for matcher in ("path-v1", "path-v2"):
            for line in [
                f"MCW\tstart\t{matcher}", "MCW\tnative\tProtego", "MCW\tmatch\tProtego\t2000",
                "MCW\tcandidate\tProtego\t990", "MCW\tend\t30",
            ]:
                self.assertIsNone(state.apply(*parse_line(line)))
            self.assertEqual(state.history[0]["source"], "C6 experimental matcher")
            self.assertEqual(state.history[1]["source"], "Wand firmware")
        self.assertIsNone(state.apply(*parse_line("MCW\tstart")))
        self.assertIsNone(state.apply(*parse_line("MCW\tmatch\tProtego\t2000")))
        self.assertEqual(state.apply(*parse_line("MCW\tend\t30")), "Protego")
        self.assertIsNone(state.apply(*parse_line("MCW\tend\t30")))

    def test_curve_template_round_trips_through_the_cpp_runner(self):
        records = [{"id": "curve", "session": "demo", "label": "Accio", "points": demo_curve(1, 0, 73)}]
        with TemporaryDirectory() as directory:
            header = Path(directory) / "SamplePaths.h"
            write_templates(header, records)
            held_out = [{"points": demo_curve(0.48, -10, 25)}]
            result = host_replay("match", held_out, header)[0].split("\t")
        self.assertEqual(result[0], "")
        self.assertEqual(result[4], "Accio")

    def test_motion_trims_slow_setup_and_rejects_an_off_axis_bow(self):
        setup = [(0.17 * i / 100, 0) for i in range(100)]
        straight_down = [(0.17, -i / 40) for i in range(41)]
        off_axis_bow = stroke([(270, 50), (245, 30), (220, 20)])
        protego, bow = (line.split("\t") for line in host_replay("match", [
            {"points": setup + straight_down}, {"points": off_axis_bow},
        ]))
        self.assertEqual(protego[2], "")
        self.assertEqual(protego[4], "Protego")
        self.assertEqual(bow[2], "Impedimenta")
        self.assertEqual(bow[4], "")

    def test_coverage_is_available_without_live_connections(self):
        handler = partial(Handler, state=StudioState(), stop=Event())
        with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
            thread = Thread(target=server.serve_forever)
            thread.start()
            try:
                with urlopen(f"http://127.0.0.1:{server.server_port}/coverage.json", timeout=3) as response:
                    report = json.load(response)
            finally:
                server.shutdown()
                thread.join()
        self.assertEqual(report, coverage_report())
        self.assertEqual(report["total"], 74)
        self.assertEqual(len(report["focus_spells"]), 14)
        self.assertEqual(sum(row["focus_spell"] for row in report["spells"]), 14)
        self.assertEqual(sum(row["focus_template"] for row in report["spells"]), 14)
        self.assertEqual(sum(row["segment_template"] for row in report["spells"]), 23)
        self.assertEqual(sum(row["prior_baseline_observation"] for row in report["spells"]), 2)
        self.assertEqual(sum(row["has_illustration"] for row in report["spells"]), 65)

    def test_focus_matcher_recognizes_all_14_spells_and_rejects_short_lift(self):
        from generate_focus_gestures import CURVED_FOCUS_SPELLS, FOCUS_SEGMENTS

        cases = []
        for name, segs in FOCUS_SEGMENTS:
            cases.append((name, stroke(segs)))
        for name, builder in CURVED_FOCUS_SPELLS:
            cases.append((name, builder()))
        short_lift = [(0.0, 0.28 * i / 20) for i in range(21)]
        cases.append(("", short_lift))

        results = host_replay("focus", [{"points": pts} for _, pts in cases])
        for (expected, _), line in zip(cases, results, strict=True):
            actual = line.split("\t")[0]
            self.assertEqual(actual, expected, f"Expected {expected!r}, got {actual!r}")


if __name__ == "__main__":
    unittest.main()
