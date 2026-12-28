"""Catalog coverage and the provenance of local recognition evidence."""

import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
CATALOG = ROOT / "web/static/spells.json"
REFERENCES = ROOT / "c6/src/generated/GestureData.h"
SAMPLE_PATHS = ROOT / "c6/src/generated/SamplePaths.h"
# Preserve the original firmware spelling on the wire.
ALIASES = {"The Streching Jinx": "The Stretching Jinx"}

# Prior Studio observations, supplied with the task. No replay trace is available.
OBSERVED_BASELINE = {"Protego", "Lumos"}


def canonical(name):
    return ALIASES.get(name, name)


def template_names():
    return {canonical(name) for name in re.findall(r'\{"([^"]+)", k\w+Segments,', REFERENCES.read_text(encoding="utf-8"))}


def coverage_report(records=()):
    segment_templates = template_names()
    sample_templates = set()
    if SAMPLE_PATHS.is_file():
        sample_templates = set(re.findall(r'^    \{"([^"]+)",', SAMPLE_PATHS.read_text(encoding="utf-8"), re.MULTILINE))
    rows = []
    for spell in json.loads(CATALOG.read_text(encoding="utf-8")):
        name = spell["name"]
        hardware = [cast for cast in records if cast["origin"] == "hardware" and cast["label"] == name]
        full = [cast for cast in hardware if cast["resolution"] == "full"]
        baseline_matches = sum(cast["matcher"] == "baseline" and canonical(cast["reported_match"]) == name
                               for cast in full)
        candidate_matches = sum(cast["matcher"] in {"path-v1", "path-v2"} and canonical(cast["reported_match"]) == name
                                for cast in full)
        native_reports = sum(any(report.casefold() == name.casefold() for report in cast["native_reports"])
                             for cast in hardware)
        if name in OBSERVED_BASELINE or baseline_matches:
            status = "Baseline match observed"
        elif candidate_matches:
            status = "Experimental match observed"
        elif name in segment_templates or name in sample_templates:
            status = "Template available, hardware unvalidated"
        elif spell["image"]:
            status = "Needs labeled wand samples"
        else:
            status = "Needs verified gesture reference or labeled wand samples"
        rows.append({
            "name": name,
            "status": status,
            "built_in_reference": spell["kind"] == "builtin",
            "native_reports_in_captures": native_reports,
            "has_illustration": bool(spell["image"]),
            "segment_template": name in segment_templates,
            "optional_sample_template": name in sample_templates,
            "prior_baseline_observation": name in OBSERVED_BASELINE,
            "full_hardware_captures": len(full),
            "captured_baseline_matches": baseline_matches,
            "captured_experimental_matches": candidate_matches,
        })
    return {"total": len(rows), "spells": rows}
