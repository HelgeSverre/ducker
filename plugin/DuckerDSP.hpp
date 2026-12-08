#pragma once

// The Ducker processor.
//
// A curve gives a level `c`, 0 to 1, for each position in a cycle. The
// level becomes a gain for each of two bands:
//
//     low gain  = 1 - Depth * (1 - c)
//     high gain = 1 - Depth * High * (1 - c)
//
// The bands meet at the Split frequency. The input is split into mid,
// (left + right) / 2, and side, (left - right) / 2, and each is split into
// a low part and a high part:
//
//     mid  = high gain * mid high + low gain * mid low
//     side = high gain * side high + low gain * (1 - Mono Low) * side low
//
// With High at 100 % and Mono Low off, both gains are equal and the output
// is the input times the gain. The split filter is then not in the signal.
//
// Trigger selects what moves the position:
// - Sync: the position follows the host. The curve repeats.
// - MIDI, Audio: a trigger starts the curve. It runs one time and stays at
//   its end.
//
// Phase selects how the parts are made, as in Monolizer:
// - Minimum: the filter in dsp/width_filter.h. No latency.
// - Linear: the FIR filter in dsp/linear_phase.h. A latency of latency()
//   samples.
//
// setSampleRate() and setCustomCurve() are not for the audio thread. The
// other functions do not allocate, lock, or call the system.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

#include "Parameters.hpp"
#include "curve.h"
#include "linear_phase.h"
#include "width_filter.h"

namespace ducker::plugin {

struct StereoSample {
    double left;
    double right;
};

// Keep invalid or excessive output out of the host audio buffer.
inline float safeOutputSample(const double value) noexcept {
    if (!std::isfinite(value))
        return 0.0f;
    return static_cast<float>(std::clamp(value, -8.0, 8.0));
}

inline double decibelsToGain(const double decibels) noexcept {
    return std::pow(10.0, decibels / 20.0);
}

// The transition between the bands. See stageRatios() in width_filter.h.
inline constexpr double kSplitKnee = 0.3;
// The tempo without a host tempo.
inline constexpr double kDefaultTempo = 120.0;
// The editor shows the levels in this many steps of the cycle.
inline constexpr std::size_t kLevelBins = 96;
// After a trigger, the Audio trigger waits this long before the next one.
inline constexpr double kTriggerHoldSeconds = 0.030;

// The time constant of the Smooth control in seconds. 0 % still removes
// the click of a step in the curve.
inline double smoothSeconds(const double percent) noexcept {
    const double share = std::clamp(percent, 0.0, 100.0) / 100.0;
    return 0.0005 + 0.040 * share * share;
}

// What the host says about time at the start of a block.
struct Timing {
    bool playing = false;
    double tempo = 0.0;    // quarter notes for each minute; 0: not known
    double quarters = 0.0; // position in quarter notes; valid while playing
};

class DuckerDSP {
public:
    using Parameters = std::array<float, kParameterCount>;
    using Table = std::array<float, dsp::kTableSize>;

    DuckerDSP() {
        for (std::size_t shape = 0; shape < dsp::kFactoryCurveCount; ++shape)
            dsp::fillTable(dsp::factoryCurve(static_cast<int>(shape)),
                           factory_[shape]);
        setCustomCurve(dsp::factoryCurve(0));
    }

    // Not for the audio thread: this allocates the linear-phase buffers.
    void setSampleRate(const double sampleRate) {
        sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
        // A parameter reaches 63 % of a new value in 20 ms.
        smoothing_ = 1.0 - std::exp(-1.0 / (0.020 * sampleRate_));
        const std::size_t length = dsp::kernelLengthFor(sampleRate_);
        kernel_.prepare(length);
        convolver_.prepare(length);
        linearLatency_ = static_cast<std::uint32_t>(convolver_.latency() +
                                                    kernel_.centre());
        delayLeft_.prepare(linearLatency_);
        delayRight_.prepare(linearLatency_);
        prepared_ = true;
    }

