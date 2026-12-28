#include "GestureMatcher.h"
#include "generated/FocusGestures.h"
#include "generated/GestureData.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gesture {
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr float kMinSpan = 0.15f;
constexpr float kMotionMinSpan = 0.22f;

float distance(Point a, Point b)
{
    return hypotf(b.x - a.x, b.y - a.y);
}

float lineDistance(Point point, Point a, Point b, float chord)
{
    if (chord == 0) {
        const float dx = point.x - a.x;
        const float dy = point.y - a.y;
        return sqrtf(dx * dx + dy * dy);
    }
    return fabsf((b.y - a.y) * point.x - (b.x - a.x) * point.y +
                 b.x * a.y - b.y * a.x) / chord;
}

int angleDifference(int a, int b)
{
    const int difference = abs(a - b);
    return std::min(difference, 360 - difference);
}

int direction(Point a, Point b)
{
    const int degrees = static_cast<int>(roundf(atan2f(b.x - a.x, b.y - a.y) * 180 / kPi));
    return (degrees + 360) % 360;
}

Match matchSegments(const int *directions, const float *lengths, int count, float total,
                    const GestureReference *references, int referenceCount)
{
    Match best;
    for (int r = 0; r < referenceCount; ++r) {
        const auto &reference = references[r];
        if (count != reference.segmentCount) continue;
        int score = 0;
        for (int i = 0; i < count; ++i) {
            const int angleError = angleDifference(directions[i], reference.segments[i].direction);
            const int lengthError = abs(static_cast<int>(roundf(lengths[i] / total * 1000)) -
                                        reference.segments[i].length);
            if (angleError > 20 || lengthError > 200) {
                score = -1;
                break;
            }
            score += (20 - angleError) * 100 + 200 - lengthError;
        }
        if (score >= 0 && (!best.name || score > best.score)) best = {reference.name, score};
    }
    return best;
}

Path resample(const Point *points, int count, float total)
{
    Path path{};
    int segment = 1;
    float preceding = 0;
    float length = distance(points[0], points[1]);
    for (int i = 1; i < kPathPoints; ++i) {
        const float target = total * i / (kPathPoints - 1);
        while (segment < count - 1 && preceding + length < target) {
            preceding += length;
            ++segment;
            length = distance(points[segment - 1], points[segment]);
        }
        const float fraction = length > 0 ? std::clamp((target - preceding) / length, 0.0f, 1.0f) : 0;
        const Point a = points[segment - 1];
        const Point b = points[segment];
        path.points[i] = {(a.x - points[0].x + fraction * (b.x - a.x)) / total,
                          (a.y - points[0].y + fraction * (b.y - a.y)) / total};
    }
    return path;
}

Path segmentPath(const GestureReference &reference)
{
    constexpr int maxSegments = [] {
        int maximum = 0;
        for (const auto &entry : kGestureReferences) maximum = std::max(maximum, int(entry.segmentCount));
        return maximum;
    }();
    Point vertices[maxSegments + 1] = {};
    float total = 0;
    for (int i = 0; i < reference.segmentCount; ++i) {
        const auto segment = reference.segments[i];
        const float radians = segment.direction * kPi / 180;
        vertices[i + 1] = {vertices[i].x + sinf(radians) * segment.length,
                           vertices[i].y + cosf(radians) * segment.length};
        total += segment.length;
    }
    return resample(vertices, reference.segmentCount + 1, total);
}

struct MotionRange {
    int start;
    int end;
};

MotionRange activeMotion(const float *x, const float *y, int count)
{
    const auto displacement = [&](int a, int b) {
        return hypotf(x[b] - x[a], y[b] - y[a]);
    };
    const int window = std::clamp(count / 24, 3, 12);
    float peak = 0;
    float length = 0;
    for (int i = 1; i < count; ++i) {
        length += displacement(i - 1, i);
        if (i >= window) peak = std::max(peak, displacement(i - window, i));
    }

    // Trim slow motion at the grip boundaries, while keeping substantial
    // movement even if it was drawn much more slowly than the main stroke.
    constexpr float kActivity = 0.30f;
    const float trimBudget = 0.15f * length;
    const float activity = kActivity * peak;
    float trimmed = 0;
    int start = 0;
    while (start + window < count && displacement(start, start + window) < activity) {
        const float step = displacement(start, start + 1);
        if (trimmed + step > trimBudget) break;
        trimmed += step;
        ++start;
    }
    trimmed = 0;
    int end = count - 1;
    while (end - window >= start && displacement(end - window, end) < activity) {
        const float step = displacement(end - 1, end);
        if (trimmed + step > trimBudget) break;
        trimmed += step;
        --end;
    }
    return end - start + 1 >= kMinPoints ? MotionRange{start, end} : MotionRange{0, count - 1};
}

