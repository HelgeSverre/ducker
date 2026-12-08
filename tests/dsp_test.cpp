// The processor: the gain law, the two bands, the trigger modes, the
// monitor, and the safety of the output.

#include <cmath>
#include <limits>
#include <memory>
#include <vector>

#include "DuckerDSP.hpp"
#include "check.h"

using namespace ducker::plugin;
namespace dsp = ducker::dsp;

namespace {

constexpr double kRate = 48000.0;
constexpr double kTwoPi = 6.283185307179586;

DuckerDSP::Parameters defaults() {
    DuckerDSP::Parameters parameters{};
    for (std::uint32_t i = 0; i < kParameterCount; ++i)
        parameters[i] = kParameterSpecs[i].defaultValue;
    return parameters;
}

// The processor holds the linear-phase buffers: keep it on the heap.
std::unique_ptr<DuckerDSP> make(const DuckerDSP::Parameters& parameters) {
    auto processor = std::make_unique<DuckerDSP>();
    processor->setSampleRate(kRate);
    processor->reset(parameters);
    return processor;
}

// A host that plays at 120 quarter notes for each minute.
struct Host {
    double frame = 0.0;
    Timing timing() const {
        Timing t;
        t.playing = true;
        t.tempo = 120.0;
        t.quarters = frame / kRate * 2.0;
        return t;
    }
};

// Run a constant input of 1 through the processor for `frames` samples in
// blocks of 64 and return the left output.
std::vector<double> runConstant(DuckerDSP& processor, const std::size_t frames,
                                const bool playing = true) {
    std::vector<double> output;
    output.reserve(frames);
    Host host;
    while (output.size() < frames) {
        Timing timing = host.timing();
        timing.playing = playing;
        processor.beginBlock(64, timing);
        for (int i = 0; i < 64; ++i)
            output.push_back(processor.process({1.0, 1.0}, {0.0, 0.0}).left);
        host.frame += 64.0;
    }
    return output;
}

// The amplitude of a sine at `frequency` after the processor, measured over
// a window in which the gain is constant.
double sineGain(DuckerDSP& processor, const double frequency,
                const Timing& timing) {
    const int settle = 24000;
    const int window = 24000;
    double sum = 0.0;
    for (int i = 0; i < settle + window; ++i) {
        if (i % 64 == 0)
            processor.beginBlock(64, timing);
        const double input = std::sin(kTwoPi * frequency * i / kRate);
        const double output = processor.process({input, input}, {0.0, 0.0}).left;
        if (i >= settle)
            sum += output * output;
    }
    return std::sqrt(2.0 * sum / window);
}

} // namespace