    // The curve for Shape Custom. Any thread but the audio thread calls
    // this. The audio thread can read the table during the call: it then
    // plays values of the old and the new curve for one moment, and Smooth
    // removes the step.
    void setCustomCurve(const dsp::Curve& curve) noexcept {
        const dsp::Curve valid = dsp::sanitised(curve);
        for (std::size_t i = 0; i < dsp::kTableSize; ++i)
            custom_[i].store(
                static_cast<float>(dsp::valueAt(
                    valid, static_cast<double>(i) / dsp::kTableSteps)),
                std::memory_order_relaxed);
    }

    // Clear the filters and jump to the given parameter values.
    void reset(const Parameters& parameters) noexcept {
        setParameters(parameters);
        depth_ = targetDepth_;
        high_ = targetHigh_;
        mono_ = targetMono_;
        mix_ = targetMix_;
        active_ = targetActive_;
        blend_ = targetBlend_;
        frequency_ = targetFrequency_;
        retune();
        clearSignal();
        designKernel();
        position_ = 0.0;
        running_ = false;
        shot_ = 0.0;
        envelope_ = 0.0;
        armed_ = true;
        sinceTrigger_ = 0.0;
        level_ = levelAt(currentPosition());
        levelIn_.fill(0.0f);
        levelOut_.fill(0.0f);
        bin_ = kLevelBins;
        binIn_ = 0.0f;
        binOut_ = 0.0f;
    }

    void setParameters(const Parameters& parameters) noexcept {
        const auto value = [&parameters](const std::uint32_t index) {
            return static_cast<double>(
                clampParameter(index, parameters[index]));
        };
        targetDepth_ = value(kParameterDepth) / 100.0;
        smoothCoefficient_ =
            1.0 - std::exp(-1.0 / (smoothSeconds(value(kParameterSmooth)) *
                                   sampleRate_));
        offsetSeconds_ = value(kParameterOffset) / 1000.0;
        rate_ = static_cast<std::size_t>(value(kParameterRate));
        shape_ = static_cast<int>(value(kParameterShape));
        targetFrequency_ = value(kParameterSplit);
        targetHigh_ = value(kParameterHigh) / 100.0;
        targetMono_ = value(kParameterMonoLow) >= 0.5 ? 1.0 : 0.0;
        targetMix_ = value(kParameterMix) / 100.0;
        monitor_ = static_cast<int>(value(kParameterMonitor));
        targetActive_ = value(kParameterBypass) >= 0.5 ? 0.0 : 1.0;
        threshold_ = decibelsToGain(value(kParameterThreshold));
        // The split filter is in the signal only while the bands differ.
        targetBlend_ = targetHigh_ < 1.0 || targetMono_ > 0.0 ? 1.0 : 0.0;

        const int trigger = static_cast<int>(value(kParameterTrigger));
        if (trigger != trigger_) {
            trigger_ = trigger;
            running_ = false;
            armed_ = true;
        }
        const bool linear =
            prepared_ && static_cast<int>(value(kParameterPhase)) == kPhaseLinear;
        if (linear != linear_) {
            // The two modes do not share a state. Start the new one empty.
            linear_ = linear;
            clearSignal();
            kernelDirty_ = true;
        }
    }

    // The editor needs the levels only while it is open.
    void setAnalysis(const bool wanted) noexcept { analysisWanted_ = wanted; }

    // The delay of the output in samples.
    std::uint32_t latency() const noexcept {
        return linear_ ? linearLatency_ : 0;
    }

    // The length of one cycle in seconds.
    double cycleSeconds() const noexcept {
        return kRates[rate_].quarters * 60.0 / tempo_;
    }

    double tempo() const noexcept { return tempo_; }

    // The position in the cycle, 0 to 1, with Offset. -1 while a one-shot
    // trigger mode waits for a trigger.
    double playhead() const noexcept {
        if (trigger_ != kTriggerSync && !running_)
            return -1.0;
        return currentPosition();
    }

