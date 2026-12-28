"""Deterministic synthetic geometry fixtures. These carry no hardware evidence."""

import math
import random
import re


def stroke(segments, samples=64, scale=1.0, tilt=0, noise=0, speed=1.0, rng=None):
    total = sum(length for _, length in segments)
    vertices = [(0.0, 0.0)]
    for heading, length in segments:
        angle = math.radians(heading + tilt)
        x, y = vertices[-1]
        vertices.append((x + scale * length / total * math.sin(angle),
                         y + scale * length / total * math.cos(angle)))
    # Include corners exactly while varying speed and sample density within each stroke.
    points = []
    for i, (_, length) in enumerate(segments):
        samples_in_segment = max(2, round(samples * length / total))
        x, y = vertices[i]
        end_x, end_y = vertices[i + 1]
        for step in range(samples_in_segment):
            t = (step / samples_in_segment) ** speed
            dx = rng.uniform(-noise, noise) * scale if rng else 0
            dy = rng.uniform(-noise, noise) * scale if rng else 0
            points.append((0.27 + x + t * (end_x - x) + dx, -0.16 + y + t * (end_y - y) + dy))
    points.append((0.27 + vertices[-1][0], -0.16 + vertices[-1][1]))
    return points


def demo_curve(scale, tilt, samples):
    rotation = math.radians(tilt)
    points = []
    for i in range(samples):
        t = i / (samples - 1)
        theta = 4.3 * t ** 1.3
        radius = 0.27 + 0.38 * t
        x, y = radius * math.cos(theta), radius * math.sin(theta)
        points.append((scale * (x * math.cos(rotation) - y * math.sin(rotation)),
                       scale * (x * math.sin(rotation) + y * math.cos(rotation))))
    return points


def synthetic_suite(header, seed):
    contents = header.read_text()
    arrays = {key: [(int(direction), int(length)) for direction, length in re.findall(r"{(\d+), (\d+)}", body)]
              for key, body in re.findall(r"k(\w+)Segments\[\] = {(.*?)};", contents, re.S)}
    references = [(name, arrays[key]) for name, key in re.findall(r'\{"([^"]+)", k(\w+)Segments,', contents)]
    exact, varied, straight, negatives = [], [], [], []
    rng = random.Random(seed)
    for name, segments in references:
        exact.append({"label": name, "points": stroke(segments)})
        for _ in range(12):
            changed = [(heading + rng.uniform(-9, 9), length * rng.uniform(0.76, 1.24))
                       for heading, length in segments]
            points = stroke(changed, samples=rng.randint(18, 130), scale=rng.uniform(0.35, 2.0),
                            tilt=rng.uniform(-14, 14), noise=rng.uniform(0.005, 0.02),
                            speed=rng.uniform(0.6, 2.4), rng=rng)
            varied.append({"label": name, "points": points})
    for bow in (0.07, 0.12, 0.16):
        for size in (0.55, 1.0, 1.7):
            straight.append({"label": "Protego", "points": [
                (size * bow * math.sin(math.pi * i / 59), -size * i / 59) for i in range(60)
            ]})
    for heading in range(0, 360, 15):
        negatives.append(stroke([(heading, 1)], scale=0.035))
        negatives.append(stroke([(heading, 2), (heading + 180, 1), (heading, 2)]))
        negatives.append(stroke([(heading, 1), (heading + 90, 1), (heading + 180, 1), (heading + 270, 1)]))
    for phase in range(0, 360, 30):
        negatives.append([(0.3 * math.sin(math.radians(phase) + i * math.tau / 59),
                           0.3 * math.cos(math.radians(phase) + i * math.tau / 59)) for i in range(60)])
    return {
        "synthetic exact templates": exact,
        "synthetic varied templates": varied,
        "synthetic bowed Protego": straight,
        "synthetic negatives": [{"label": "no-gesture", "points": points} for points in negatives],
    }
