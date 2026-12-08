#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "DistrhoPlugin.hpp"

#include <string>

#include "DuckerDSP.hpp"
#include "DuckerShared.hpp"
#include "Parameters.hpp"
#include "Presets.hpp"
#include "curve.h"

START_NAMESPACE_DISTRHO

class DuckerPlugin final : public ducker::plugin::DuckerPluginBase {
public:
    DuckerPlugin()
        : DuckerPluginBase(
              ducker::plugin::kParameterCount,
              static_cast<std::uint32_t>(ducker::plugin::kPrograms.size()),
              3) {
        for (std::uint32_t i = 0; i < ducker::plugin::kParameterCount; ++i)
            parameters_[i].store(
                ducker::plugin::kParameterSpecs[i].defaultValue,
                std::memory_order_relaxed);
        dsp_.setSampleRate(getSampleRate());
        dsp_.setCustomCurve(curve_);
        dsp_.reset(parameterSnapshot());
    }

protected:
    const char* getLabel() const override { return "ducker"; }
    const char* getDescription() const override {
        return "Lowers the level of a signal with a curve that follows the "
               "tempo, a MIDI note or a sidechain signal.";
    }
    const char* getMaker() const override { return "Helge Sverre"; }
    const char* getHomePage() const override { return "https://helgesver.re"; }
    const char* getLicense() const override { return "MIT"; }
    std::uint32_t getVersion() const override { return d_version(0, 1, 0); }

    void initAudioPort(const bool input, const std::uint32_t index,
                       AudioPort& port) override {
        if (input && index >= 2) {
            // The signal that the Audio trigger listens to.
            port.hints = kAudioPortIsSidechain;
            port.name = index == 2 ? "Sidechain Left" : "Sidechain Right";
            port.symbol = index == 2 ? "sidechain_l" : "sidechain_r";
            port.groupId = kSidechainGroup;
            return;
        }
        port.groupId = kPortGroupStereo;
        Plugin::initAudioPort(input, index, port);
    }

    void initPortGroup(const std::uint32_t groupId,
                       PortGroup& portGroup) override {
        if (groupId == kSidechainGroup) {
            portGroup.name = "Sidechain";
            portGroup.symbol = "sidechain";
            return;
        }
        Plugin::initPortGroup(groupId, portGroup);
    }

    void initParameter(const std::uint32_t index,
                       Parameter& parameter) override {
        using namespace ducker::plugin;
        if (index >= kParameterCount)
            return;

        if (index == kParameterBypass) {
            // The designation tells the host that this is the bypass
            // control. It sets the name, the symbol and the range.
            parameter.initDesignation(kParameterDesignationBypass);
            return;
        }

        const ParameterSpec& spec = kParameterSpecs[index];
        parameter.name = spec.name;
        parameter.symbol = spec.symbol;
        parameter.unit = spec.unit;
        parameter.ranges.min = spec.minimum;
        parameter.ranges.max = spec.maximum;
        parameter.ranges.def = spec.defaultValue;
        if (spec.automatable)
            parameter.hints |= kParameterIsAutomatable;
        if (spec.integer)
            parameter.hints |= kParameterIsInteger;
        if (spec.logarithmic)
            parameter.hints |= kParameterIsLogarithmic;
        if (index == kParameterRate) {
            std::array<const char*, kRates.size()> names{};
            for (std::size_t i = 0; i < kRates.size(); ++i)
                names[i] = kRates[i].name;
            setEnumeration(parameter, names);
        } else if (index == kParameterTrigger) {
            setEnumeration(parameter, kTriggerNames);
        } else if (index == kParameterShape) {
            setEnumeration(parameter, kShapeNames);
        } else if (index == kParameterPhase) {
            setEnumeration(parameter, kPhaseNames);
        } else if (index == kParameterMonitor) {
            setEnumeration(parameter, kMonitorNames);
        } else if (index == kParameterMonoLow) {
            parameter.hints |= kParameterIsBoolean;
            setEnumeration(parameter, kSwitchNames);
        }
    }

    void initProgramName(const std::uint32_t index,
                         String& programName) override {
        if (index < ducker::plugin::kPrograms.size())
            programName = ducker::plugin::kPrograms[index].name;
    }