    // The gain of the low band and the high band now.
    double lowGain() const noexcept { return 1.0 - depth_ * (1.0 - level_); }
    double highGain() const noexcept {
        return 1.0 - depth_ * high_ * (1.0 - level_);
    }

    // The level of the detector of the Audio trigger, as a peak value.
    double detectorLevel() const noexcept { return envelope_; }

    // The peak level of the input and the output in each step of the cycle.
    const std::array<float, kLevelBins>& levelIn() const noexcept {
        return levelIn_;
    }
    const std::array<float, kLevelBins>& levelOut() const noexcept {
        return levelOut_;
    }

    // Start the curve. For Trigger MIDI: the plugin calls this at a note.
    void trigger() noexcept {
        if (trigger_ != kTriggerSync)
            start();
    }

    // Call once for each block, before process().
    void beginBlock(const std::uint32_t frames, const Timing& timing) noexcept {
        if (timing.tempo > 1.0 && timing.tempo < 1000.0)
            tempo_ = timing.tempo;
        const double cycle = cycleSeconds();
        increment_ = 1.0 / (cycle * sampleRate_);
        offset_ = offsetSeconds_ / cycle;
        // While the host plays, the position comes from the host. When it
        // stands, the curve runs on at the tempo.
        if (timing.playing) {
            const double cycles = timing.quarters / kRates[rate_].quarters;
            position_ = cycles - std::floor(cycles);
        }

        if (frequency_ != targetFrequency_) {
            const double blockSmoothing =
                1.0 - std::pow(1.0 - smoothing_, static_cast<double>(frames));
            // The frequency moves on a logarithmic scale.
            frequency_ *=
                std::pow(targetFrequency_ / frequency_, blockSmoothing);
            if (std::abs(frequency_ - targetFrequency_) < 0.01)
                frequency_ = targetFrequency_;
            retune();
            kernelDirty_ = true;
        }
        // The design of a new kernel costs time. Do it at most once for
        // each convolver block.
        sinceDesign_ += frames;
        if (linear_ && kernelDirty_ && sinceDesign_ >= convolver_.latency())
            designKernel();

        if (analysisWanted_ != analysing_) {
            analysing_ = analysisWanted_;
            levelIn_.fill(0.0f);
            levelOut_.fill(0.0f);
            bin_ = kLevelBins;
        }
    }

