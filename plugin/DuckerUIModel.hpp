#pragma once

// Geometry and text of the editor. Drawing and hit tests call the same
// functions, and tests/ui_model_test.cpp checks them without a window.

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "Parameters.hpp"
#include "curve.h"
#include "ui/UIInteraction.hpp"

namespace ducker::ui {

using Rect = ducker::ui::shared::Rect;
using namespace ducker::plugin;

// From top to bottom: the header, the display with the band column at its
// right, the row of shapes, the controls in four groups, and the status
// line.
inline constexpr float kWidth = 980.0f;
inline constexpr float kHeight = 704.0f;
inline constexpr float kPadding = 28.0f;
inline constexpr float kHeaderY = 28.0f;
inline constexpr float kButton = 32.0f;
inline constexpr float kDisplayY = 80.0f;
inline constexpr float kDisplayHeight = 312.0f;
inline constexpr float kShapeY = 408.0f;
inline constexpr float kShapeHeight = 44.0f;
inline constexpr float kControlsY = 468.0f;
inline constexpr float kContentY = kControlsY + 38.0f;
inline constexpr float kStatusLineY = 659.0f;
inline constexpr float kStatusY = 678.0f;

// The header: the product name at the left, the preset with its two step
// buttons in the centre, the editor size and Bypass at the right.
inline constexpr Rect programPreviousRect() noexcept {
    return {332.0f, kHeaderY, kButton, kButton};
}
inline constexpr Rect programRect() noexcept {
    return {370.0f, kHeaderY, 240.0f, kButton};
}
inline constexpr Rect programNextRect() noexcept {
    return {616.0f, kHeaderY, kButton, kButton};
}
inline constexpr Rect scaleRect() noexcept {
    return {848.0f, kHeaderY, 64.0f, kButton};
}
inline constexpr Rect bypassRect() noexcept {
    return {920.0f, kHeaderY, kButton, kButton};
}

// The display: the curve over one cycle.
inline constexpr Rect displayRect() noexcept {
    return {kPadding, kDisplayY, 740.0f, kDisplayHeight};
}

// The area of the curve inside the display. The left edge is the start of
// the cycle and the top edge is level 1.
inline constexpr Rect plotRect() noexcept {
    return {84.0f, kDisplayY + 40.0f, 668.0f, 236.0f};
}

inline constexpr float plotX(const double position) noexcept {
    const Rect r = plotRect();
    return r.x + r.width * static_cast<float>(position);
}

inline constexpr float plotY(const double level) noexcept {
    const Rect r = plotRect();
    return r.y + r.height * (1.0f - static_cast<float>(level));
}

inline constexpr double plotPosition(const double x) noexcept {
    const Rect r = plotRect();
    const double position = (x - r.x) / r.width;
    return position < 0.0 ? 0.0 : position > 1.0 ? 1.0 : position;
}

inline constexpr double plotLevel(const double y) noexcept {
    const Rect r = plotRect();
    const double level = 1.0 - (y - r.y) / r.height;
    return level < 0.0 ? 0.0 : level > 1.0 ? 1.0 : level;
}

// Snap: a node moves in steps of 1/16 of the cycle and 1/8 of the level.
inline constexpr int kSnapColumns = 16;
inline constexpr int kSnapRows = 8;

inline double snapPosition(const double position) noexcept {
    return std::round(position * kSnapColumns) / kSnapColumns;
}

inline double snapLevel(const double level) noexcept {
    return std::round(level * kSnapRows) / kSnapRows;
}

// The pointer takes a node or a handle inside this distance.
inline constexpr double kGrabRadius = 9.0;

// The node at a point, or -1. When two nodes are at the same place, the
// later one wins: it is the one drawn on top.
inline int nodeAt(const dsp::Curve& curve, const double x,
                  const double y) noexcept {
    int found = -1;
    double best = kGrabRadius * kGrabRadius;
    for (std::size_t i = 0; i < curve.count; ++i) {
        const double dx = x - plotX(curve.nodes[i].x);
        const double dy = y - plotY(curve.nodes[i].y);
        const double distance = dx * dx + dy * dy;
        if (distance <= best) {
            best = distance;
            found = static_cast<int>(i);
        }
    }
    return found;
}

// A line between two nodes has a handle in its middle. A drag of the
// handle bends the line. A line that is short, or flat, has no handle.
inline bool hasHandle(const dsp::Curve& curve,
                      const std::size_t segment) noexcept {
    if (segment + 1 >= curve.count)
        return false;
    const dsp::Node& from = curve.nodes[segment];
    const dsp::Node& to = curve.nodes[segment + 1];
    return to.x - from.x >= 0.06f && std::abs(to.y - from.y) >= 0.05f;
}

struct Point {
    float x;
    float y;
};

inline Point handlePoint(const dsp::Curve& curve,
                         const std::size_t segment) noexcept {
    const double middle = 0.5 * (static_cast<double>(curve.nodes[segment].x) +
                                 curve.nodes[segment + 1].x);
    return {plotX(middle), plotY(dsp::valueAt(curve, middle))};
}

// The line whose handle is at a point, or -1.
inline int handleAt(const dsp::Curve& curve, const double x,
                    const double y) noexcept {
    for (std::size_t segment = 0; segment + 1 < curve.count; ++segment) {
        if (!hasHandle(curve, segment))
            continue;
        const Point p = handlePoint(curve, segment);
        const double dx = x - p.x;
        const double dy = y - p.y;
        if (dx * dx + dy * dy <= kGrabRadius * kGrabRadius)
            return static_cast<int>(segment);
    }
    return -1;
}

// A drag of a handle by this many units is the whole range of the tension.
inline constexpr double kTensionDragHeight = 120.0;

// The tension after a drag of `dy` units. A drag towards the end level of
// the line makes the line reach that level sooner.
inline float dragTension(const float start, const double dy,
                         const bool rising) noexcept {
    const double change = 2.0 * dy / kTensionDragHeight;
    const double value = start + (rising ? change : -change);
    return static_cast<float>(value < -1.0 ? -1.0 : value > 1.0 ? 1.0 : value);
}

// The band column at the right of the display: the high band above the low
// band. The line between them moves with Split.
inline constexpr Rect bandRect() noexcept {
    return {784.0f, kDisplayY, 168.0f, kDisplayHeight};
}
inline constexpr Rect bandColumnRect() noexcept {
    return {800.0f, kDisplayY + 36.0f, 136.0f, 248.0f};
}
inline constexpr float kBandDivider = 26.0f;
inline constexpr float kBandLowMinimum = 50.0f;
inline constexpr float kBandHighMinimum = 70.0f;
// The distance that the line moves over the range of Split.
inline constexpr float kBandTravel =
    248.0f - kBandDivider - kBandLowMinimum - kBandHighMinimum;

inline Rect lowBandRect(const float split) noexcept {
    const Rect column = bandColumnRect();
    const float height =
        kBandLowMinimum +
        kBandTravel * normaliseParameter(kParameterSplit, split);
    return {column.x, column.bottom() - height, column.width, height};
}

inline Rect bandDividerRect(const float split) noexcept {
    const Rect low = lowBandRect(split);
    return {low.x, low.y - kBandDivider, low.width, kBandDivider};
}

inline Rect highBandRect(const float split) noexcept {
    const Rect column = bandColumnRect();
    const Rect divider = bandDividerRect(split);
    return {column.x, column.y, column.width, divider.y - column.y};
}

// Split after a vertical drag of `dy` units in the band column. The line
// follows the pointer.
inline float dragSplit(const float start, const double dy) noexcept {
    return denormaliseParameter(
        kParameterSplit, normaliseParameter(kParameterSplit, start) -
                             static_cast<float>(dy) / kBandTravel);
}

// How much each band is lowered at the bottom of the curve, in percent.
inline float lowDepth(const float depth) noexcept { return depth; }
inline float highDepth(const float depth, const float high) noexcept {
    return depth * high / 100.0f;
}

// The row of factory shapes, and the Snap button at its right.
inline constexpr std::size_t kShapeCount = dsp::kFactoryCurveCount;
inline constexpr float kShapeLeft = 88.0f;
inline constexpr float kShapeGap = 8.0f;
inline constexpr float kShapeWidth =
    (750.0f - (kShapeCount - 1) * kShapeGap) / kShapeCount;

inline constexpr Rect shapeRect(const std::size_t shape) noexcept {
    return {kShapeLeft + static_cast<float>(shape) * (kShapeWidth + kShapeGap),
            kShapeY, kShapeWidth, kShapeHeight};
}
inline constexpr Rect snapRect() noexcept {
    return {852.0f, kShapeY + 6.0f, 100.0f, kButton};
}

// The four groups of controls.
inline constexpr std::size_t kGroupCount = 4;
inline constexpr std::array<const char*, kGroupCount> kGroupCaptions{{
    "TRIGGER",
    "CURVE",
    "BAND",
    "OUTPUT",
}};
inline constexpr std::array<float, kGroupCount> kGroupX{{
    28.0f,
    220.0f,
    472.0f,
    772.0f,
}};
inline constexpr std::array<float, kGroupCount> kGroupWidth{{
    168.0f,
    228.0f,
    276.0f,
    180.0f,
}};

// The knobs, from left to right.
inline constexpr std::size_t kKnobCount = 6;
inline constexpr float kKnobRadius = 22.0f;
inline constexpr float kKnobCell = 76.0f;
inline constexpr std::array<std::uint32_t, kKnobCount> kKnobParameters{{
    kParameterDepth,
    kParameterSmooth,
    kParameterOffset,
    kParameterSplit,
    kParameterHigh,
    kParameterMix,
}};
inline constexpr std::array<const char*, kKnobCount> kKnobCaptions{{
    "DEPTH",
    "SMOOTH",
    "OFFSET",
    "SPLIT",
    "HIGH",
    "MIX",
}};
inline constexpr std::array<float, kKnobCount> kKnobCentres{{
    258.0f,
    334.0f,
    410.0f,
    510.0f,
    586.0f,
    810.0f,
}};

inline constexpr float knobCentreX(const std::size_t slot) noexcept {
    return kKnobCentres[slot];
}
inline constexpr float knobCentreY() noexcept { return kContentY + 56.0f; }
inline constexpr float knobCaptionY() noexcept { return kContentY + 7.0f; }
inline constexpr float knobValueY() noexcept { return kContentY + 106.0f; }

// The position of a parameter in the row of knobs, or -1.
inline constexpr int knobSlot(const std::uint32_t index) noexcept {
    for (std::size_t slot = 0; slot < kKnobCount; ++slot) {
        if (kKnobParameters[slot] == index)
            return static_cast<int>(slot);
    }
    return -1;
}

// The area of one knob with its caption and value. A scroll or a hover in
// it belongs to the knob.
inline constexpr Rect knobRect(const std::size_t slot) noexcept {
    return {knobCentreX(slot) - kKnobCell * 0.5f, kContentY, kKnobCell,
            116.0f};
}

// The text of the value under a knob. A double click on it starts typing.
inline constexpr Rect valueRect(const std::uint32_t index) noexcept {
    const int slot = knobSlot(index);
    if (slot < 0)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    return {knobCentreX(static_cast<std::size_t>(slot)) - 36.0f,
            knobValueY() - 10.0f, 72.0f, 20.0f};
}

// Trigger: three buttons side by side. One of them is on.
inline constexpr std::size_t kTriggerCount = kTriggerNames.size();
inline constexpr Rect triggerRect(const std::size_t trigger) noexcept {
    const float width = kGroupWidth[0] / kTriggerCount;
    return {kGroupX[0] + width * static_cast<float>(trigger), kContentY, width,
            kButton};
}

// The two rows under Trigger. The caption is at the left of the field.
inline constexpr float kRowFieldX = 88.0f;
inline constexpr float kRowFieldWidth = kGroupX[0] + kGroupWidth[0] - kRowFieldX;
// Rate: a click on the arrow at the left end selects the previous value, a
// click on the arrow at the right end the next one. A click between them
// opens the list.
inline constexpr float kRateArrow = 24.0f;
inline constexpr Rect rateRect() noexcept {
    return {kRowFieldX, kContentY + 42.0f, kRowFieldWidth, 28.0f};
}
// Threshold: a drag changes the value. It has an effect with Trigger Audio.
inline constexpr Rect thresholdRect() noexcept {
    return {kRowFieldX, kContentY + 78.0f, kRowFieldWidth, 28.0f};
}

// The step that a click at `x` in the Rate field makes: -1 or +1. 0: the
// click opens the list.
inline constexpr int rateStep(const double x) noexcept {
    const Rect r = rateRect();
    return x < r.x + kRateArrow ? -1 : x > r.right() - kRateArrow ? 1 : 0;
}

// The fields with a caption above them. Mono Low is a switch: a click
// changes it. A click on one of the others opens its list.
inline constexpr std::size_t kFieldCount = 3;
inline constexpr std::array<std::uint32_t, kFieldCount> kFieldParameters{{
    kParameterMonoLow,
    kParameterPhase,
    kParameterMonitor,
}};
inline constexpr std::array<const char*, kFieldCount> kFieldCaptions{{
    "MONO LOW",
    "PHASE",
    "LISTEN",
}};
inline constexpr Rect fieldRect(const std::size_t slot) noexcept {
    switch (slot) {
    case 0:
        return {636.0f, kContentY + 18.0f, 112.0f, kButton};
    case 1:
        return {636.0f, kContentY + 76.0f, 112.0f, kButton};
    default:
        return {860.0f, kContentY + 18.0f, 92.0f, kButton};
    }
}
inline constexpr float fieldCaptionY(const std::size_t slot) noexcept {
    return fieldRect(slot).y - 11.0f;
}

// What a point of the editor belongs to.
enum class Target {
    None,
    Knob,            // a knob or its caption: drag
    Value,           // the value text of a knob: a double click starts typing
    Field,           // a field: a click changes a switch or opens a list
    Rate,            // the Rate field: a click steps or opens the list
    Threshold,       // the Threshold field: drag
    Trigger,         // one of the three Trigger buttons; `parameter` is its value
    Shape,           // a factory shape; `parameter` is its number
    Snap,
    Bypass,
    Scale,
    Program,         // the preset name: a click opens the list
    ProgramPrevious,
    ProgramNext,
    Plot,            // the curve: nodes and handles
    Band,            // the band column: a vertical drag sets Split
};

struct Hit {
    Target target;
    int parameter; // see Target; -1 when the target has none
};

inline constexpr Hit hitTest(const double x, const double y) noexcept {
    if (bypassRect().contains(x, y))
        return {Target::Bypass, static_cast<int>(kParameterBypass)};
    if (scaleRect().contains(x, y))
        return {Target::Scale, -1};
    // The nodes at the edge of the curve reach outside the plot area.
    const Rect plot = plotRect();
    if (programRect().contains(x, y))
        return {Target::Program, -1};
    if (programPreviousRect().contains(x, y))
        return {Target::ProgramPrevious, -1};
    if (programNextRect().contains(x, y))
        return {Target::ProgramNext, -1};
    if (Rect{plot.x - 10.0f, plot.y - 10.0f, plot.width + 20.0f,
             plot.height + 20.0f}
            .contains(x, y))
        return {Target::Plot, -1};
    if (bandColumnRect().contains(x, y))
        return {Target::Band, static_cast<int>(kParameterSplit)};
    for (std::size_t shape = 0; shape < kShapeCount; ++shape) {
        if (shapeRect(shape).contains(x, y))
            return {Target::Shape, static_cast<int>(shape)};
    }
    if (snapRect().contains(x, y))
        return {Target::Snap, -1};
    for (std::size_t trigger = 0; trigger < kTriggerCount; ++trigger) {
        if (triggerRect(trigger).contains(x, y))
            return {Target::Trigger, static_cast<int>(trigger)};
    }
    if (rateRect().contains(x, y))
        return {Target::Rate, static_cast<int>(kParameterRate)};
    if (thresholdRect().contains(x, y))
        return {Target::Threshold, static_cast<int>(kParameterThreshold)};
    for (std::size_t slot = 0; slot < kFieldCount; ++slot) {
        if (fieldRect(slot).contains(x, y))
            return {Target::Field, static_cast<int>(kFieldParameters[slot])};
    }
    for (std::size_t slot = 0; slot < kKnobCount; ++slot) {
        if (!knobRect(slot).contains(x, y))
            continue;
        const auto parameter = static_cast<int>(kKnobParameters[slot]);
        if (valueRect(kKnobParameters[slot]).contains(x, y))
            return {Target::Value, parameter};
        return {Target::Knob, parameter};
    }
    return {Target::None, -1};
}

// The lists. A click on a selector opens its list below it, or above it
// when there is no room below. A list lies over the other controls while it
// is open.
enum Menu : int {
    kMenuNone = 0,
    kMenuProgram,
    kMenuScale,
    kMenuRate,
    kMenuPhase,
    kMenuMonitor
};

inline constexpr float kMenuRowHeight = 24.0f;
inline constexpr float kMenuPadding = 5.0f;
inline constexpr float kMenuGap = 4.0f;
// The editor sizes in percent.
inline constexpr std::array<int, 3> kScaleSteps{{100, 150, 200}};

// The list of presets has the factory programs and then these entries.
enum ProgramAction : int { kProgramOpen = 0, kProgramSave, kProgramActionCount };

inline constexpr int programAction(const int item) noexcept {
    const int action = item - static_cast<int>(kPrograms.size());
    return action >= 0 && action < kProgramActionCount ? action : -1;
}

// The selector that a list belongs to.
inline constexpr Rect menuAnchor(const int menu) noexcept {
    switch (menu) {
    case kMenuProgram:
        return programRect();
    case kMenuScale:
        return scaleRect();
    case kMenuRate:
        return rateRect();
    case kMenuPhase:
        return fieldRect(1);
    case kMenuMonitor:
        return fieldRect(2);
    default:
        return {0.0f, 0.0f, 0.0f, 0.0f};
    }
}

// The parameter that a list sets, or -1.
inline constexpr int menuParameter(const int menu) noexcept {
    switch (menu) {
    case kMenuRate:
        return static_cast<int>(kParameterRate);
    case kMenuPhase:
        return static_cast<int>(kParameterPhase);
    case kMenuMonitor:
        return static_cast<int>(kParameterMonitor);
    default:
        return -1;
    }
}

// The list that a click on the field of a parameter opens, or kMenuNone.
inline constexpr int parameterMenu(const std::uint32_t index) noexcept {
    switch (index) {
    case kParameterRate:
        return kMenuRate;
    case kParameterPhase:
        return kMenuPhase;
    case kParameterMonitor:
        return kMenuMonitor;
    default:
        return kMenuNone;
    }
}

inline constexpr int menuCount(const int menu) noexcept {
    switch (menu) {
    case kMenuScale:
        return static_cast<int>(kScaleSteps.size());
    case kMenuProgram:
        return static_cast<int>(kPrograms.size()) + kProgramActionCount;
    case kMenuRate:
        return static_cast<int>(kRates.size());
    case kMenuPhase:
        return static_cast<int>(kPhaseNames.size());
    case kMenuMonitor:
        return static_cast<int>(kMonitorNames.size());
    default:
        return 0;
    }
}

inline constexpr Rect menuRect(const int menu) noexcept {
    const Rect anchor = menuAnchor(menu);
    const float height =
        2.0f * kMenuPadding +
        kMenuRowHeight * static_cast<float>(menuCount(menu));
    const float below = anchor.bottom() + kMenuGap;
    const bool fits = below + height <= kHeight - 8.0f;
    return {anchor.x, fits ? below : anchor.y - kMenuGap - height,
            anchor.width, height};
}

inline constexpr Rect menuItemRect(const int menu, const int item) noexcept {
    const Rect r = menuRect(menu);
    return {r.x + kMenuPadding,
            r.y + kMenuPadding + kMenuRowHeight * static_cast<float>(item),
            r.width - 2.0f * kMenuPadding, kMenuRowHeight};
}

// The entry of a list at a point, or -1.
inline constexpr int menuItemAt(const int menu, const double x,
                                const double y) noexcept {
    for (int item = 0; item < menuCount(menu); ++item) {
        if (menuItemRect(menu, item).contains(x, y))
            return item;
    }
    return -1;
}

// The value after a click on a switch: the next one, and the first after
// the last.
inline float nextChoice(const std::uint32_t index,
                        const float value) noexcept {
    if (index >= kParameterCount)
        return 0.0f;
    const ParameterSpec& spec = kParameterSpecs[index];
    const float next = clampParameter(index, value) + 1.0f;
    return next > spec.maximum ? spec.minimum : next;
}

inline constexpr int validScale(const int percent) noexcept {
    return percent >= 200 ? 200 : percent >= 150 ? 150 : 100;
}

// A control that has no effect with the current values is dimmed.
inline bool isParameterEnabled(
    const std::uint32_t index,
    const std::array<float, kParameterCount>& values) noexcept {
    const bool split = values[kParameterHigh] < 100.0f ||
                       values[kParameterMonoLow] >= 0.5f;
    switch (index) {
    case kParameterThreshold:
        return static_cast<int>(values[kParameterTrigger]) == kTriggerAudio;
    case kParameterSplit:
    case kParameterPhase:
        // The bands meet at Split only while they get different gains.
        return split;
    default:
        return true;
    }
}

// The text of a parameter value, as the editor shows it.
inline void formatValue(const std::uint32_t index, const float parameter,
                        char* const result, const std::size_t size) noexcept {
    const float value = clampParameter(index, parameter);
    const auto choice = static_cast<std::size_t>(value);
    switch (index) {
    case kParameterDepth:
    case kParameterSmooth:
    case kParameterHigh:
    case kParameterMix:
        std::snprintf(result, size, "%.0f%%", static_cast<double>(value));
        break;
    case kParameterOffset:
        // Zero has no sign.
        if (value > -0.5f && value < 0.5f)
            std::snprintf(result, size, "0 ms");
        else
            std::snprintf(result, size, "%+.0f ms",
                          static_cast<double>(value));
        break;
    case kParameterSplit:
        std::snprintf(result, size, "%.0f Hz", static_cast<double>(value));
        break;
    case kParameterThreshold:
        std::snprintf(result, size, "%.0f dB", static_cast<double>(value));
        break;
    case kParameterRate:
        std::snprintf(result, size, "%s", kRates[choice].name);
        break;
    case kParameterTrigger:
        std::snprintf(result, size, "%s", kTriggerNames[choice]);
        break;
    case kParameterShape:
        std::snprintf(result, size, "%s", kShapeNames[choice]);
        break;
    case kParameterPhase:
        std::snprintf(result, size, "%s", kPhaseNames[choice]);
        break;
    case kParameterMonitor:
        std::snprintf(result, size, "%s", kMonitorNames[choice]);
        break;
    case kParameterMonoLow:
    case kParameterBypass:
        std::snprintf(result, size, "%s", kSwitchNames[choice]);
        break;
    default:
        if (size > 0)
            result[0] = '\0';
        break;
    }
}

// Read a typed value: a number with a point or a comma, then an optional
// unit. "k" multiplies by 1000, so "1.2k" is 1200. Returns false when the
// text has no number. The result is inside the range of the parameter.
inline bool parseValue(const std::uint32_t index, const char* const text,
                       float& result) noexcept {
    if (index >= kParameterCount || text == nullptr)
        return false;
    char buffer[32]{};
    std::size_t length = 0;
    for (const char* c = text; *c != '\0' && length + 1 < sizeof(buffer); ++c)
        buffer[length++] = *c == ',' ? '.' : *c;
    char* end = nullptr;
    const double number = std::strtod(buffer, &end);
    if (end == buffer || !std::isfinite(number))
        return false;
    while (*end == ' ')
        ++end;
    const double scale = (*end == 'k' || *end == 'K') ? 1000.0 : 1.0;
    result = clampParameter(index, static_cast<float>(number * scale));
    return true;
}

// The characters that the value entry accepts.
inline constexpr bool entryCharacter(const unsigned character) noexcept {
    return (character >= '0' && character <= '9') || character == '.' ||
           character == ',' || character == '-' || character == '+' ||
           character == 'k' || character == 'K';
}

// The length of one cycle in milliseconds.
inline double cycleMilliseconds(const float rate, const double tempo) noexcept {
    const auto index =
        static_cast<std::size_t>(clampParameter(kParameterRate, rate));
    return tempo > 0.0 ? kRates[index].quarters * 60000.0 / tempo : 0.0;
}

// The values of the status line.
inline void formatTempo(const double tempo, char* const result,
                        const std::size_t size) noexcept {
    std::snprintf(result, size, "%.1f BPM", tempo);
}

inline void formatCycle(const double milliseconds, char* const result,
                        const std::size_t size) noexcept {
    if (milliseconds >= 1000.0)
        std::snprintf(result, size, "%.2f s", milliseconds / 1000.0);
    else
        std::snprintf(result, size, "%.1f ms", milliseconds);
}

inline void formatLatency(const std::uint32_t samples, const double sampleRate,
                          char* const result, const std::size_t size) noexcept {
    const double milliseconds =
        sampleRate > 0.0 ? 1000.0 * samples / sampleRate : 0.0;
    if (samples == 0)
        std::snprintf(result, size, "0 ms");
    else
        std::snprintf(result, size, "%.0f ms", milliseconds);
}

} // namespace ducker::ui