    void loadProgram(const std::uint32_t index) override {
        using namespace ducker::plugin;
        if (index >= kPrograms.size())
            return;
        for (std::uint32_t i = 0; i < kParameterCount; ++i) {
            // A program does not change Bypass.
            if (i != kParameterBypass)
                parameters_[i].store(kPrograms[index].values[i],
                                     std::memory_order_relaxed);
        }
        const std::lock_guard<std::mutex> lock(curveMutex_);
        curve_ = programCurve(kPrograms[index]);
        dsp_.setCustomCurve(curve_);
        presetName_ = kPrograms[index].name;
    }

    void initState(const std::uint32_t index, State& state) override {
        if (index == 0) {
            state.key = ducker::plugin::kStateUiScale;
            state.label = "Editor size";
            state.defaultValue = "100";
        } else if (index == 1) {
            char text[512]{};
            ducker::dsp::formatCurve(ducker::dsp::factoryCurve(0), text,
                                     sizeof(text));
            state.key = ducker::plugin::kStateCurve;
            state.label = "Custom curve";
            state.defaultValue = text;
        } else if (index == 2) {
            state.key = ducker::plugin::kStatePreset;
            state.label = "Preset name";
            state.defaultValue = ducker::plugin::kPrograms[0].name;
        }
    }

    String getState(const char* const key) const override {
        if (std::strcmp(key, ducker::plugin::kStateUiScale) == 0)
            return String(uiScale_.load(std::memory_order_relaxed));
        if (std::strcmp(key, ducker::plugin::kStateCurve) == 0) {
            char text[512]{};
            const std::lock_guard<std::mutex> lock(curveMutex_);
            ducker::dsp::formatCurve(curve_, text, sizeof(text));
            return String(text);
        }
        if (std::strcmp(key, ducker::plugin::kStatePreset) == 0) {
            const std::lock_guard<std::mutex> lock(curveMutex_);
            return String(presetName_.c_str());
        }
        return String();
    }

    void setState(const char* const key, const char* const value) override {
        if (std::strcmp(key, ducker::plugin::kStateUiScale) == 0) {
            const int scale = std::atoi(value);
            uiScale_.store(scale >= 150 ? (scale >= 200 ? 200 : 150) : 100,
                           std::memory_order_relaxed);
        } else if (std::strcmp(key, ducker::plugin::kStateCurve) == 0) {
            ducker::dsp::Curve curve;
            if (!ducker::dsp::parseCurve(value, curve))
                return;
            // The host and the editor call this, not the audio thread.
            const std::lock_guard<std::mutex> lock(curveMutex_);
            curve_ = curve;
            dsp_.setCustomCurve(curve_);
        } else if (std::strcmp(key, ducker::plugin::kStatePreset) == 0) {
            const std::lock_guard<std::mutex> lock(curveMutex_);
            presetName_ = value;
        }
    }

    float getParameterValue(const std::uint32_t index) const override {
        if (index >= ducker::plugin::kParameterCount)
            return 0.0f;
        return parameters_[index].load(std::memory_order_relaxed);
    }

    void setParameterValue(const std::uint32_t index,
                           const float value) override {
        if (index >= ducker::plugin::kParameterCount)
            return;
        parameters_[index].store(
            ducker::plugin::clampParameter(index, value),
            std::memory_order_relaxed);
    }

    void activate() override {
        dsp_.setSampleRate(getSampleRate());
        dsp_.reset(parameterSnapshot());
        reportLatency();
    }

    void sampleRateChanged(const double sampleRate) override {
        dsp_.setSampleRate(sampleRate);
        dsp_.reset(parameterSnapshot());
    }