    // `detector` is the signal that the Audio trigger listens to.
    StereoSample process(const StereoSample input,
                         const StereoSample detector) noexcept {
        step(depth_, targetDepth_);
        step(high_, targetHigh_);
        step(mono_, targetMono_);
        step(mix_, targetMix_);
        step(active_, targetActive_);
        step(blend_, targetBlend_);

        if (trigger_ == kTriggerAudio)
            detect(detector);

        // The position moves, and the level follows the curve.
        position_ += increment_;
        if (position_ >= 1.0)
            position_ -= std::floor(position_);
        if (running_) {
            // A positive Offset delays the start of a one-shot curve.
            shot_ += increment_;
            if (shot_ >= 1.0 + std::max(offset_, 0.0))
                running_ = false;
        }
        const double position = currentPosition();
        level_ += (levelAt(position) - level_) * smoothCoefficient_;
        const double gainLow = lowGain();
        const double gainHigh = highGain();

        // A non-finite input must not stay in a filter or a delay.
        const double left = std::isfinite(input.left) ? input.left : 0.0;
        const double right = std::isfinite(input.right) ? input.right : 0.0;
        const double mid = 0.5 * (left + right);
        const double side = 0.5 * (left - right);

        // The base is the input as it leaves the plugin with all gains at
        // 1: the input itself, the input with the allpass, or the delayed
        // input. The low parts are in phase with the filtered base.
        double baseLeft;
        double baseRight;
        double midLow;
        double sideLow;
        double parts; // the share of the low parts in the output
        if (linear_) {
            const double signals[2] = {mid, side};
            double low[2];
            convolver_.process(signals, low);
            baseLeft = delayLeft_.process(left);
            baseRight = delayRight_.process(right);
            midLow = low[0];
            sideLow = low[1];
            parts = 1.0;
        } else {
            const dsp::SplitOutput m = midSplit_.process(mid, tuning_);
            const dsp::SplitOutput s = sideSplit_.process(side, tuning_);
            baseLeft = left + blend_ * (m.full + s.full - left);
            baseRight = right + blend_ * (m.full - s.full - right);
            midLow = m.full - m.high;
            sideLow = s.full - s.high;
            parts = blend_;
        }
        const double baseMid = 0.5 * (baseLeft + baseRight);
        const double baseSide = 0.5 * (baseLeft - baseRight);

        // The output is the base plus a change of mid and a change of side.
        // Both changes are exactly 0 when the gains are 1 and Mono Low is
        // off.
        const double midChange = mix_ * ((gainHigh - 1.0) * baseMid +
                                         parts * (gainLow - gainHigh) * midLow);
        const double sideChange =
            mix_ * ((gainHigh - 1.0) * baseSide +
                    parts * (gainLow * (1.0 - mono_) - gainHigh) * sideLow);

        double outLeft;
        double outRight;
        if (monitor_ == kMonitorRemoved) {
            outLeft = -(midChange + sideChange);
            outRight = -(midChange - sideChange);
        } else {
            outLeft = baseLeft + (midChange + sideChange);
            outRight = baseRight + (midChange - sideChange);
        }
        if (active_ != 1.0) {
            outLeft = baseLeft + active_ * (outLeft - baseLeft);
            outRight = baseRight + active_ * (outRight - baseRight);
        }

        if (analysing_)
            measure(position, std::max(std::abs(baseLeft), std::abs(baseRight)),
                    std::max(std::abs(outLeft), std::abs(outRight)));
        return {outLeft, outRight};
    }

private:
    // Move a value towards its target, and land on the target.
    void step(double& value, const double target) const noexcept {
        if (value == target)
            return;
        value += (target - value) * smoothing_;
        if (std::abs(value - target) < 1e-5)
            value = target;
    }

    // The position in the curve, 0 to 1, with Offset.
    double currentPosition() const noexcept {
        if (trigger_ == kTriggerSync) {
            const double shifted = position_ - offset_;
            return shifted - std::floor(shifted);
        }
        // A one-shot curve cannot start before its trigger, so a negative
        // Offset does nothing. Before the start and after the end, the
        // level is that of the end of the curve.
        const double shifted = shot_ - std::max(offset_, 0.0);
        if (!running_ || shifted < 0.0)
            return 1.0;
        return std::min(shifted, 1.0);
    }

    double levelAt(const double position) const noexcept {
        const double scaled =
            std::clamp(position, 0.0, 1.0) * dsp::kTableSteps;
        const auto index = std::min(static_cast<std::size_t>(scaled),
                                    dsp::kTableSteps - 1);
        const double share = scaled - static_cast<double>(index);
        double from;
        double to;
        if (shape_ >= 0 &&
            shape_ < static_cast<int>(dsp::kFactoryCurveCount)) {
            const Table& table = factory_[static_cast<std::size_t>(shape_)];
            from = table[index];
            to = table[index + 1];
        } else {
            from = custom_[index].load(std::memory_order_relaxed);
            to = custom_[index + 1].load(std::memory_order_relaxed);
        }
        return from + (to - from) * share;
    }

    // The Audio trigger: a peak detector with a release of 30 ms. The
    // curve starts when the level rises above Threshold. The next start is
    // possible after the level fell 3 dB below Threshold.
    void detect(const StereoSample detector) noexcept {
        const double l = std::isfinite(detector.left) ? detector.left : 0.0;
        const double r = std::isfinite(detector.right) ? detector.right : 0.0;
        const double peak = std::max(std::abs(l), std::abs(r));
        const double release =
            std::exp(-1.0 / (0.030 * sampleRate_));
        envelope_ = std::max(peak, envelope_ * release);
        sinceTrigger_ += 1.0 / sampleRate_;
        if (armed_) {
            if (envelope_ >= threshold_ &&
                sinceTrigger_ >= kTriggerHoldSeconds) {
                start();
                armed_ = false;
                sinceTrigger_ = 0.0;
            }
        } else if (envelope_ < threshold_ * 0.7079) {
            armed_ = true;
        }
    }