int main() {
    // One cycle of 1/4 at 120 is 0.5 s.
    {
        auto processor = make(defaults());
        processor->beginBlock(64, Host{}.timing());
        CHECK_NEAR(processor->cycleSeconds(), 0.5, 1e-12);
        CHECK(processor->latency() == 0);
    }

    // Sync: the output follows the curve at the position of the host. With
    // Smooth at 0 the gain is the level of the curve.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterSmooth] = 0.0f;
        parameters[kParameterShape] = kShapeLinear;
        auto processor = make(parameters);
        const std::vector<double> output = runConstant(*processor, 48000);
        // The cycle is 24000 samples. Skip the first cycle.
        CHECK_NEAR(output[24000 + 6000], 0.25, 0.01);
        CHECK_NEAR(output[24000 + 12000], 0.50, 0.01);
        CHECK_NEAR(output[24000 + 18000], 0.75, 0.01);
        // The output never leaves the range of the gain.
        for (const double value : output)
            CHECK(value >= -1e-9 && value <= 1.0 + 1e-9);
    }

    // Depth scales the gain change: at 50 % the lowest gain is 0.5.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterSmooth] = 0.0f;
        parameters[kParameterShape] = kShapeGate;
        parameters[kParameterDepth] = 50.0f;
        auto processor = make(parameters);
        const std::vector<double> output = runConstant(*processor, 48000);
        CHECK_NEAR(output[24000 + 6000], 0.5, 0.01);
        CHECK_NEAR(output[24000 + 18000], 1.0, 0.01);
    }

    // Depth 0 and Mix 0 leave the input as it is, bit for bit.
    for (const std::uint32_t index : {kParameterDepth, kParameterMix}) {
        DuckerDSP::Parameters parameters = defaults();
        parameters[index] = 0.0f;
        auto processor = make(parameters);
        Host host;
        bool same = true;
        for (int i = 0; i < 48000; ++i) {
            if (i % 64 == 0) {
                processor->beginBlock(64, host.timing());
                host.frame += 64.0;
            }
            const double left = std::sin(0.031 * i);
            const double right = std::cos(0.017 * i);
            const StereoSample output =
                processor->process({left, right}, {0.0, 0.0});
            same = same && output.left == left && output.right == right;
        }
        CHECK(same);
    }

    // Bypass leaves the input as it is.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterBypass] = 1.0f;
        auto processor = make(parameters);
        const std::vector<double> output = runConstant(*processor, 30000);
        for (const double value : output)
            CHECK_NEAR(value, 1.0, 1e-12);
    }

    // Offset moves the curve in time: +50 ms is 2400 samples.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterSmooth] = 0.0f;
        parameters[kParameterShape] = kShapeLinear;
        parameters[kParameterOffset] = 50.0f;
        auto processor = make(parameters);
        const std::vector<double> output = runConstant(*processor, 48000);
        CHECK_NEAR(output[24000 + 2400 + 12000], 0.50, 0.01);
    }

    // The host stands: the curve runs on at the tempo, so the gain still
    // moves through its whole range.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterSmooth] = 0.0f;
        auto processor = make(parameters);
        const std::vector<double> output = runConstant(*processor, 48000, false);
        double low = 1.0;
        double high = 0.0;
        for (const double value : output) {
            low = std::min(low, value);
            high = std::max(high, value);
        }
        CHECK(low < 0.02);
        CHECK(high > 0.98);
    }

    // The bands. The gate curve is closed in the first half of the cycle.
    // A host that stands at a position in that half holds the gain there.
    {
        Timing closed;
        closed.playing = true;
        closed.tempo = 120.0;
        closed.quarters = 0.25;

        // High 100 %: both bands are closed.
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterShape] = kShapeGate;
        auto processor = make(parameters);
        CHECK(sineGain(*processor, 40.0, closed) < 0.01);
        processor = make(parameters);
        CHECK(sineGain(*processor, 4000.0, closed) < 0.01);

        // High 0 %: only the band below Split is closed.
        parameters[kParameterHigh] = 0.0f;
        processor = make(parameters);
        CHECK(sineGain(*processor, 20.0, closed) < 0.02);
        processor = make(parameters);
        CHECK_NEAR(sineGain(*processor, 4000.0, closed), 1.0, 0.01);
        // At the Split frequency the two bands have equal shares.
        processor = make(parameters);
        CHECK_NEAR(sineGain(*processor, 120.0, closed), 0.5, 0.02);

        // High 50 %: the high band keeps half of its level.
        parameters[kParameterHigh] = 50.0f;
        processor = make(parameters);
        CHECK_NEAR(sineGain(*processor, 4000.0, closed), 0.5, 0.01);

        // Linear phase gives the same band gains, and reports its latency.
        parameters[kParameterHigh] = 0.0f;
        parameters[kParameterPhase] = kPhaseLinear;
        processor = make(parameters);
        CHECK(processor->latency() ==
              dsp::kernelLengthFor(kRate) * 9 / 16);
        CHECK(sineGain(*processor, 20.0, closed) < 0.03);
        processor = make(parameters);
        CHECK_NEAR(sineGain(*processor, 4000.0, closed), 1.0, 0.01);
    }

    // Linear phase with Depth 0: the output is the delayed input, bit for
    // bit.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterDepth] = 0.0f;
        parameters[kParameterPhase] = kPhaseLinear;
        auto processor = make(parameters);
        const std::uint32_t latency = processor->latency();
        std::vector<double> input;
        bool same = true;
        for (int i = 0; i < 20000; ++i) {
            if (i % 64 == 0)
                processor->beginBlock(64, Host{}.timing());
            input.push_back(std::sin(0.05 * i));
            const double output =
                processor->process({input.back(), input.back()}, {0.0, 0.0})
                    .left;
            if (i >= static_cast<int>(latency))
                same = same && output == input[i - latency];
        }
        CHECK(same);
    }

    // Mono Low removes the side signal below Split and keeps it above.
    {
        Timing open; // the end of the cycle: both gains are 1
        open.playing = true;
        open.tempo = 120.0;
        open.quarters = 0.99;
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterMonoLow] = 1.0f;
        for (const double frequency : {25.0, 4000.0}) {
            auto processor = make(parameters);
            double side = 0.0;
            double mid = 0.0;
            for (int i = 0; i < 48000; ++i) {
                if (i % 64 == 0)
                    processor->beginBlock(64, open);
                // Left only: mid and side are equal at the input.
                const double input = std::sin(kTwoPi * frequency * i / kRate);
                const StereoSample output =
                    processor->process({input, 0.0}, {0.0, 0.0});
                if (i >= 24000) {
                    side += std::pow(0.5 * (output.left - output.right), 2.0);
                    mid += std::pow(0.5 * (output.left + output.right), 2.0);
                }
            }
            const double width = std::sqrt(side / mid);
            if (frequency < 100.0)
                CHECK(width < 0.03);
            else
                CHECK_NEAR(width, 1.0, 0.01);
        }
    }

    // Monitor Removed: the output and the removed signal add up to the
    // input.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterShape] = kShapeSine;
        auto normal = make(parameters);
        parameters[kParameterMonitor] = kMonitorRemoved;
        auto removed = make(parameters);
        Host host;
        double worst = 0.0;
        for (int i = 0; i < 48000; ++i) {
            if (i % 64 == 0) {
                normal->beginBlock(64, host.timing());
                removed->beginBlock(64, host.timing());
                host.frame += 64.0;
            }
            const double input = std::sin(0.02 * i);
            const double sum =
                normal->process({input, input}, {0.0, 0.0}).left +
                removed->process({input, input}, {0.0, 0.0}).left;
            worst = std::max(worst, std::abs(sum - input));
        }
        CHECK(worst < 1e-9);
    }

    // MIDI: the curve waits for a trigger with the gain open, runs one
    // time, and stays open after it.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterSmooth] = 0.0f;
        parameters[kParameterTrigger] = kTriggerMidi;
        parameters[kParameterShape] = kShapeLinear;
        auto processor = make(parameters);
        Timing timing;
        timing.tempo = 120.0;
        std::vector<double> output;
        for (int i = 0; i < 72000; ++i) {
            if (i % 64 == 0)
                processor->beginBlock(64, timing);
            if (i == 12000) {
                CHECK(processor->playhead() < 0.0);
                processor->trigger();
            }
            output.push_back(processor->process({1.0, 1.0}, {0.0, 0.0}).left);
            if (i == 24000)
                CHECK_NEAR(processor->playhead(), 0.5, 0.01);
        }
        CHECK_NEAR(output[11999], 1.0, 1e-6);
        CHECK(output[12100] < 0.02);
        CHECK_NEAR(output[24000], 0.5, 0.01);
        CHECK_NEAR(output[36500], 1.0, 0.01);
        CHECK_NEAR(output[71999], 1.0, 1e-6);
        CHECK(processor->playhead() < 0.0);
    }

    // Audio: a detector signal above Threshold starts the curve one time.
    // A signal below Threshold does not.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterSmooth] = 0.0f;
        parameters[kParameterTrigger] = kTriggerAudio;
        parameters[kParameterShape] = kShapeLinear;
        parameters[kParameterThreshold] = -20.0f;
        auto processor = make(parameters);
        Timing timing;
        timing.tempo = 120.0;
        std::vector<double> output;
        int starts = 0;
        bool running = false;
        for (int i = 0; i < 96000; ++i) {
            if (i % 64 == 0)
                processor->beginBlock(64, timing);
            // A quiet burst at 0.1 s, and a loud burst of 50 ms at 0.5 s.
            double detector = 0.0;
            if (i >= 4800 && i < 7200)
                detector = 0.03 * std::sin(kTwoPi * 60.0 * i / kRate);
            if (i >= 24000 && i < 26400)
                detector = 0.8 * std::sin(kTwoPi * 60.0 * i / kRate);
            output.push_back(
                processor->process({1.0, 1.0}, {detector, detector}).left);
            const bool now = processor->playhead() >= 0.0;
            if (now && !running)
                ++starts;
            running = now;
        }
        CHECK(starts == 1);
        CHECK_NEAR(output[12000], 1.0, 1e-6);
        CHECK(output[24400] < 0.05);
        CHECK_NEAR(output[36000], 0.5, 0.03);
        CHECK_NEAR(output[95999], 1.0, 1e-6);
    }

    // The custom curve: Shape Custom plays the curve that was set.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterSmooth] = 0.0f;
        parameters[kParameterShape] = kShapeCustom;
        auto processor = make(parameters);
        processor->setCustomCurve(dsp::makeCurve(
            {{0.0f, 0.3f, 0.0f}, {1.0f, 0.3f, 0.0f}}));
        const std::vector<double> output = runConstant(*processor, 30000);
        CHECK_NEAR(output[29000], 0.3, 1e-4);
    }

    // Smooth removes the step of the gate curve: with it, two samples in a
    // row never differ by much.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterShape] = kShapeGate;
        parameters[kParameterSmooth] = 50.0f;
        auto processor = make(parameters);
        const std::vector<double> output = runConstant(*processor, 72000);
        double worst = 0.0;
        for (std::size_t i = 1; i < output.size(); ++i)
            worst = std::max(worst, std::abs(output[i] - output[i - 1]));
        CHECK(worst < 0.005);
    }
    CHECK(smoothSeconds(0.0) > 0.0);
    CHECK(smoothSeconds(100.0) > smoothSeconds(50.0));

    // The levels for the editor: with analysis on, the output level is low
    // where the curve is closed and high where it is open.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterShape] = kShapeGate;
        auto processor = make(parameters);
        processor->setAnalysis(true);
        runConstant(*processor, 96000);
        CHECK(processor->levelIn()[kLevelBins / 4] > 0.99f);
        CHECK(processor->levelOut()[kLevelBins / 4] < 0.01f);
        CHECK(processor->levelOut()[3 * kLevelBins / 4] > 0.99f);
    }

    // A non-finite input does not stay in the processor.
    {
        DuckerDSP::Parameters parameters = defaults();
        parameters[kParameterHigh] = 0.0f;
        for (const float phase : {0.0f, 1.0f}) {
            parameters[kParameterPhase] = phase;
            auto processor = make(parameters);
            Host host;
            bool finite = true;
            for (int i = 0; i < 60000; ++i) {
                if (i % 64 == 0) {
                    processor->beginBlock(64, host.timing());
                    host.frame += 64.0;
                }
                double input = std::sin(0.01 * i);
                if (i == 1000)
                    input = std::numeric_limits<double>::quiet_NaN();
                if (i == 1001)
                    input = std::numeric_limits<double>::infinity();
                const StereoSample output =
                    processor->process({input, input}, {input, input});
                finite = finite && std::isfinite(output.left) &&
                         std::isfinite(output.right);
            }
            CHECK(finite);
        }
    }
    CHECK(safeOutputSample(std::numeric_limits<double>::quiet_NaN()) == 0.0f);
    CHECK(safeOutputSample(100.0) == 8.0f);

    return test::result("dsp");
}
