#pragma once

// What the processor shows to the editor. The editor reads these values
// directly from the plugin instance. A host that runs the editor in another
// process gives no instance, and the editor then shows no measurements.

#include <array>
#include <atomic>
#include <cstdint>

#include "DistrhoPlugin.hpp"

#include "DuckerDSP.hpp"

namespace ducker::plugin {

struct MeterData {
    using Bins = std::array<std::atomic<float>, kLevelBins>;
    Bins levelIn{};  // peak of the input in each step of the cycle
    Bins levelOut{}; // peak of the output in each step of the cycle
    // The position in the cycle, 0 to 1. -1: the curve waits for a trigger.
    std::atomic<float> playhead{-1.0f};
    std::atomic<float> lowGain{1.0f};
    std::atomic<float> highGain{1.0f};
    // The level of the Audio trigger detector, as a peak value.
    std::atomic<float> detector{0.0f};
    std::atomic<float> tempo{120.0f};
    // The latency in samples.
    std::atomic<std::uint32_t> latency{0};
    // The editor adds 1 on each timer call. The processor measures only
    // while this number changes.
    std::atomic<std::uint32_t> heartbeat{0};
};

class DuckerPluginBase : public DISTRHO_NAMESPACE::Plugin {
public:
    using Plugin::Plugin;
    MeterData meters;
};

// The key of the state that holds the editor size in percent.
inline constexpr const char* kStateUiScale = "ui_scale";
// The key of the state that holds the curve for Shape Custom. See
// formatCurve() in dsp/curve.h.
inline constexpr const char* kStateCurve = "curve";
// The key of the state that holds the name of the preset in use. The text is
// empty after a change of a control.
inline constexpr const char* kStatePreset = "preset";

} // namespace ducker::plugin
