"""Tempo diagnostics for the quiet candle fixture. Thresholds are artistic controls."""

import math
from statistics import median

TICKS_PER_SECOND = 120


def percentile95(data):
    return sorted(data)[math.ceil(len(data) * 0.95) - 1]


def reversals(values, threshold):
    # Require an excursion before declaring that a small wobble has reversed.
    count, direction, extreme = 0, 0, values[0]
    for current in values[1:]:
        delta = current - extreme
        if direction and direction * delta > 0:
            extreme = current
        elif abs(delta) >= threshold:
            count += int(direction != 0)
            direction = 1 if delta > 0 else -1
            extreme = current
    return count


def measure(samples):
    def missing(reason):
        return {"verdict": "inconclusive", "reason": reason}

    if len(samples) < 32:
        return missing("Too few submitted observations")
    for row in samples:
        values = [row[k] for k in ("seconds", "tick", "sequence", "size", "brightness")] + list(row["tip"])
        if len(values) != 8 or any(x is None or not math.isfinite(x) for x in values):
            return missing("Missing candle telemetry")
    if any(a["sequence"] != b["sequence"] or a["tick"] > b["tick"] or a["seconds"] >= b["seconds"]
           for a, b in zip(samples, samples[1:])):
        return missing("Emitter restarted or samples arrived out of order")
    wall = samples[-1]["seconds"] - samples[0]["seconds"]
    ticks = samples[-1]["tick"] - samples[0]["tick"]
    if wall < 3:
        return missing("Short observation window")
    if not ticks:
        return {"verdict": "review", "clock_ratio": 0, "issues": ["clock_stopped"]}
    duration = ticks / TICKS_PER_SECOND
    ratio = duration / wall
    if duration < 2 or percentile95([b["tick"] - a["tick"] for a, b in zip(samples, samples[1:])]) > 15:
        return {**missing("Insufficient tick coverage to resolve flicker"), "clock_ratio": ratio}
    height = median(row["tip"][1] for row in samples)
    light = median(row["brightness"] for row in samples)
    width = median(row["size"] for row in samples)
    if min(height, light, width) <= 0:
        return missing("Expected an upright, lit candle")
    speeds, changes, widths = [], [], []
    # Compare over at least 50 ms of simulation time to suppress individual birth noise.
    j = 0
    for i, current in enumerate(samples):
        while j + 1 < i and current["tick"] - samples[j + 1]["tick"] >= 6:
            j += 1
        previous = samples[j]
        elapsed = (current["tick"] - previous["tick"]) / TICKS_PER_SECOND
        if not 0.05 <= elapsed <= 0.15:
            continue
        speeds.append(math.dist(previous["tip"], current["tip"]) / (height * elapsed))
        changes.append(abs(previous["brightness"] - current["brightness"]) / (light * elapsed))
        widths.append(abs(previous["size"] - current["size"]) / (width * elapsed))
    if len(speeds) < 24:
        return missing("Too few intervals between 50 and 150 ms")
    turns = max(reversals([s["tip"][i] for s in samples], 0.025 * height) for i in (0, 2))
    speed, brightness, width_speed = map(percentile95, (speeds, changes, widths))
    issues = []
    if ratio < 0.8 or ratio > 1.1:
        issues.append("clock_drift")
    if speed > 1.3 or turns / duration > 3.0:
        issues.append("fast_tip")
    if brightness > 0.6 or width_speed > 0.85:
        issues.append("rapid_flicker")
    if speed < 0.06 and brightness < 0.03 and width_speed < 0.03:
        issues.append("still_flame")
    return {"verdict": "review" if issues else "checks_met", "issues": issues,
            "simulation_seconds": duration, "wall_seconds": wall, "clock_ratio": ratio,
            "tip_heights_per_second_p95": speed, "lateral_reversals_per_second": turns / duration,
            "relative_brightness_rate_p95": brightness, "relative_width_rate_p95": width_speed}
