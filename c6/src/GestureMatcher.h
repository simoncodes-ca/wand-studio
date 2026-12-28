#pragma once

#include <stdint.h>

namespace gesture {
constexpr int kMaxPoints = 1000;
constexpr int kMinPoints = 10;
constexpr int kPathPoints = 24;

struct Point {
    float x;
    float y;
};

struct Match {
    const char *name = nullptr;
    int score = 0;
};

// Equal arc-length samples, relative to the first point and scaled by path length.
struct Path {
    Point points[kPathPoints];
};

struct PathReference {
    const char *name;
    Path path;
};

// One workspace per caller. The firmware uses a single instance in its BLE callback.
class Matcher {
public:
    Match baseline(const float *x, const float *y, int count);
    Match path(const float *x, const float *y, int count,
               const PathReference *references = nullptr, int referenceCount = 0);
    Match motion(const float *x, const float *y, int count,
                 const PathReference *references = nullptr, int referenceCount = 0);
    Match focus(const float *x, const float *y, int count,
                const PathReference *references = nullptr, int referenceCount = 0);
    bool describeMotion(const float *x, const float *y, int count, Path &result);
    bool describe(const float *x, const float *y, int count, Path &result);

private:
    Point points[kMaxPoints];
    bool keep[kMaxPoints];
    uint16_t pending[kMaxPoints];

    bool describePath(const float *x, const float *y, int count, float minSpan, Path &result,
                      float *spanOut = nullptr);
    Match baselineFor(const float *x, const float *y, int count,
                      const void *segmentRefs, int segmentRefCount);
    Match compare(const Path &observed, Match legacy,
                  const void *segmentRefs, int segmentRefCount,
                  const PathReference *extraPaths, int extraPathCount,
                  const PathReference *references, int referenceCount,
                  bool requireStraight, float span = 1.0f);
    bool load(const float *x, const float *y, int count);
    int simplify(int count, float epsilon, bool preserveReversals = false);
};
}
