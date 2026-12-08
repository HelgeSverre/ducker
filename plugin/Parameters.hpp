#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ducker::plugin {

// Hosts store these IDs in sessions. Do not rename, reorder, or remove an
// entry. Add new parameters at the end.
enum ParameterId : std::uint32_t {
    kParameterDepth = 0,
    kParameterSmooth,
    kParameterOffset,
    kParameterRate,
    kParameterTrigger,
    kParameterShape,
    kParameterSplit,
    kParameterHigh,
    kParameterMonoLow,
    kParameterPhase,
    kParameterMix,
    kParameterMonitor,
    kParameterBypass,
    kParameterThreshold,
    kParameterCount
};

struct ParameterSpec {
    const char* name;
    const char* symbol;
    const char* unit;
    float minimum;
    float maximum;
    float defaultValue;
    bool integer;
    bool logarithmic;
    bool automatable;
};

inline constexpr std::array<ParameterSpec, kParameterCount> kParameterSpecs{{
    {"Depth", "depth", "%", 0.0f, 100.0f, 100.0f, false, false, true},
    {"Smooth", "smooth", "%", 0.0f, 100.0f, 20.0f, false, false, true},
    {"Offset", "offset", "ms", -50.0f, 50.0f, 0.0f, false, false, true},
    {"Rate", "rate", "", 0.0f, 11.0f, 4.0f, true, false, true},
    {"Trigger", "trigger", "", 0.0f, 2.0f, 0.0f, true, false, true},
    {"Shape", "shape", "", 0.0f, 8.0f, 0.0f, true, false, true},
    {"Split", "split", "Hz", 20.0f, 1000.0f, 120.0f, false, true, true},
    {"High", "high", "%", 0.0f, 100.0f, 100.0f, false, false, true},
    {"Mono Low", "mono_low", "", 0.0f, 1.0f, 0.0f, true, false, true},
    // A change of Phase changes the latency, so hosts must not automate it.
    {"Phase", "phase", "", 0.0f, 1.0f, 0.0f, true, false, false},
    {"Mix", "mix", "%", 0.0f, 100.0f, 100.0f, false, false, true},
    {"Monitor", "monitor", "", 0.0f, 1.0f, 0.0f, true, false, false},
    // The name and the symbol of Bypass are the ones the plugin framework
    // gives to the parameter with the bypass designation.
    {"Bypass", "dpf_bypass", "", 0.0f, 1.0f, 0.0f, true, false, true},
    {"Threshold", "threshold", "dB", -60.0f, 0.0f, -24.0f, false, false, true},
}};

// The length of one cycle of the curve.
struct Rate {
    const char* name;
    double quarters; // in quarter notes
};

inline constexpr std::array<Rate, 12> kRates{{
    {"1/1", 4.0},
    {"1/2", 2.0},
    {"1/4.", 1.5},
    {"1/2T", 4.0 / 3.0},
    {"1/4", 1.0},
    {"1/8.", 0.75},
    {"1/4T", 2.0 / 3.0},
    {"1/8", 0.5},
    {"1/8T", 1.0 / 3.0},
    {"1/16", 0.25},
    {"1/16T", 1.0 / 6.0},
    {"1/32", 0.125},
}};

// What starts the curve.
// - Sync: the curve repeats and follows the position of the host.
// - MIDI: a note starts the curve. It runs one time.
// - Audio: a signal above Threshold starts the curve. It runs one time.
enum Trigger : int { kTriggerSync = 0, kTriggerMidi, kTriggerAudio };

inline constexpr std::array<const char*, 3> kTriggerNames{{
    "Sync",
    "MIDI",
    "Audio",
}};

// The factory curves, then the curve that the user drew.
enum Shape : int {
    kShapePump = 0,
    kShapeFast,
    kShapeSlow,
    kShapeLinear,
    kShapeGate,
    kShapeHold,
    kShapeDouble,
    kShapeSine,
    kShapeCustom
};

inline constexpr std::array<const char*, 9> kShapeNames{{
    "Pump",
    "Fast",
    "Slow",
    "Linear",
    "Gate",
    "Hold",
    "Double",
    "Sine",
    "Custom",
}};

// - Minimum: no latency. While the two bands get different gains, the whole
//   signal gets the phase shift of an allpass filter.
// - Linear: no phase shift. The plugin reports a latency to the host.
enum Phase : int { kPhaseMinimum = 0, kPhaseLinear };

inline constexpr std::array<const char*, 2> kPhaseNames{{
    "Minimum",
    "Linear",
}};

// What the plugin sends to its output.
// - Output: the processed signal.
// - Removed: the signal that the plugin took away.
enum Monitor : int { kMonitorOutput = 0, kMonitorRemoved };

inline constexpr std::array<const char*, 2> kMonitorNames{{
    "Output",
    "Removed",
}};

inline constexpr std::array<const char*, 2> kSwitchNames{{
    "Off",
    "On",
}};