    void run(const float** inputs, float** outputs, const std::uint32_t frames,
             const MidiEvent* const midiEvents,
             const std::uint32_t midiEventCount) override {
        if (outputs == nullptr || outputs[0] == nullptr ||
            outputs[1] == nullptr)
            return;

        dsp_.setParameters(parameterSnapshot());
        reportLatency();

        // Measure only while an editor is open: its counter then changes
        // at least once in each second.
        const std::uint32_t beat =
            meters.heartbeat.load(std::memory_order_relaxed);
        if (beat != lastBeat_) {
            lastBeat_ = beat;
            sinceBeat_ = 0;
        } else if (sinceBeat_ < 0xffffffffu - frames) {
            sinceBeat_ += frames;
        }
        dsp_.setAnalysis(static_cast<double>(sinceBeat_) < getSampleRate());

        dsp_.beginBlock(frames, hostTiming());
        publishMeters();

        const auto channel = [inputs](const std::uint32_t index) {
            return inputs != nullptr && index < DISTRHO_PLUGIN_NUM_INPUTS
                       ? inputs[index]
                       : nullptr;
        };
        const float* const inputLeft = channel(0);
        const float* const inputRight = channel(1);
#ifdef DUCKER_NO_SIDECHAIN
        const float* const detectorLeft = inputLeft;
        const float* const detectorRight = inputRight;
#else
        const float* const detectorLeft = channel(2);
        const float* const detectorRight = channel(3);
#endif

        std::uint32_t nextEvent = 0;
        for (std::uint32_t i = 0; i < frames; ++i) {
            // A note-on with a velocity above 0 starts the curve.
            while (nextEvent < midiEventCount &&
                   midiEvents[nextEvent].frame <= i) {
                const MidiEvent& event = midiEvents[nextEvent++];
                if (event.size == 3 && (event.data[0] & 0xf0) == 0x90 &&
                    event.data[2] > 0)
                    dsp_.trigger();
            }
#ifdef DUCKER_PREVIEW
            // The preview program has no input. It plays a bass drone.
            (void)inputLeft;
            (void)inputRight;
            (void)detectorLeft;
            (void)detectorRight;
            double left = 0.0;
            double right = 0.0;
            previewDrone(left, right);
            const double detectLeft = left;
            const double detectRight = right;
#else
            const double left = inputLeft != nullptr ? inputLeft[i] : 0.0;
            const double right = inputRight != nullptr ? inputRight[i] : left;
            const double detectLeft =
                detectorLeft != nullptr ? detectorLeft[i] : 0.0;
            const double detectRight =
                detectorRight != nullptr ? detectorRight[i] : detectLeft;
#endif
            const ducker::plugin::StereoSample output =
                dsp_.process({left, right}, {detectLeft, detectRight});
            outputs[0][i] = ducker::plugin::safeOutputSample(output.left);
            outputs[1][i] = ducker::plugin::safeOutputSample(output.right);
        }
    }

private:
    static constexpr std::uint32_t kSidechainGroup = 0;

    template <std::size_t Size>
    static void setEnumeration(Parameter& parameter,
                               const std::array<const char*, Size>& names) {
        parameter.enumValues.count = static_cast<std::uint8_t>(Size);
        parameter.enumValues.restrictedMode = true;
        parameter.enumValues.values = new ParameterEnumerationValue[Size];
        for (std::size_t index = 0; index < Size; ++index) {
            parameter.enumValues.values[index].value =
                parameter.ranges.min + static_cast<float>(index);
            parameter.enumValues.values[index].label = names[index];
        }
    }

#ifdef DUCKER_PREVIEW
    // One sample of the preview signal: a drone on the note A at 55 Hz.
    // Each channel has a sine at 55 Hz and three sawtooth waves, two near
    // 55 Hz and one near 110 Hz, through a lowpass filter. The sawtooth
    // waves of the two channels have slightly different frequencies, so the
    // sound moves slowly and is wide above the fundamental.
    void previewDrone(double& left, double& right) noexcept {
#ifdef DUCKER_PREVIEW_SILENT
        // The screenshot build must not play the preview signal.
        left = 0.0;
        right = 0.0;
#else
        static constexpr double kFrequencies[kDroneVoices] = {
            55.0, 54.86, 55.17, 110.21, 55.0, 55.12, 54.81, 109.84};
        static constexpr double kLevels[kDroneVoices / 2] = {0.16, 0.07, 0.07,
                                                             0.04};
        const double sampleRate =
            getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
        // The lowpass filter moves between 180 Hz and 520 Hz in 11 s.
        dronePhase_ += 1.0 / (11.0 * sampleRate);
        dronePhase_ -= std::floor(dronePhase_);
        const double cutoff =
            350.0 + 170.0 * std::sin(6.2831853071795864769 * dronePhase_);
        const double blend =
            1.0 - std::exp(-6.2831853071795864769 * cutoff / sampleRate);
        double sums[2] = {0.0, 0.0};
        for (std::size_t voice = 0; voice < kDroneVoices; ++voice) {
            double& phase = dronePhases_[voice];
            phase += kFrequencies[voice] / sampleRate;
            phase -= std::floor(phase);
            const std::size_t part = voice % (kDroneVoices / 2);
            // The first voice of a channel is the sine.
            const double wave =
                part == 0 ? std::sin(6.2831853071795864769 * phase)
                          : 2.0 * phase - 1.0;
            const std::size_t channel = voice / (kDroneVoices / 2);
            if (part == 0) {
                sums[channel] += kLevels[part] * wave;
            } else {
                droneSaw_[channel] += kLevels[part] * wave;
            }
        }
        for (std::size_t channel = 0; channel < 2; ++channel) {
            droneLow_[channel] += (droneSaw_[channel] - droneLow_[channel]) * blend;
            droneSaw_[channel] = 0.0;
            sums[channel] += droneLow_[channel];
        }
        left = sums[0];
        right = sums[1];
#endif
    }
#endif

