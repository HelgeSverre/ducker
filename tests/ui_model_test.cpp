// The editor model: the geometry, the hit test, the curve handles, and the
// text of the values.

#include <cstring>
#include <vector>

#include "DuckerUIModel.hpp"
#include "check.h"

using namespace ducker::ui;
namespace dsp = ducker::dsp;

namespace {

bool inside(const Rect& inner, const Rect& outer) {
    return inner.x >= outer.x && inner.y >= outer.y &&
           inner.right() <= outer.right() && inner.bottom() <= outer.bottom();
}

bool overlap(const Rect& a, const Rect& b) {
    return a.x < b.right() && b.x < a.right() && a.y < b.bottom() &&
           b.y < a.bottom();
}

std::array<float, kParameterCount> defaults() {
    std::array<float, kParameterCount> values{};
    for (std::uint32_t i = 0; i < kParameterCount; ++i)
        values[i] = kParameterSpecs[i].defaultValue;
    return values;
}

} // namespace

int main() {
    // Every control is inside the window, and no two controls overlap.
    const Rect window{kPadding, 0.0f, kWidth - 2.0f * kPadding, kHeight};
    std::vector<Rect> controls{programPreviousRect(), programRect(),
                               programNextRect(),     scaleRect(),
                               bypassRect(),          displayRect(),
                               bandRect(),            snapRect(),
                               rateRect(),            thresholdRect()};
    for (std::size_t i = 0; i < kShapeCount; ++i)
        controls.push_back(shapeRect(i));
    for (std::size_t i = 0; i < kKnobCount; ++i)
        controls.push_back(knobRect(i));
    for (std::size_t i = 0; i < kFieldCount; ++i)
        controls.push_back(fieldRect(i));
    for (std::size_t i = 0; i < kTriggerCount; ++i)
        controls.push_back(triggerRect(i));
    for (std::size_t a = 0; a < controls.size(); ++a) {
        CHECK(inside(controls[a], window));
        CHECK(controls[a].bottom() <= kStatusLineY);
        for (std::size_t b = a + 1; b < controls.size(); ++b)
            CHECK(!overlap(controls[a], controls[b]));
    }
    CHECK(inside(plotRect(), displayRect()));
    CHECK(inside(bandColumnRect(), bandRect()));
    // The controls of a group are inside the group.
    const auto group = [](const std::size_t index) {
        return Rect{kGroupX[index], kControlsY, kGroupWidth[index],
                    kStatusLineY - kControlsY};
    };
    for (std::size_t i = 0; i < kTriggerCount; ++i)
        CHECK(inside(triggerRect(i), group(0)));
    CHECK(inside(rateRect(), group(0)));
    CHECK(inside(thresholdRect(), group(0)));
    for (const std::size_t slot : {0u, 1u, 2u})
        CHECK(inside(knobRect(slot), group(1)));
    for (const std::size_t slot : {3u, 4u})
        CHECK(inside(knobRect(slot), group(2)));
    CHECK(inside(fieldRect(0), group(2)));
    CHECK(inside(fieldRect(1), group(2)));
    CHECK(inside(knobRect(5), group(3)));
    CHECK(inside(fieldRect(2), group(3)));
    CHECK(kGroupX[3] + kGroupWidth[3] == kWidth - kPadding);
    // The shapes end before the Snap button.
    CHECK(shapeRect(kShapeCount - 1).right() < snapRect().x);
    // Every knob parameter has a slot and a value field.
    for (std::size_t slot = 0; slot < kKnobCount; ++slot) {
        CHECK(knobSlot(kKnobParameters[slot]) == static_cast<int>(slot));
        CHECK(inside(valueRect(kKnobParameters[slot]), knobRect(slot)));
    }
    CHECK(knobSlot(kParameterRate) == -1);

    // The plot: positions and levels map to points and back.
    const Rect plot = plotRect();
    CHECK_NEAR(plotX(0.0), plot.x, 1e-4);
    CHECK_NEAR(plotX(1.0), plot.right(), 1e-3);
    CHECK_NEAR(plotY(1.0), plot.y, 1e-4);
    CHECK_NEAR(plotY(0.0), plot.bottom(), 1e-3);
    CHECK_NEAR(plotPosition(plotX(0.3)), 0.3, 1e-5);
    CHECK_NEAR(plotLevel(plotY(0.7)), 0.7, 1e-5);
    CHECK(plotPosition(plot.x - 50.0) == 0.0);
    CHECK(plotLevel(plot.y - 50.0) == 1.0);
    CHECK_NEAR(snapPosition(0.30), 0.3125, 1e-9);
    CHECK_NEAR(snapLevel(0.70), 0.75, 1e-9);

    // Nodes and handles of the Pump curve.
    const dsp::Curve pump = dsp::factoryCurve(0);
    CHECK(nodeAt(pump, plotX(0.0), plotY(0.0)) == 0);
    CHECK(nodeAt(pump, plotX(0.5) + 3.0, plotY(1.0) + 3.0) == 2);
    CHECK(nodeAt(pump, plotX(0.75), plotY(0.5)) == -1);
    // The line from 0.05 to 0.5 rises: it has a handle. The flat lines do
    // not.
    CHECK(!hasHandle(pump, 0));
    CHECK(hasHandle(pump, 1));
    CHECK(!hasHandle(pump, 2));
    CHECK(!hasHandle(pump, 3));
    const Point handle = handlePoint(pump, 1);
    CHECK_NEAR(handle.x, plotX(0.275), 1e-3);
    CHECK(handleAt(pump, handle.x, handle.y) == 1);
    CHECK(handleAt(pump, plotX(0.75), plotY(0.5)) == -1);
    // A drag towards the end level makes the line reach it sooner: for a
    // line that rises, an upward drag lowers the tension.
    CHECK(dragTension(0.0f, -30.0, true) < 0.0f);
    CHECK(dragTension(0.0f, -30.0, false) > 0.0f);
    CHECK(dragTension(0.0f, -1000.0, true) == -1.0f);
    CHECK(dragTension(0.0f, 1000.0, true) == 1.0f);

    // The band column: the three parts fill it at every Split value.
    for (const float split : {20.0f, 120.0f, 1000.0f}) {
        const Rect column = bandColumnRect();
        const Rect high = highBandRect(split);
        const Rect divider = bandDividerRect(split);
        const Rect low = lowBandRect(split);
        CHECK_NEAR(high.y, column.y, 1e-3);
        CHECK_NEAR(high.bottom(), divider.y, 1e-3);
        CHECK_NEAR(divider.bottom(), low.y, 1e-3);
        CHECK_NEAR(low.bottom(), column.bottom(), 1e-3);
        CHECK(high.height >= kBandHighMinimum - 1e-3f);
        CHECK(low.height >= kBandLowMinimum - 1e-3f);
    }
    CHECK(lowBandRect(1000.0f).height > lowBandRect(20.0f).height);
    // The line follows the pointer: an upward drag raises Split.
    CHECK(dragSplit(120.0f, -20.0) > 120.0f);
    CHECK(dragSplit(120.0f, 20.0) < 120.0f);
    CHECK_NEAR(lowBandRect(dragSplit(120.0f, -20.0)).y,
               lowBandRect(120.0f).y - 20.0f, 0.01);
    CHECK(dragSplit(120.0f, 10000.0) == 20.0f);
    CHECK(highDepth(80.0f, 50.0f) == 40.0f);
    CHECK(lowDepth(80.0f) == 80.0f);

    // The hit test.
    const auto at = [](const Rect& r) {
        return hitTest(r.centreX(), r.centreY());
    };
    CHECK(at(bypassRect()).target == Target::Bypass);
    CHECK(at(scaleRect()).target == Target::Scale);
    CHECK(at(plotRect()).target == Target::Plot);
    // A node at the corner of the plot is still in reach.
    CHECK(hitTest(plot.x - 6.0, plot.bottom() + 6.0).target == Target::Plot);
    CHECK(at(bandColumnRect()).target == Target::Band);
    CHECK(at(snapRect()).target == Target::Snap);
    for (std::size_t i = 0; i < kShapeCount; ++i) {
        CHECK(at(shapeRect(i)).target == Target::Shape);
        CHECK(at(shapeRect(i)).parameter == static_cast<int>(i));
    }
    for (std::size_t i = 0; i < kTriggerCount; ++i) {
        CHECK(at(triggerRect(i)).target == Target::Trigger);
        CHECK(at(triggerRect(i)).parameter == static_cast<int>(i));
    }
    CHECK(at(rateRect()).target == Target::Rate);
    CHECK(at(thresholdRect()).target == Target::Threshold);
    CHECK(at(thresholdRect()).parameter == kParameterThreshold);
    for (std::size_t i = 0; i < kFieldCount; ++i) {
        CHECK(at(fieldRect(i)).target == Target::Field);
        CHECK(at(fieldRect(i)).parameter ==
              static_cast<int>(kFieldParameters[i]));
    }
    for (std::size_t i = 0; i < kKnobCount; ++i) {
        const Hit knob = hitTest(knobCentreX(i), knobCentreY());
        CHECK(knob.target == Target::Knob);
        CHECK(knob.parameter == static_cast<int>(kKnobParameters[i]));
        const Hit text = hitTest(knobCentreX(i), knobValueY());
        CHECK(text.target == Target::Value);
        CHECK(text.parameter == static_cast<int>(kKnobParameters[i]));
    }
    CHECK(hitTest(5.0, 5.0).target == Target::None);
    CHECK(hitTest(kWidth * 0.5, kStatusY).target == Target::None);

    // The Rate field steps down at its left end and up at its right end.
    // Between the ends it opens the list.
    CHECK(rateStep(rateRect().x + 5.0) == -1);
    CHECK(rateStep(rateRect().right() - 5.0) == 1);
    CHECK(rateStep(rateRect().centreX()) == 0);

    // The lists: one entry for each value, inside the window, next to the
    // selector and not over it.
    for (const int menu :
         {kMenuProgram, kMenuScale, kMenuRate, kMenuPhase, kMenuMonitor}) {
        const Rect list = menuRect(menu);
        const Rect anchor = menuAnchor(menu);
        CHECK(menuCount(menu) >= 2);
        CHECK(inside(list, Rect{0.0f, 0.0f, kWidth, kHeight}));
        CHECK(!overlap(list, anchor));
        CHECK(list.x == anchor.x && list.width == anchor.width);
        for (int item = 0; item < menuCount(menu); ++item) {
            const Rect row = menuItemRect(menu, item);
            CHECK(inside(row, list));
            CHECK(menuItemAt(menu, row.centreX(), row.centreY()) == item);
        }
        CHECK(menuItemAt(menu, anchor.centreX(), anchor.centreY()) == -1);
    }
    CHECK(menuCount(kMenuNone) == 0);
    CHECK(menuItemAt(kMenuNone, 100.0, 100.0) == -1);
    // The Rate list has no room below its field, so it opens above it.
    CHECK(menuRect(kMenuRate).bottom() < rateRect().y);
    CHECK(menuRect(kMenuProgram).y > programRect().bottom());
    // The list of presets ends with the two file entries.
    CHECK(menuCount(kMenuProgram) == static_cast<int>(kPrograms.size()) + 2);
    CHECK(programAction(0) == -1);
    CHECK(programAction(static_cast<int>(kPrograms.size()) - 1) == -1);
    CHECK(programAction(static_cast<int>(kPrograms.size())) == kProgramOpen);
    CHECK(programAction(static_cast<int>(kPrograms.size()) + 1) ==
          kProgramSave);
    CHECK(programAction(static_cast<int>(kPrograms.size()) + 2) == -1);
    CHECK(menuCount(kMenuRate) == static_cast<int>(kRates.size()));
    CHECK(menuParameter(kMenuRate) == static_cast<int>(kParameterRate));
    CHECK(menuParameter(kMenuProgram) == -1);
    CHECK(parameterMenu(kParameterPhase) == kMenuPhase);
    CHECK(parameterMenu(kParameterMonitor) == kMenuMonitor);
    CHECK(parameterMenu(kParameterMonoLow) == kMenuNone);

    // A switch selects the next value, and the first after the last.
    CHECK(nextChoice(kParameterMonoLow, 0.0f) == 1.0f);
    CHECK(nextChoice(kParameterMonoLow, 1.0f) == 0.0f);
    CHECK(nextChoice(kParameterPhase, 1.0f) == 0.0f);
    CHECK(nextChoice(kParameterCount, 1.0f) == 0.0f);

    // The editor sizes.
    CHECK(validScale(0) == 100);
    CHECK(validScale(160) == 150);
    CHECK(validScale(900) == 200);

    // Controls without an effect.
    std::array<float, kParameterCount> values = defaults();
    CHECK(!isParameterEnabled(kParameterThreshold, values));
    CHECK(!isParameterEnabled(kParameterSplit, values));
    CHECK(!isParameterEnabled(kParameterPhase, values));
    CHECK(isParameterEnabled(kParameterDepth, values));
    values[kParameterTrigger] = kTriggerAudio;
    CHECK(isParameterEnabled(kParameterThreshold, values));
    values[kParameterHigh] = 50.0f;
    CHECK(isParameterEnabled(kParameterSplit, values));
    values[kParameterHigh] = 100.0f;
    values[kParameterMonoLow] = 1.0f;
    CHECK(isParameterEnabled(kParameterPhase, values));

    // The text of the values.
    char text[40]{};
    const auto format = [&text](const std::uint32_t index, const float value) {
        formatValue(index, value, text, sizeof(text));
        return text;
    };
    CHECK(std::strcmp(format(kParameterDepth, 100.0f), "100%") == 0);
    CHECK(std::strcmp(format(kParameterSmooth, 20.4f), "20%") == 0);
    CHECK(std::strcmp(format(kParameterOffset, 0.0f), "0 ms") == 0);
    CHECK(std::strcmp(format(kParameterOffset, 12.0f), "+12 ms") == 0);
    CHECK(std::strcmp(format(kParameterOffset, -7.0f), "-7 ms") == 0);
    CHECK(std::strcmp(format(kParameterSplit, 120.0f), "120 Hz") == 0);
    CHECK(std::strcmp(format(kParameterThreshold, -24.0f), "-24 dB") == 0);
    CHECK(std::strcmp(format(kParameterRate, 4.0f), "1/4") == 0);
    CHECK(std::strcmp(format(kParameterTrigger, 1.0f), "MIDI") == 0);
    CHECK(std::strcmp(format(kParameterShape, 8.0f), "Custom") == 0);
    CHECK(std::strcmp(format(kParameterPhase, 1.0f), "Linear") == 0);
    CHECK(std::strcmp(format(kParameterMonitor, 1.0f), "Removed") == 0);
    CHECK(std::strcmp(format(kParameterMonoLow, 1.0f), "On") == 0);
    CHECK(std::strcmp(format(kParameterCount, 1.0f), "") == 0);

    // Typed values.
    float value = 0.0f;
    CHECK(parseValue(kParameterSplit, "250", value) && value == 250.0f);
    CHECK(parseValue(kParameterSplit, "0.5k", value) && value == 500.0f);
    CHECK(parseValue(kParameterSplit, "0,5 k", value) && value == 500.0f);
    CHECK(parseValue(kParameterSplit, "99999", value) && value == 1000.0f);
    CHECK(parseValue(kParameterOffset, "-12", value) && value == -12.0f);
    CHECK(parseValue(kParameterDepth, "45%", value) && value == 45.0f);
    CHECK(!parseValue(kParameterDepth, "", value));
    CHECK(!parseValue(kParameterDepth, "abc", value));
    CHECK(!parseValue(kParameterCount, "1", value));
    CHECK(entryCharacter('7') && entryCharacter('-') && entryCharacter('k'));
    CHECK(!entryCharacter('x'));

    // The status line.
    CHECK_NEAR(cycleMilliseconds(4.0f, 120.0), 500.0, 1e-9);
    CHECK_NEAR(cycleMilliseconds(0.0f, 120.0), 2000.0, 1e-9);
    CHECK(cycleMilliseconds(4.0f, 0.0) == 0.0);
    formatTempo(140.0, text, sizeof(text));
    CHECK(std::strcmp(text, "140.0 BPM") == 0);
    formatCycle(428.57, text, sizeof(text));
    CHECK(std::strcmp(text, "428.6 ms") == 0);
    formatCycle(2000.0, text, sizeof(text));
    CHECK(std::strcmp(text, "2.00 s") == 0);
    formatLatency(0, 48000.0, text, sizeof(text));
    CHECK(std::strcmp(text, "0 ms") == 0);
    formatLatency(4608, 48000.0, text, sizeof(text));
    CHECK(std::strcmp(text, "96 ms") == 0);

    return test::result("ui-model");
}