inline float clampParameter(const std::uint32_t index,
                            const float value) noexcept {
    if (index >= kParameterCount)
        return 0.0f;
    const ParameterSpec& spec = kParameterSpecs[index];
    if (!std::isfinite(value))
        return spec.defaultValue;
    const float clamped = std::clamp(value, spec.minimum, spec.maximum);
    return spec.integer ? std::round(clamped) : clamped;
}

// The position of a value on its control, 0 to 1. Split has a logarithmic
// scale.
inline float normaliseParameter(const std::uint32_t index,
                                const float value) noexcept {
    if (index >= kParameterCount)
        return 0.0f;
    const ParameterSpec& spec = kParameterSpecs[index];
    const float clamped = clampParameter(index, value);
    if (spec.logarithmic)
        return std::log(clamped / spec.minimum) /
               std::log(spec.maximum / spec.minimum);
    return (clamped - spec.minimum) / (spec.maximum - spec.minimum);
}

inline float denormaliseParameter(const std::uint32_t index,
                                  const float position) noexcept {
    if (index >= kParameterCount)
        return 0.0f;
    const ParameterSpec& spec = kParameterSpecs[index];
    const float limited =
        std::isfinite(position) ? std::clamp(position, 0.0f, 1.0f) : 0.0f;
    const float value =
        spec.logarithmic
            ? spec.minimum * std::pow(spec.maximum / spec.minimum, limited)
            : spec.minimum + (spec.maximum - spec.minimum) * limited;
    return clampParameter(index, value);
}

// Factory programs. Each program sets every parameter. A program with Shape
// Custom also has the curve, in the text form of formatCurve() in
// dsp/curve.h. Add new programs at the end: hosts store the program number.
struct Program {
    const char* name;
    std::array<float, kParameterCount> values;
    const char* curve = nullptr;
};

inline constexpr std::array<Program, 16> kPrograms{{
    //                 depth   smooth offs    rate   trig  shape split   high    mono  phase mix     mon   byp   thresh
    {"Classic Pump",  {100.0f, 20.0f, 0.0f,   4.0f,  0.0f, 0.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    // Only the band below Split ducks, and that band is mono.
    {"Sub Duck",      {100.0f, 20.0f, 0.0f,   4.0f,  0.0f, 0.0f, 150.0f, 0.0f,   1.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    {"Clean Sub Duck", {100.0f, 25.0f, 0.0f,  4.0f,  0.0f, 0.0f, 100.0f, 0.0f,   1.0f, 1.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    {"Tight Kick",    {100.0f, 10.0f, 0.0f,   4.0f,  0.0f, 1.0f, 120.0f, 35.0f,  0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    // The duck starts 12 ms before the beat.
    {"Early Duck",    {100.0f, 30.0f, -12.0f, 4.0f,  0.0f, 1.0f, 120.0f, 60.0f,  0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    {"Soft Glue",     {30.0f,  45.0f, 0.0f,   4.0f,  0.0f, 0.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    // The gain stays at zero for a short time and comes back over the whole
    // beat.
    {"Long Tail",     {100.0f, 25.0f, 0.0f,   4.0f,  0.0f, 8.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f},
     "0:0:0;600:0:-2500;10000:10000:0"},
    {"Half Time Swell", {85.0f, 35.0f, 0.0f,  1.0f,  0.0f, 2.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    {"Triplet Pump",  {100.0f, 15.0f, 0.0f,   6.0f,  0.0f, 1.0f, 120.0f, 70.0f,  0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    {"Offbeat Gate",  {100.0f, 15.0f, 0.0f,   4.0f,  0.0f, 4.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    // Open for two sixteenth notes, closed for one, open for one.
    {"Gallop Gate",   {100.0f, 12.0f, 0.0f,   4.0f,  0.0f, 8.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f},
     "0:10000:0;5000:10000:0;5000:0:0;7500:0:0;7500:10000:0;10000:10000:0"},
    // Four steps down in one bar.
    {"Stairs",        {100.0f, 15.0f, 0.0f,   0.0f,  0.0f, 8.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f},
     "0:10000:0;2500:10000:0;2500:7000:0;5000:7000:0;5000:4000:0;7500:4000:0;7500:1000:0;10000:1000:0"},
    // The gain falls over each eighth note.
    {"Saw Chop",      {90.0f,  15.0f, 0.0f,   7.0f,  0.0f, 8.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f},
     "0:10000:3000;10000:0:0"},
    {"Tremolo",       {60.0f,  10.0f, 0.0f,   9.0f,  0.0f, 7.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    {"Kick Follower", {100.0f, 20.0f, 0.0f,   4.0f,  2.0f, 5.0f, 120.0f, 50.0f,  0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
    {"Note Duck",     {100.0f, 20.0f, 0.0f,   5.0f,  1.0f, 0.0f, 120.0f, 100.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, -24.0f}},
}};

} // namespace ducker::plugin