float pathError(const Path &observed, const Path &reference)
{
    float dot = 0;
    float cross = 0;
    for (int i = 0; i < kPathPoints; ++i) {
        const auto a = observed.points[i];
        const auto b = reference.points[i];
        dot += a.x * b.x + a.y * b.y;
        cross += a.y * b.x - a.x * b.y;
    }

    // Keep direction meaningful. Nearby orientations may accommodate grip tilt.
    constexpr float kTilt = 12 * kPi / 180;
    const float angle = std::clamp(atan2f(cross, dot), -kTilt, kTilt);
    const float cosine = cosf(angle);
    const float sine = sinf(angle);
    float squaredError = 0;
    for (int i = 0; i < kPathPoints; ++i) {
        const auto a = observed.points[i];
        const auto b = reference.points[i];
        const float dx = a.x - (cosine * b.x - sine * b.y);
        const float dy = a.y - (sine * b.x + cosine * b.y);
        squaredError += dx * dx + dy * dy;
    }
    return sqrtf(squaredError / kPathPoints);
}
}

bool Matcher::load(const float *x, const float *y, int count)
{
    if (count < kMinPoints || count > kMaxPoints) return false;
    for (int i = 0; i < count; ++i) points[i] = {x[i], y[i]};
    return true;
}

int Matcher::simplify(int count, float epsilon, bool preserveReversals)
{
    std::fill_n(keep, count, false);
    keep[0] = keep[count - 1] = true;
    int start = 0;
    int size = 1;
    pending[0] = count - 1;
    while (size) {
        const int end = pending[size - 1];
        const Point a = points[start];
        const Point b = points[end];
        const float chord = sqrtf((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
        float farthest = epsilon;
        int split = -1;
        float furthestAlong = 0;
        for (int i = start + 1; i < end; ++i) {
            float delta = lineDistance(points[i], a, b, chord);
            if (preserveReversals && chord > 0) {
                const float along = ((points[i].x - a.x) * (b.x - a.x) +
                                     (points[i].y - a.y) * (b.y - a.y)) / chord;
                furthestAlong = std::max(furthestAlong, along);
                delta = std::max({delta, furthestAlong - along, along - chord});
            }
            if (delta > farthest) {
                farthest = delta;
                split = i;
            }
        }
        if (split >= 0) {
            keep[split] = true;
            pending[size++] = split;
        } else {
            start = end;
            --size;
        }
    }
    int retained = 0;
    for (int i = 0; i < count; ++i) {
        if (keep[i]) points[retained++] = points[i];
    }
    return retained;
}

Match Matcher::baseline(const float *x, const float *y, int count)
{
    return baselineFor(x, y, count, kGestureReferences, static_cast<int>(kGestureReferenceCount));
}

Match Matcher::baselineFor(const float *x, const float *y, int count,
                           const void *segmentRefs, int segmentRefCount)
{
    const auto *references = static_cast<const GestureReference *>(segmentRefs);
    if (!load(x, y, count)) return {};
    count = simplify(count, 0.1f);
    if (count > 11) return {};
    int directions[10];
    float lengths[10];
    float total = 0;
    float pathLength = 0;
    int segments = 0;
    for (int i = 1; i < count; ++i) {
        const float length = distance(points[i - 1], points[i]);
        pathLength += length;
        if (length < 1e-6f) continue;
        directions[segments] = direction(points[i - 1], points[i]);
        lengths[segments++] = length;
        total += length;
    }
    if (segments == 0) return {};
    Match exact = matchSegments(directions, lengths, segments, total, references, segmentRefCount);
    if (exact.name || segments <= 1) return exact;

    const float chord = distance(points[0], points[count - 1]);
    if (chord >= 0.35f && chord >= 0.96f * pathLength) {
        const int heading = direction(points[0], points[count - 1]);
        return matchSegments(&heading, &chord, 1, chord, references, segmentRefCount);
    }
    return {};
}

bool Matcher::describe(const float *x, const float *y, int count, Path &result)
{
    return describePath(x, y, count, kMinSpan, result);
}

bool Matcher::describePath(const float *x, const float *y, int count, float minSpan, Path &result,
                           float *spanOut)
{
    if (!load(x, y, count)) return false;
    Point lo = points[0], hi = points[0];
    for (int i = 1; i < count; ++i) {
        lo = {std::min(lo.x, x[i]), std::min(lo.y, y[i])};
        hi = {std::max(hi.x, x[i]), std::max(hi.y, y[i])};
    }
    const float span = distance(lo, hi);
    if (span < minSpan) return false;
    if (spanOut) *spanOut = span;

    count = simplify(count, 0.025f * span, true);
    float total = 0;
    for (int i = 1; i < count; ++i) total += distance(points[i - 1], points[i]);
    if (total < minSpan) return false;
    result = resample(points, count, total);
    return true;
}

Match Matcher::path(const float *x, const float *y, int count,
                    const PathReference *references, int referenceCount)
{
    Path observed;
    if (!describe(x, y, count, observed)) return {};

    return compare(observed, baseline(x, y, count),
                   kGestureReferences, static_cast<int>(kGestureReferenceCount),
                   nullptr, 0, references, referenceCount, false);
}

bool Matcher::describeMotion(const float *x, const float *y, int count, Path &result)
{
    if (count < kMinPoints || count > kMaxPoints) return false;
    const auto range = activeMotion(x, y, count);
    return describePath(x + range.start, y + range.start, range.end - range.start + 1, kMotionMinSpan, result);
}

Match Matcher::motion(const float *x, const float *y, int count,
                      const PathReference *references, int referenceCount)
{
    if (count < kMinPoints || count > kMaxPoints) return {};
    const auto range = activeMotion(x, y, count);
    const int retained = range.end - range.start + 1;
    x += range.start;
    y += range.start;
    Path observed;
    float span = 0;
    if (!describePath(x, y, retained, kMotionMinSpan, observed, &span)) return {};
    return compare(observed, baseline(x, y, retained),
                   kGestureReferences, static_cast<int>(kGestureReferenceCount),
                   nullptr, 0, references, referenceCount, true, span);
}

Match Matcher::focus(const float *x, const float *y, int count,
                     const PathReference *references, int referenceCount)
{
    if (count < kMinPoints || count > kMaxPoints) return {};
    const auto range = activeMotion(x, y, count);
    const int retained = range.end - range.start + 1;
    x += range.start;
    y += range.start;
    Path observed;
    float span = 0;
    if (!describePath(x, y, retained, kMotionMinSpan, observed, &span)) return {};
    const Match legacy = baselineFor(x, y, retained, kFocusSegmentReferences,
                                     static_cast<int>(kFocusSegmentReferenceCount));
    return compare(observed, legacy,
                   kFocusSegmentReferences, static_cast<int>(kFocusSegmentReferenceCount),
                   kFocusCurvedReferences, static_cast<int>(kFocusCurvedReferenceCount),
                   references, referenceCount, true, span);
}

Match Matcher::compare(const Path &observed, Match legacy,
                       const void *segmentRefs, int segmentRefCount,
                       const PathReference *extraPaths, int extraPathCount,
                       const PathReference *references, int referenceCount,
                       bool requireStraight, float span)
{
    const auto *segReferences = static_cast<const GestureReference *>(segmentRefs);
    constexpr float kMaxError = 0.082f;
    constexpr float kMinMargin = 0.018f;
    float best = INFINITY, runnerUp = INFINITY;
    const char *name = nullptr;
    const Point start = observed.points[0];
    const Point end = observed.points[kPathPoints - 1];
    const float reach = distance(start, end);
    const int heading = requireStraight ? direction(start, end) : 0;
    const auto compatibleReach = [&](const Path &prototype) {
        const float prototypeReach = distance(prototype.points[0], prototype.points[kPathPoints - 1]);
        // A closed loop should not match a template with visibly separated ends.
        return fabsf(reach - prototypeReach) <= 0.15f &&
               (reach >= 0.04f || prototypeReach <= 0.085f);
    };
    const auto consider = [&](const char *label, const Path &prototype) {
        if (!compatibleReach(prototype)) return;
        const float error = pathError(observed, prototype);
        if (name && std::strcmp(name, label) == 0) {
            best = std::min(best, error);
        } else if (error < best) {
            runnerUp = best;
            best = error;
            name = label;
        } else {
            runnerUp = std::min(runnerUp, error);
        }
    };

    for (int r = 0; r < segmentRefCount; ++r) {
        const auto &reference = segReferences[r];
        if (requireStraight && reference.segmentCount == 1) {
            if (span < 0.35f) continue;
            // Allow a bowed stroke when its chord is already well aligned.
            const bool aligned = angleDifference(heading, reference.segments[0].direction) <= 12;
            if (reach < (aligned ? 0.90f : 0.95f)) continue;
        }
        const char *label = std::strcmp(reference.name, "The Streching Jinx") == 0
                            ? "The Stretching Jinx" : reference.name;
        const Path prototype = segmentPath(reference);
        if (legacy.name == reference.name && compatibleReach(prototype)) {
            const float error = pathError(observed, prototype);
            if (error <= 0.12f) return {label, static_cast<int>(roundf(1000 * (1 - error)))};
        }
        consider(label, prototype);
    }
    for (int i = 0; i < extraPathCount; ++i) {
        consider(extraPaths[i].name, extraPaths[i].path);
    }
    for (int i = 0; i < referenceCount; ++i) {
        consider(references[i].name, references[i].path);
    }

    if (best > kMaxError || runnerUp - best < kMinMargin) return {};
    return {name, static_cast<int>(roundf(1000 * (1 - best)))};
}
}