    // The tempo and the position of the host, in quarter notes.
    ducker::plugin::Timing hostTiming() const {
        ducker::plugin::Timing timing;
        const TimePosition& time = getTimePosition();
        if (!time.bbt.valid)
            return timing;
        timing.tempo = time.bbt.beatsPerMinute;
        timing.playing = time.playing;
        const double beatType =
            time.bbt.beatType > 0.0f ? time.bbt.beatType : 4.0;
        const double beatsPerBar =
            time.bbt.beatsPerBar > 0.0f ? time.bbt.beatsPerBar : 4.0;
        const double ticksPerBeat =
            time.bbt.ticksPerBeat > 0.0 ? time.bbt.ticksPerBeat : 1920.0;
        const double beats =
            static_cast<double>(time.bbt.bar > 0 ? time.bbt.bar - 1 : 0) *
                beatsPerBar +
            static_cast<double>(time.bbt.beat > 0 ? time.bbt.beat - 1 : 0) +
            time.bbt.tick / ticksPerBeat;
        timing.quarters = beats * 4.0 / beatType;
        return timing;
    }

    void reportLatency() {
        const std::uint32_t latency = dsp_.latency();
        if (latency == reportedLatency_)
            return;
        reportedLatency_ = latency;
        setLatency(latency);
        meters.latency.store(latency, std::memory_order_relaxed);
    }

    void publishMeters() noexcept {
        const auto& in = dsp_.levelIn();
        const auto& out = dsp_.levelOut();
        for (std::size_t bin = 0; bin < ducker::plugin::kLevelBins; ++bin) {
            meters.levelIn[bin].store(in[bin], std::memory_order_relaxed);
            meters.levelOut[bin].store(out[bin], std::memory_order_relaxed);
        }
        meters.playhead.store(static_cast<float>(dsp_.playhead()),
                              std::memory_order_relaxed);
        meters.lowGain.store(static_cast<float>(dsp_.lowGain()),
                             std::memory_order_relaxed);
        meters.highGain.store(static_cast<float>(dsp_.highGain()),
                              std::memory_order_relaxed);
        meters.detector.store(static_cast<float>(dsp_.detectorLevel()),
                              std::memory_order_relaxed);
        meters.tempo.store(static_cast<float>(dsp_.tempo()),
                           std::memory_order_relaxed);
    }

    ducker::plugin::DuckerDSP::Parameters parameterSnapshot() const noexcept {
        ducker::plugin::DuckerDSP::Parameters result{};
        for (std::uint32_t i = 0; i < ducker::plugin::kParameterCount; ++i)
            result[i] = parameters_[i].load(std::memory_order_relaxed);
        return result;
    }

    std::array<std::atomic<float>, ducker::plugin::kParameterCount>
        parameters_;
    ducker::plugin::DuckerDSP dsp_;
    // Guards the curve and the name of the preset.
    mutable std::mutex curveMutex_;
    std::string presetName_ = ducker::plugin::kPrograms[0].name;
    ducker::dsp::Curve curve_ = ducker::dsp::factoryCurve(0);
    std::atomic<int> uiScale_{100};
    std::uint32_t reportedLatency_ = 0;
    std::uint32_t lastBeat_ = 0;
    std::uint32_t sinceBeat_ = 0xffffffffu;
#ifdef DUCKER_PREVIEW
    static constexpr std::size_t kDroneVoices = 8;
    double dronePhases_[kDroneVoices]{};
    double dronePhase_ = 0.0;
    double droneSaw_[2]{};
    double droneLow_[2]{};
#endif

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DuckerPlugin)
};

Plugin* createPlugin() { return new DuckerPlugin(); }

END_NAMESPACE_DISTRHO
