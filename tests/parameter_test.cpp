// Parameter specs: ranges, clamping, and the control position scale.

#include <cmath>
#include <cstring>

#include "Parameters.hpp"
#include "check.h"

using namespace ducker::plugin;

int main() {
    // The IDs are a contract with host sessions.
    CHECK(kParameterDepth == 0);
    CHECK(kParameterSmooth == 1);
    CHECK(kParameterOffset == 2);
    CHECK(kParameterRate == 3);
    CHECK(kParameterTrigger == 4);
    CHECK(kParameterShape == 5);
    CHECK(kParameterSplit == 6);
    CHECK(kParameterHigh == 7);
    CHECK(kParameterMonoLow == 8);
    CHECK(kParameterPhase == 9);
    CHECK(kParameterMix == 10);
    CHECK(kParameterMonitor == 11);
    CHECK(kParameterBypass == 12);
    CHECK(kParameterThreshold == 13);
    CHECK(kParameterCount == 14);
    const char* const symbols[kParameterCount] = {
        "depth",    "smooth", "offset", "rate",    "trigger",
        "shape",    "split",  "high",   "mono_low", "phase",
        "mix",      "monitor", "dpf_bypass", "threshold"};
    for (std::uint32_t i = 0; i < kParameterCount; ++i)
        CHECK(std::strcmp(kParameterSpecs[i].symbol, symbols[i]) == 0);

    for (std::uint32_t i = 0; i < kParameterCount; ++i) {
        const ParameterSpec& spec = kParameterSpecs[i];
        CHECK(spec.minimum < spec.maximum);
        CHECK(spec.defaultValue >= spec.minimum);
        CHECK(spec.defaultValue <= spec.maximum);
        CHECK(clampParameter(i, spec.minimum - 1000.0f) == spec.minimum);
        CHECK(clampParameter(i, spec.maximum + 1000.0f) == spec.maximum);
        CHECK(clampParameter(i, std::nanf("")) == spec.defaultValue);
        // The position scale and its inverse agree.
        for (int step = 0; step <= 10; ++step) {
            const float position = static_cast<float>(step) / 10.0f;
            const float value = denormaliseParameter(i, position);
            CHECK(value >= spec.minimum && value <= spec.maximum);
            if (!spec.integer)
                CHECK_NEAR(normaliseParameter(i, value), position, 1e-4);
        }
    }
    CHECK(clampParameter(kParameterCount, 1.0f) == 0.0f);
    // An integer parameter takes whole values.
    CHECK(clampParameter(kParameterRate, 3.4f) == 3.0f);
    CHECK(clampParameter(kParameterShape, 7.6f) == 8.0f);
    // Split has a logarithmic scale: the middle of the control is the
    // geometric mean of the range.
    CHECK_NEAR(denormaliseParameter(kParameterSplit, 0.5f),
               std::sqrt(20.0 * 1000.0), 0.01);

    // The lists have one name for each value.
    CHECK(kRates.size() ==
          static_cast<std::size_t>(kParameterSpecs[kParameterRate].maximum) + 1);
    CHECK(kTriggerNames.size() == 3);
    CHECK(kShapeNames.size() ==
          static_cast<std::size_t>(kParameterSpecs[kParameterShape].maximum) + 1);
    CHECK(kShapeCustom == 8);
    // The rates go from the longest cycle to the shortest.
    for (std::size_t i = 1; i < kRates.size(); ++i)
        CHECK(kRates[i].quarters < kRates[i - 1].quarters);
    CHECK(std::strcmp(kRates[4].name, "1/4") == 0);
    CHECK(kRates[4].quarters == 1.0);

    // Every program value is inside its range, and no program is bypassed.
    for (const Program& program : kPrograms) {
        for (std::uint32_t i = 0; i < kParameterCount; ++i)
            CHECK(clampParameter(i, program.values[i]) == program.values[i]);
        CHECK(program.values[kParameterBypass] == 0.0f);
        CHECK(program.values[kParameterMonitor] == 0.0f);
    }
    // The first program has the default values.
    for (std::uint32_t i = 0; i < kParameterCount; ++i)
        CHECK(kPrograms[0].values[i] == kParameterSpecs[i].defaultValue);

    return test::result("parameter");
}
