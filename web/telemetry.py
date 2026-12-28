"""Parse the ESP32-C6 serial protocol without opening a device."""

import math

START, SEPARATOR = "MCW", "\t"


def parse_line(line):
    parts = line.rstrip("\r\n").split(SEPARATOR)
    match parts:
        case [marker, "status", state] if marker == START and state in {"connected", "scanning"}:
            return ("status", state)
        case [marker, "start"] if marker == START:
            return ("start", "baseline")
        case [marker, "start", "path-v1" | "path-v2" as matcher] if marker == START:
            return ("start", matcher)
        case [marker, "invalid"] if marker == START:
            return ("invalid", None)
        case [marker, "sample", index, x, y] if marker == START and index.isascii() and index.isdecimal():
            try:
                sample = (int(index), float(x), float(y))
            except ValueError:
                return None
            if sample[0] < 1000 and all(math.isfinite(coordinate) for coordinate in sample[1:]):
                return ("sample", sample)
        case [marker, "point", x, y] if marker == START:
            try:
                point = (float(x), float(y))
            except ValueError:
                return None
            if all(math.isfinite(coordinate) for coordinate in point):
                return ("point", point)
        case [marker, "grip" | "end" as kind, value] if marker == START and value.isascii() and value.isdecimal():
            number = int(value)
            if number <= (15 if kind == "grip" else 1000):
                return (kind, number)
        case [marker, "match" | "candidate" as kind, spell, score] if marker == START and spell and score.isascii() and score.isdecimal():
            return (kind, (spell, int(score)))
        case [marker, "native", spell] if marker == START and spell.strip():
            return ("native", spell.strip())
    return None
