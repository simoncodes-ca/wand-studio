#include "GestureMatcher.h"
#ifdef WAND_SAMPLE_TEMPLATES
#include "generated/SamplePaths.h"
#endif

#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>

int main()
{
    gesture::Matcher matcher;
    std::string operation;
    int count;
    float x[gesture::kMaxPoints], y[gesture::kMaxPoints];

    while (std::cin >> operation >> count) {
        if (count < 0 || count > gesture::kMaxPoints) return 1;
        for (int i = 0; i < count; ++i) {
            if (!(std::cin >> x[i] >> y[i]) || !std::isfinite(x[i]) || !std::isfinite(y[i])) return 1;
        }
        if (operation == "describe" || operation == "describe-motion") {
            gesture::Path path;
            const bool valid = operation == "describe-motion" ? matcher.describeMotion(x, y, count, path)
                                                              : matcher.describe(x, y, count, path);
            if (valid) {
                for (const auto point : path.points) {
                    std::cout << std::setprecision(9) << point.x << ' ' << point.y << ' ';
                }
            }
            std::cout << '\n';
        } else if (operation == "match") {
            const auto baseline = matcher.baseline(x, y, count);
#ifdef WAND_SAMPLE_TEMPLATES
            const gesture::PathReference *priorSamples = WAND_SAMPLE_PATH_VERSION == 1 ? kSamplePaths : nullptr;
            const gesture::PathReference *motionSamples = WAND_SAMPLE_PATH_VERSION == 2 ? kSamplePaths : nullptr;
            const int sampleCount = sizeof(kSamplePaths) / sizeof(kSamplePaths[0]);
#else
            const gesture::PathReference *priorSamples = nullptr;
            const gesture::PathReference *motionSamples = nullptr;
            const int sampleCount = 0;
#endif
            const auto prior = matcher.path(x, y, count, priorSamples, priorSamples ? sampleCount : 0);
            const auto motion = matcher.motion(x, y, count, motionSamples, motionSamples ? sampleCount : 0);
            std::cout << (baseline.name ? baseline.name : "") << '\t' << baseline.score << '\t'
                      << (prior.name ? prior.name : "") << '\t' << prior.score << '\t'
                      << (motion.name ? motion.name : "") << '\t' << motion.score << '\n';
        } else if (operation == "focus") {
#ifdef WAND_SAMPLE_TEMPLATES
            const gesture::PathReference *motionSamples = WAND_SAMPLE_PATH_VERSION == 2 ? kSamplePaths : nullptr;
            const int sampleCount = sizeof(kSamplePaths) / sizeof(kSamplePaths[0]);
#else
            const gesture::PathReference *motionSamples = nullptr;
            const int sampleCount = 0;
#endif
            const auto focused = matcher.focus(x, y, count, motionSamples, motionSamples ? sampleCount : 0);
            std::cout << (focused.name ? focused.name : "") << '\t' << focused.score << '\n';
        } else {
            return 1;
        }
    }
    return std::cin.eof() ? 0 : 1;
}