    void measure(const double position, const double in,
                 const double out) noexcept {
        if (trigger_ != kTriggerSync && !running_)
            return;
        const auto bin = std::min(
            static_cast<std::size_t>(position * kLevelBins), kLevelBins - 1);
        if (bin != bin_) {
            bin_ = bin;
            binIn_ = 0.0f;
            binOut_ = 0.0f;
        }
        binIn_ = std::max(binIn_, static_cast<float>(in));
        binOut_ = std::max(binOut_, static_cast<float>(out));
        levelIn_[bin] = binIn_;
        levelOut_[bin] = binOut_;
    }

    void start() noexcept {
        running_ = true;
        shot_ = 0.0;
    }

    void retune() noexcept {
        tuning_ = dsp::tune(frequency_, kSplitKnee, sampleRate_);
    }

    void clearSignal() noexcept {
        midSplit_.reset();
        sideSplit_.reset();
        if (prepared_) {
            convolver_.reset();
            delayLeft_.reset();
            delayRight_.reset();
        }
    }

    void designKernel() noexcept {
        kernelDirty_ = false;
        sinceDesign_ = 0;
        if (!prepared_ || !linear_)
            return;
        kernel_.design(tuning_, sampleRate_);
        convolver_.setKernel(kernel_.taps());
    }

    double sampleRate_ = 48000.0;
    double smoothing_ = 1.0 - std::exp(-1.0 / (0.020 * 48000.0));
    bool prepared_ = false;

    double targetDepth_ = 1.0;
    double targetHigh_ = 1.0;
    double targetMono_ = 0.0;
    double targetMix_ = 1.0;
    double targetActive_ = 1.0;
    double targetBlend_ = 0.0;
    double targetFrequency_ = kParameterSpecs[kParameterSplit].defaultValue;

    double depth_ = 1.0;
    double high_ = 1.0;
    double mono_ = 0.0;
    double mix_ = 1.0;
    double active_ = 1.0;
    double blend_ = 0.0;
    double frequency_ = targetFrequency_;

    double smoothCoefficient_ = 1.0;
    double offsetSeconds_ = 0.0;
    double threshold_ = 0.063;
    std::size_t rate_ = 4;
    int shape_ = 0;
    int trigger_ = kTriggerSync;
    int monitor_ = kMonitorOutput;
    bool linear_ = false;
    bool kernelDirty_ = false;
    bool analysisWanted_ = false;
    bool analysing_ = false;
    std::uint64_t sinceDesign_ = 0;
    std::uint32_t linearLatency_ = 0;

    double tempo_ = kDefaultTempo;
    double increment_ = 0.0;
    double offset_ = 0.0;   // Offset in cycles
    double position_ = 0.0; // the repeating position, 0 to 1
    double shot_ = 0.0;     // the time since a trigger, in cycles
    bool running_ = false;  // a one-shot curve plays
    double level_ = 1.0;    // the level of the curve after Smooth
    double envelope_ = 0.0;
    double sinceTrigger_ = 0.0;
    bool armed_ = true;

    std::array<float, kLevelBins> levelIn_{};
    std::array<float, kLevelBins> levelOut_{};
    std::size_t bin_ = kLevelBins;
    float binIn_ = 0.0f;
    float binOut_ = 0.0f;

    std::array<Table, dsp::kFactoryCurveCount> factory_{};
    std::array<std::atomic<float>, dsp::kTableSize> custom_{};

    dsp::Tuning tuning_ = dsp::tune(frequency_, kSplitKnee, sampleRate_);
    dsp::SplitFilter midSplit_;
    dsp::SplitFilter sideSplit_;
    dsp::LowKernel kernel_;
    dsp::PartitionedConvolver convolver_;
    dsp::Delay delayLeft_;
    dsp::Delay delayRight_;
};

} // namespace ducker::plugin
