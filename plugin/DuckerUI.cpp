#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "DuckerShared.hpp"
#include "DuckerUIModel.hpp"
#include "Parameters.hpp"
#include "Presets.hpp"
#include "curve.h"
#include "linear_phase.h"
#include "ui/UIComponents.hpp"

START_NAMESPACE_DISTRHO

namespace {

namespace model = ducker::ui;
namespace curves = ducker::dsp;
using namespace ducker::plugin;
using namespace ducker::ui::shared;
using Rect = ducker::ui::shared::Rect;

// The measurements that the editor draws. `live` is false when the host
// gives no access to the plugin instance.
struct Meters {
    std::array<float, kLevelBins> levelIn{};
    std::array<float, kLevelBins> levelOut{};
    float playhead = -1.0f;
    float tempo = 120.0f;
    std::uint32_t latency = 0;
    bool live = false;
};

// A typed value. It belongs to one parameter, or to none.
struct Entry {
    int parameter = -1;
    char text[16]{};
    std::size_t length = 0;

    bool active() const noexcept { return parameter >= 0; }
    void begin(const int index) noexcept {
        parameter = index;
        length = 0;
        text[0] = 0;
    }
    void end() noexcept { parameter = -1; }
    void add(const char character) noexcept {
        if (length + 1 < sizeof(text)) {
            text[length++] = character;
            text[length] = 0;
        }
    }
    void erase() noexcept {
        if (length > 0)
            text[--length] = 0;
    }
};

// What the pointer drags in the display.
struct CurveDrag {
    enum class Kind { None, Node, Handle, Band };
    Kind kind = Kind::None;
    std::size_t index = 0; // the node, or the line of the handle
    double startY = 0.0;
    float startValue = 0.0f; // the tension, or Split
    bool rising = true;

    bool active() const noexcept { return kind != Kind::None; }
};

// The curve is drawn with this many straight pieces.
constexpr int kCurveSteps = 334;

} // namespace

class DuckerUI final : public ducker::ui::shared::Canvas {
public:
    DuckerUI()
        : Canvas(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT,
                 model::kWidth, model::kHeight) {
        for (std::uint32_t i = 0; i < kParameterCount; ++i)
            parameters_[i] = kParameterSpecs[i].defaultValue;

        // The plugin instance, when the host runs the editor in the process
        // of the plugin.
        if (void* const instance = getPluginInstancePointer())
            source_ = &static_cast<DuckerPluginBase*>(
                           static_cast<Plugin*>(instance))
                           ->meters;
    }

protected:
    void parameterChanged(const std::uint32_t index,
                          const float value) override {
        if (index >= kParameterCount)
            return;
        const float clamped = clampParameter(index, value);
        if (parameters_[index] == clamped)
            return;
        parameters_[index] = clamped;
        repaint();
    }

    void programLoaded(const std::uint32_t index) override {
        if (index >= kPrograms.size())
            return;
        for (std::uint32_t i = 0; i < kParameterCount; ++i) {
            if (i != kParameterBypass)
                parameters_[i] = kPrograms[index].values[i];
        }
        custom_ = programCurve(kPrograms[index]);
        presetName_ = kPrograms[index].name;
        repaint();
    }

    void stateChanged(const char* const key, const char* const value) override {
        if (std::strcmp(key, kStateUiScale) == 0) {
            applyScale(model::validScale(std::atoi(value)));
        } else if (std::strcmp(key, kStateCurve) == 0) {
            // A drag owns the curve until it ends.
            if (!curveDrag_.active() && curves::parseCurve(value, custom_))
                repaint();
        } else if (std::strcmp(key, kStatePreset) == 0) {
            presetName_ = value;
            repaint();
        }
    }

    // The user selected a file in the file window, or closed the window
    // (null).
    void uiFileBrowserSelected(const char* const filename) override {
        if (filename == nullptr || filename[0] == '\0')
            return;
        if (savingPreset_)
            savePreset(filename);
        else
            openPreset(filename);
        repaint();
    }

    void sampleRateChanged(double) override { repaint(); }

    // The editor draws again only when the picture changes: while the
    // playhead moves, or after a value of the status line changed.
    void onIdle() override {
        if (capturing())
            return;
        if (source_ != nullptr)
            source_->heartbeat.fetch_add(1, std::memory_order_relaxed);
        const Meters next = readMeters();
        const bool changed =
            next.playhead != meters_.playhead ||
            next.latency != meters_.latency ||
            std::abs(next.tempo - meters_.tempo) > 0.05f;
        meters_ = next;
        if (changed)
            repaint();
    }

    void onNanoDisplay() override {
        beginLogicalFrame();
        drawSurface();
        drawHeader();
        drawDisplay();
        drawBands();
        drawShapes();
        drawTriggerGroup();
        for (std::size_t slot = 0; slot < model::kKnobCount; ++slot)
            drawKnobControl(slot);
        for (std::size_t slot = 0; slot < model::kFieldCount; ++slot)
            drawFieldControl(slot);
        drawGroupTitles();
        drawStatusLine();
        drawMenu();
        endLogicalFrame();
    }

    bool onMouse(const MouseEvent& event) override {
        if (event.button != 1)
            return false;
        const double x = logicalX(event.pos.getX());
        const double y = logicalY(event.pos.getY());
        if (!event.press)
            return endDrags();

        // A click with a list open selects an entry or closes the list.
        notice_.clear();
        if (menu_ != model::kMenuNone) {
            const int menu = menu_;
            const int item = model::menuItemAt(menu, x, y);
            closeMenu();
            if (item >= 0)
                selectMenuItem(menu, item);
            return true;
        }

        const model::Hit hit = model::hitTest(x, y);
        // A click outside the value field takes the typed value.
        if (entry_.active() &&
            !(hit.target == model::Target::Value &&
              hit.parameter == entry_.parameter))
            commitEntry();

        const bool doubleClick =
            hit.target == lastClickTarget_ &&
            hit.parameter == lastClickParameter_ && event.time != 0 &&
            lastClickTime_ != 0 && event.time - lastClickTime_ <= 350;
        lastClickTarget_ = hit.target;
        lastClickParameter_ = hit.parameter;
        lastClickTime_ = event.time;
        const bool fine = (event.mod & DGL_NAMESPACE::kModifierShift) != 0;

        switch (hit.target) {
        case model::Target::None:
            return false;
        case model::Target::Bypass:
        case model::Target::Field: {
            const auto index = static_cast<std::uint32_t>(hit.parameter);
            const int menu = model::parameterMenu(index);
            if (menu != model::kMenuNone)
                openMenu(menu);
            else
                setParameter(index,
                             model::nextChoice(index, parameters_[index]));
            return true;
        }
        case model::Target::Rate: {
            const int step = model::rateStep(x);
            if (step == 0)
                openMenu(model::kMenuRate);
            else
                setParameter(kParameterRate, parameters_[kParameterRate] +
                                                 static_cast<float>(step));
            return true;
        }
        case model::Target::Trigger:
            setParameter(kParameterTrigger, static_cast<float>(hit.parameter));
            return true;
        case model::Target::Shape:
            setParameter(kParameterShape, static_cast<float>(hit.parameter));
            return true;
        case model::Target::Snap:
            snap_ = !snap_;
            repaint();
            return true;
        case model::Target::Scale:
            openMenu(model::kMenuScale);
            return true;
        case model::Target::Program:
            openMenu(model::kMenuProgram);
            return true;
        case model::Target::ProgramNext:
            loadProgramStep(1);
            return true;
        case model::Target::ProgramPrevious:
            loadProgramStep(-1);
            return true;
        case model::Target::Plot:
            if (doubleClick)
                lastClickParameter_ = -2;
            pressPlot(x, y, doubleClick, fine);
            return true;
        case model::Target::Band:
            curveDrag_ = {CurveDrag::Kind::Band, 0, y,
                          parameters_[kParameterSplit], true};
            editParameter(kParameterSplit, true);
            repaint();
            return true;
        case model::Target::Threshold:
        case model::Target::Value:
        case model::Target::Knob:
            break;
        }

        const auto index = static_cast<std::uint32_t>(hit.parameter);
        focused_ = hit.parameter;
        if (doubleClick) {
            lastClickParameter_ = -2;
            if (hit.target == model::Target::Value) {
                entry_.begin(hit.parameter);
            } else {
                setParameter(index, kParameterSpecs[index].defaultValue);
            }
            repaint();
            return true;
        }
        if (entry_.active())
            return true;
        // A drag moves the position of the knob, so Split changes in equal
        // steps of pitch.
        drag_.begin(hit.parameter, x, y,
                    normaliseParameter(index, parameters_[index]));
        editParameter(index, true);
        repaint();
        return true;
    }

    bool onMotion(const MotionEvent& event) override {
        if (capturing())
            return false;
        const double x = logicalX(event.pos.getX());
        const double y = logicalY(event.pos.getY());
        const bool fine = (event.mod & DGL_NAMESPACE::kModifierShift) != 0;
        if (menu_ != model::kMenuNone) {
            const int item = model::menuItemAt(menu_, x, y);
            if (item != hoveredItem_) {
                hoveredItem_ = item;
                repaint();
            }
            return true;
        }
        if (drag_.active()) {
            const auto index = static_cast<std::uint32_t>(drag_.parameter());
            setParameter(index,
                         denormaliseParameter(
                             index, drag_.valueAt(x, y, 0.0f, 1.0f,
                                                  fine ? 800.0 : 200.0)),
                         false);
            return true;
        }
        if (curveDrag_.active()) {
            dragCurve(x, y, fine);
            return true;
        }
        const model::Hit next = model::hitTest(x, y);
        int node = -1;
        int handle = -1;
        if (next.target == model::Target::Plot) {
            const curves::Curve curve = shownCurve();
            node = model::nodeAt(curve, x, y);
            if (node < 0)
                handle = model::handleAt(curve, x, y);
        }
        if (next.target != hovered_.target ||
            next.parameter != hovered_.parameter || node != hoveredNode_ ||
            handle != hoveredHandle_) {
            hovered_ = next;
            hoveredNode_ = node;
            hoveredHandle_ = handle;
            repaint();
        }
        return next.target != model::Target::None;
    }

    bool onScroll(const ScrollEvent& event) override {
        // A scroll does not reach the controls under an open list.
        if (menu_ != model::kMenuNone)
            return true;
        const model::Hit hit = model::hitTest(logicalX(event.pos.getX()),
                                              logicalY(event.pos.getY()));
        int parameter = -1;
        switch (hit.target) {
        case model::Target::Knob:
        case model::Target::Value:
        case model::Target::Threshold:
        case model::Target::Rate:
        case model::Target::Band:
            parameter = hit.parameter;
            break;
        case model::Target::Shape:
            parameter = kParameterShape;
            break;
        default:
            return false;
        }
        const auto index = static_cast<std::uint32_t>(parameter);
        const bool fine = (event.mod & DGL_NAMESPACE::kModifierShift) != 0;
        const bool integer = kParameterSpecs[index].integer;
        // A list steps once for a full notch of the wheel.
        const double delta =
            event.delta.getY() * (integer ? 0.5 : 1.0) * (fine ? 0.25 : 1.0);
        const float steps = scroll_.steps(parameter, delta, integer);
        if (hit.target == model::Target::Knob ||
            hit.target == model::Target::Value) {
            if (focused_ != parameter) {
                focused_ = parameter;
                repaint();
            }
        }
        if (steps != 0.0f)
            nudge(index, steps);
        return true;
    }

    bool onKeyboard(const KeyboardEvent& event) override {
        if (entry_.active()) {
            // The value field takes every key, so a host shortcut does not
            // run while the user types.
            if (!event.press)
                return true;
            if (event.key == DGL_NAMESPACE::kKeyEnter) {
                commitEntry();
            } else if (event.key == DGL_NAMESPACE::kKeyEscape) {
                entry_.end();
            } else if (event.key == DGL_NAMESPACE::kKeyBackspace ||
                       event.key == DGL_NAMESPACE::kKeyDelete) {
                entry_.erase();
            }
            repaint();
            return true;
        }
        if (menu_ != model::kMenuNone) {
            if (event.press && event.key == DGL_NAMESPACE::kKeyEscape)
                closeMenu();
            return true;
        }
        if (!event.press || focused_ < 0)
            return false;
        float steps = 0.0f;
        switch (event.key) {
        case DGL_NAMESPACE::kKeyUp:
        case DGL_NAMESPACE::kKeyRight:
            steps = 1.0f;
            break;
        case DGL_NAMESPACE::kKeyDown:
        case DGL_NAMESPACE::kKeyLeft:
            steps = -1.0f;
            break;
        default:
            return false;
        }
        const auto index = static_cast<std::uint32_t>(focused_);
        if ((event.mod & DGL_NAMESPACE::kModifierShift) != 0 &&
            !kParameterSpecs[index].integer)
            steps *= 10.0f;
        nudge(index, steps);
        return true;
    }

    bool onCharacterInput(const CharacterInputEvent& event) override {
        if (!entry_.active())
            return false;
        if (model::entryCharacter(event.character)) {
            entry_.add(static_cast<char>(event.character));
            repaint();
        }
        return true;
    }

#ifdef DUCKER_UI_CAPTURE
    std::size_t captureStateCount() const override { return 6; }
    const char* captureStateName(const std::size_t state) const override {
        switch (state) {
        case 0:
            return "ducker";
        case 1:
            return "ducker-bands";
        case 2:
            return "ducker-custom";
        case 3:
            return "ducker-audio";
        case 4:
            return "ducker-list";
        default:
            return "ducker-presets";
        }
    }
    void applyCaptureState(const std::size_t state) override {
        for (std::uint32_t i = 0; i < kParameterCount; ++i)
            parameters_[i] = kParameterSpecs[i].defaultValue;
        hovered_ = {model::Target::None, -1};
        hoveredNode_ = -1;
        hoveredHandle_ = -1;
        focused_ = -1;
        snap_ = true;
        entry_.end();
        menu_ = model::kMenuNone;
        hoveredItem_ = -1;
        notice_.clear();
        presetName_ = state == 1 || state == 2
                          ? ""
                          : state == 3 ? kPrograms[14].name : kPrograms[0].name;
        custom_ = curves::factoryCurve(0);
        float playhead = 0.325f;
        float tempo = 140.0f;
        if (state == 1) {
            // The two bands get different gains, and the low band is mono.
            parameters_[kParameterHigh] = 35.0f;
            parameters_[kParameterMonoLow] = 1.0f;
        } else if (state == 2) {
            // A curve that the user drew, started by a note, linear phase.
            parameters_[kParameterShape] = kShapeCustom;
            parameters_[kParameterTrigger] = kTriggerMidi;
            parameters_[kParameterRate] = 1.0f;
            parameters_[kParameterPhase] = kPhaseLinear;
            parameters_[kParameterHigh] = 60.0f;
            parameters_[kParameterSplit] = 300.0f;
            parameters_[kParameterDepth] = 80.0f;
            custom_ = curves::makeCurve({{0.0f, 0.0f, 0.0f},
                                         {0.0625f, 0.0f, -0.6f},
                                         {0.3125f, 0.75f, 0.0f},
                                         {0.5f, 0.75f, 0.0f},
                                         {0.5f, 0.25f, -0.5f},
                                         {0.8125f, 1.0f, 0.0f},
                                         {1.0f, 1.0f, 0.0f}});
            hoveredNode_ = 2;
            playhead = 0.62f;
            tempo = 120.0f;
        } else if (state == 3) {
            // The Audio trigger, the Removed monitor, and a typed value.
            for (std::uint32_t i = 0; i < kParameterCount; ++i)
                parameters_[i] = kPrograms[14].values[i];
            parameters_[kParameterMonitor] = kMonitorRemoved;
            parameters_[kParameterOffset] = 12.0f;
            parameters_[kParameterSmooth] = 45.0f;
            snap_ = false;
            playhead = 0.44f;
            tempo = 128.0f;
            entry_.begin(kParameterMix);
            entry_.add('8');
            entry_.add('0');
        } else if (state == 4) {
            // The list of Rate is open.
            menu_ = model::kMenuRate;
            hoveredItem_ = 7;
        } else if (state == 5) {
            // The list of presets is open.
            menu_ = model::kMenuProgram;
            hoveredItem_ = 6;
        }
        meters_ = demoMeters(playhead, tempo, state == 2 ? 4608u : 0u);
    }

    // The screenshot build has no signal. It shows a fixed input level
    // that the curve of the state lowers.
    Meters demoMeters(const float playhead, const float tempo,
                      const std::uint32_t latency) const {
        Meters result;
        result.live = true;
        result.playhead = playhead;
        result.tempo = tempo;
        result.latency = latency;
        const curves::Curve curve = shownCurve();
        const float depth = parameters_[kParameterDepth] / 100.0f;
        const bool removed =
            static_cast<int>(parameters_[kParameterMonitor]) == kMonitorRemoved;
        for (std::size_t bin = 0; bin < kLevelBins; ++bin) {
            const double i = static_cast<double>(bin);
            const double in =
                0.5 + 0.5 * std::abs(std::sin(i * 1.7) * std::cos(i * 0.37));
            const double level = curves::valueAt(
                curve, (i + 0.5) / static_cast<double>(kLevelBins));
            const double gain = 1.0 - depth * (1.0 - level);
            result.levelIn[bin] = static_cast<float>(in);
            result.levelOut[bin] =
                static_cast<float>(in * (removed ? 1.0 - gain : gain));
        }
        return result;
    }
#endif

private:
    bool enabled(const std::uint32_t index) const noexcept {
        return model::isParameterEnabled(index, parameters_);
    }

    // The curve that the plugin plays: a factory curve, or the curve that
    // the user drew.
    curves::Curve shownCurve() const noexcept {
        const int shape = static_cast<int>(parameters_[kParameterShape]);
        return shape == kShapeCustom ? custom_ : curves::factoryCurve(shape);
    }

    void setParameter(const std::uint32_t index, const float value,
                      const bool bracketEdit = true) {
        const float clamped = clampParameter(index, value);
        if (clamped == parameters_[index])
            return;
        if (bracketEdit)
            editParameter(index, true);
        parameters_[index] = clamped;
        setParameterValue(index, clamped);
        if (bracketEdit)
            editParameter(index, false);
        // The settings are no longer those of the preset.
        if (presetHolds(index))
            clearPresetName();
        repaint();
    }

    // One step is 1 % of the travel of a control.
    void nudge(const std::uint32_t index, const float steps) {
        if (kParameterSpecs[index].integer) {
            setParameter(index, parameters_[index] + steps);
            return;
        }
        setParameter(index,
                     denormaliseParameter(
                         index, normaliseParameter(index, parameters_[index]) +
                                    steps / 100.0f));
    }

    // Send the curve that the user drew to the plugin.
    void storeCurve() {
        char text[512]{};
        curves::formatCurve(custom_, text, sizeof(text));
        setState(kStateCurve, text);
        if (static_cast<int>(parameters_[kParameterShape]) == kShapeCustom)
            clearPresetName();
    }

    void setPresetName(const std::string& name) {
        presetName_ = name;
        setState(kStatePreset, presetName_.c_str());
    }

    void clearPresetName() {
        if (applyingPreset_ || presetName_.empty())
            return;
        setPresetName("");
    }

    // Set every parameter and the curve of a preset. Bypass and Listen stay
    // as they are.
    void applyPreset(const Preset& preset) {
        applyingPreset_ = true;
        for (std::uint32_t i = 0; i < kParameterCount; ++i) {
            if (presetHolds(i))
                setParameter(i, preset.values[i]);
        }
        custom_ = preset.curve;
        storeCurve();
        applyingPreset_ = false;
        setPresetName(preset.name);
        repaint();
    }

    // The settings of the editor as a preset.
    Preset currentPreset(const std::string& name) const {
        Preset preset;
        preset.name = name;
        for (std::uint32_t i = 0; i < kParameterCount; ++i)
            preset.values[i] = presetHolds(i) ? parameters_[i]
                                              : kParameterSpecs[i].defaultValue;
        const int shape = static_cast<int>(parameters_[kParameterShape]);
        preset.curve =
            shape == kShapeCustom ? custom_ : curves::factoryCurve(shape);
        return preset;
    }

    // Show the file window of the system. uiFileBrowserSelected() gets the
    // result.
    void showPresetFiles(const bool saving) {
        savingPreset_ = saving;
        const std::string name =
            (presetName_.empty() ? std::string("Preset") : presetName_) +
            kPresetExtension;
        FileBrowserOptions options;
        options.saving = saving;
        options.title = saving ? "Save preset" : "Open preset";
        if (saving)
            options.defaultName = name.c_str();
        if (!openFileBrowser(options))
            notice_ = "NO FILE WINDOW IN THIS HOST";
    }

    void savePreset(const char* const chosen) {
        const std::string filename = presetFileName(chosen);
        const std::string title = fileTitle(filename);
        if (!writePresetFile(filename.c_str(), currentPreset(title))) {
            notice_ = "COULD NOT SAVE THE PRESET";
            return;
        }
        setPresetName(title);
    }

    void openPreset(const char* const filename) {
        Preset preset;
        if (!readPresetFile(filename, preset)) {
            notice_ = "THE FILE IS NOT A DUCKER PRESET";
            return;
        }
        if (preset.name.empty())
            preset.name = fileTitle(filename);
        applyPreset(preset);
    }

    void loadProgramStep(const int step) {
        const int count = static_cast<int>(kPrograms.size());
        const int current = programIndex(presetName_.c_str());
        const int next = current < 0 ? (step > 0 ? 0 : count - 1)
                                     : (current + step + count) % count;
        applyPreset(programPreset(kPrograms[static_cast<std::size_t>(next)]));
    }

    // An edit of a factory curve makes a copy of it and selects Custom.
    void beginCurveEdit() {
        const int shape = static_cast<int>(parameters_[kParameterShape]);
        if (shape == kShapeCustom)
            return;
        custom_ = curves::factoryCurve(shape);
        storeCurve();
        setParameter(kParameterShape, kShapeCustom);
    }

    void pressPlot(const double x, const double y, const bool doubleClick,
                   const bool fine) {
        const curves::Curve curve = shownCurve();
        const int node = model::nodeAt(curve, x, y);
        if (node >= 0) {
            beginCurveEdit();
            const auto index = static_cast<std::size_t>(node);
            // A double click removes a node.
            if (doubleClick) {
                if (curves::removeNode(custom_, index))
                    storeCurve();
                hoveredNode_ = -1;
            } else {
                curveDrag_ = {CurveDrag::Kind::Node, index, y, 0.0f, true};
            }
            repaint();
            return;
        }
        const int handle = model::handleAt(curve, x, y);
        if (handle >= 0) {
            beginCurveEdit();
            const auto segment = static_cast<std::size_t>(handle);
            // A double click makes the line straight.
            if (doubleClick) {
                custom_.nodes[segment].tension = 0.0f;
                storeCurve();
            } else {
                curveDrag_ = {CurveDrag::Kind::Handle, segment, y,
                              custom_.nodes[segment].tension,
                              custom_.nodes[segment + 1].y >=
                                  custom_.nodes[segment].y};
            }
            repaint();
            return;
        }
        // A double click on an empty place adds a node there.
        if (!doubleClick || !model::plotRect().contains(x, y))
            return;
        beginCurveEdit();
        double position = model::plotPosition(x);
        double level = model::plotLevel(y);
        if (snap_ && !fine) {
            position = model::snapPosition(position);
            level = model::snapLevel(level);
        }
        const int added =
            curves::insertNode(custom_, static_cast<float>(position),
                               static_cast<float>(level));
        if (added >= 0) {
            storeCurve();
            hoveredNode_ = added;
        }
        repaint();
    }

    void dragCurve(const double x, const double y, const bool fine) {
        switch (curveDrag_.kind) {
        case CurveDrag::Kind::Node: {
            double position = model::plotPosition(x);
            double level = model::plotLevel(y);
            // Shift moves the node without the snap.
            if (snap_ && !fine) {
                position = model::snapPosition(position);
                level = model::snapLevel(level);
            }
            curves::moveNode(custom_, curveDrag_.index,
                             static_cast<float>(position),
                             static_cast<float>(level));
            storeCurve();
            break;
        }
        case CurveDrag::Kind::Handle:
            custom_.nodes[curveDrag_.index].tension = model::dragTension(
                curveDrag_.startValue,
                (y - curveDrag_.startY) * (fine ? 0.25 : 1.0),
                curveDrag_.rising);
            storeCurve();
            break;
        case CurveDrag::Kind::Band:
            setParameter(kParameterSplit,
                         model::dragSplit(curveDrag_.startValue,
                                          (y - curveDrag_.startY) *
                                              (fine ? 0.25 : 1.0)),
                         false);
            break;
        case CurveDrag::Kind::None:
            break;
        }
        repaint();
    }

    bool endDrags() {
        if (drag_.active()) {
            editParameter(static_cast<std::uint32_t>(drag_.parameter()), false);
            drag_.end();
            repaint();
            return true;
        }
        if (curveDrag_.active()) {
            if (curveDrag_.kind == CurveDrag::Kind::Band)
                editParameter(kParameterSplit, false);
            curveDrag_.kind = CurveDrag::Kind::None;
            repaint();
            return true;
        }
        return false;
    }

    void commitEntry() {
        if (!entry_.active())
            return;
        const auto index = static_cast<std::uint32_t>(entry_.parameter);
        float value = 0.0f;
        if (model::parseValue(index, entry_.text, value))
            setParameter(index, value);
        entry_.end();
        repaint();
    }

    void openMenu(const int menu) {
        menu_ = menu;
        hoveredItem_ = -1;
        hovered_ = {model::Target::None, -1};
        repaint();
    }

    void closeMenu() {
        menu_ = model::kMenuNone;
        hoveredItem_ = -1;
        repaint();
    }

    void selectMenuItem(const int menu, const int item) {
        if (menu == model::kMenuProgram) {
            const int action = model::programAction(item);
            if (action < 0)
                applyPreset(
                    programPreset(kPrograms[static_cast<std::size_t>(item)]));
            else
                showPresetFiles(action == model::kProgramSave);
        } else if (menu == model::kMenuScale) {
            setScale(model::kScaleSteps[static_cast<std::size_t>(item)]);
        } else {
            const int parameter = model::menuParameter(menu);
            if (parameter >= 0)
                setParameter(static_cast<std::uint32_t>(parameter),
                             static_cast<float>(item));
        }
    }

    // The entry of a list that is in use now.
    int menuSelection(const int menu) const noexcept {
        if (menu == model::kMenuProgram)
            return programIndex(presetName_.c_str());
        if (menu == model::kMenuScale) {
            for (std::size_t i = 0; i < model::kScaleSteps.size(); ++i) {
                if (model::kScaleSteps[i] == scale_)
                    return static_cast<int>(i);
            }
            return -1;
        }
        const int parameter = model::menuParameter(menu);
        return parameter < 0
                   ? -1
                   : static_cast<int>(
                         parameters_[static_cast<std::size_t>(parameter)]);
    }

    void menuItemText(const int menu, const int item, char* const text,
                      const std::size_t size) const {
        if (menu == model::kMenuProgram) {
            const int action = model::programAction(item);
            std::snprintf(text, size, "%s",
                          action == model::kProgramOpen   ? "Open\xE2\x80\xA6"
                          : action == model::kProgramSave ? "Save\xE2\x80\xA6"
                          : kPrograms[static_cast<std::size_t>(item)].name);
        } else if (menu == model::kMenuScale) {
            std::snprintf(text, size, "%d%%",
                          model::kScaleSteps[static_cast<std::size_t>(item)]);
        } else {
            model::formatValue(
                static_cast<std::uint32_t>(model::menuParameter(menu)),
                static_cast<float>(item), text, size);
        }
    }

    // The user selected a size: keep it in the plugin state and apply it.
    void setScale(const int percent) {
        char value[8]{};
        std::snprintf(value, sizeof(value), "%d", percent);
        setState(kStateUiScale, value);
        applyScale(percent);
    }

    void applyScale(const int percent) {
        if (percent == scale_ || capturing())
            return;
        // The window size is in pixels. The number of pixels for one unit
        // comes from the current size, because the window can be on a
        // display with another scale than the one it opened on.
        const double pixels =
            static_cast<double>(getWidth()) / (model::kWidth * scale_ / 100.0);
        scale_ = percent;
        const double factor = pixels * percent / 100.0;
        setSize(static_cast<uint>(model::kWidth * factor + 0.5),
                static_cast<uint>(model::kHeight * factor + 0.5));
        repaint();
    }

    double hostSampleRate() const {
#ifdef DUCKER_UI_CAPTURE
        // A screenshot must not depend on the audio device of the machine.
        return 48000.0;
#else
        const double rate = getSampleRate();
        return rate > 1000.0 ? rate : 48000.0;
#endif
    }

    Meters readMeters() const {
        Meters result;
        if (source_ == nullptr)
            return result;
        result.live = true;
        for (std::size_t bin = 0; bin < kLevelBins; ++bin) {
            result.levelIn[bin] =
                source_->levelIn[bin].load(std::memory_order_relaxed);
            result.levelOut[bin] =
                source_->levelOut[bin].load(std::memory_order_relaxed);
        }
        result.playhead = source_->playhead.load(std::memory_order_relaxed);
        result.tempo = source_->tempo.load(std::memory_order_relaxed);
        result.latency = source_->latency.load(std::memory_order_relaxed);
        return result;
    }

    bool hover(const model::Target target, const int parameter = -1) const {
        return hovered_.target == target &&
               (parameter < 0 || hovered_.parameter == parameter);
    }

    // The mark of a selector with a list: a small arrow head that points
    // down.
    void drawListArrow(const float cx, const float cy, const Color& color) {
        beginPath();
        moveTo(cx - 4.0f, cy - 2.0f);
        lineTo(cx, cy + 2.0f);
        lineTo(cx + 4.0f, cy - 2.0f);
        strokeWidth(1.5f);
        lineCap(ROUND);
        lineJoin(ROUND);
        strokeColor(color);
        stroke();
        lineCap(BUTT);
        lineJoin(MITER);
    }

    // The open list: one row for each entry. The entry in use has the
    // accent.
    void drawMenu() {
        if (menu_ == model::kMenuNone)
            return;
        const Rect r = model::menuRect(menu_);
        fillRect(r, kWell, 2.0f);
        outline(r, kBorderHover);
        const int selected = menuSelection(menu_);
        const bool mono =
            menu_ == model::kMenuScale || menu_ == model::kMenuRate;
        for (int item = 0; item < model::menuCount(menu_); ++item) {
            const Rect row = model::menuItemRect(menu_, item);
            const bool on = item == selected;
            if (item == hoveredItem_)
                fillRect(row, kDisc, 2.0f);
            // A line sets the file entries apart from the presets.
            if (menu_ == model::kMenuProgram &&
                model::programAction(item) == 0)
                fillRect({r.x + 1.0f, row.y - 0.5f, r.width - 2.0f, 1.0f},
                         kBorder);
            char text[40]{};
            menuItemText(menu_, item, text, sizeof(text));
            const Color& colour = on ? kAccent : kInk;
            if (mono)
                value(row.x + 8.0f, row.centreY() + 0.5f, text, 13.0f, colour,
                      ALIGN_LEFT | ALIGN_MIDDLE);
            else
                label(row.x + 8.0f, row.centreY() + 0.5f, text, 13.0f, colour,
                      ALIGN_LEFT | ALIGN_MIDDLE);
            if (on && row.width > 60.0f)
                fillRect({row.right() - 14.0f, row.centreY() - 3.0f, 6.0f,
                          6.0f},
                         kAccent);
        }
    }

    // A square button with an outline and an arrow head.
    void drawStepButton(const Rect& r, const bool right,
                        const bool highlighted) {
        outline(r, highlighted ? kBorderHover : kBorder);
        drawChevron(r.centreX(), r.centreY(), right,
                    highlighted ? kInk : kMuted);
    }

    void drawHeader() {
        boldLabel(model::kPadding, model::kHeaderY + 17.0f, "Ducker", 27.0f,
                  kInk, ALIGN_LEFT | ALIGN_MIDDLE);

        drawStepButton(model::programPreviousRect(), false,
                       hover(model::Target::ProgramPrevious));
        drawStepButton(model::programNextRect(), true,
                       hover(model::Target::ProgramNext));
        const Rect program = model::programRect();
        const bool programOpen = menu_ == model::kMenuProgram;
        drawField(program, hover(model::Target::Program) || programOpen);
        // A long name loses its end.
        std::string name = presetName_.empty() ? "Custom" : presetName_;
        fontFace("regular");
        fontSize(14.0f);
        if (textWidth(name.c_str()) > program.width - 64.0f) {
            while (!name.empty() &&
                   textWidth((name + "\xE2\x80\xA6").c_str()) >
                       program.width - 64.0f) {
                // Remove one whole UTF-8 character: its last bytes, then
                // its first byte.
                while (name.size() > 1 &&
                       (static_cast<unsigned char>(name.back()) & 0xC0) == 0x80)
                    name.pop_back();
                name.pop_back();
            }
            name += "\xE2\x80\xA6";
        }
        label(program.centreX(), program.centreY() + 0.5f, name.c_str(), 14.0f,
              kInk);
        drawListArrow(program.right() - 16.0f, program.centreY(),
                      programOpen ? kInk : kMuted);

        const Rect scale = model::scaleRect();
        const bool scaleOpen = menu_ == model::kMenuScale;
        drawField(scale, hover(model::Target::Scale) || scaleOpen);
        char size[8]{};
        std::snprintf(size, sizeof(size), "%d%%", scale_);
        value(scale.x + 9.0f, scale.centreY() + 0.5f, size, 13.0f, kInk,
              ALIGN_LEFT | ALIGN_MIDDLE);
        drawListArrow(scale.right() - 12.0f, scale.centreY(),
                      scaleOpen ? kInk : kMuted);

        // Bypass: yellow while the plugin processes, an outline while it is
        // bypassed.
        const Rect b = model::bypassRect();
        const bool bypassed = parameters_[kParameterBypass] >= 0.5f;
        if (bypassed)
            outline(b, hover(model::Target::Bypass) ? kBorderHover : kBorder);
        else
            fillRect(b, kAccent, 2.0f);
        const float cx = b.centreX();
        const float cy = b.centreY();
        beginPath();
        arc(cx, cy + 0.5f, 5.5f, -0.25f * kPi, 1.25f * kPi, CW);
        strokeWidth(1.8f);
        lineCap(ROUND);
        strokeColor(bypassed ? kMuted : kOnAccent);
        stroke();
        beginPath();
        moveTo(cx, cy - 6.5f);
        lineTo(cx, cy - 0.5f);
        stroke();
        lineCap(BUTT);
    }

    // A short line or block with a caption: one entry of the legend.
    float drawLegend(const float right, const float y, const char* const name,
                     const Color& color, const float height) {
        caption(right, y, name, kMuted, ALIGN_RIGHT | ALIGN_MIDDLE);
        textLetterSpacing(1.3f);
        fontSize(11.0f);
        const float left = right - textWidth(name) - 7.0f - 14.0f;
        textLetterSpacing(0.0f);
        fillRect({left, y - height * 0.5f, 14.0f, height}, color);
        return left - 18.0f;
    }

    // The path of a curve in the plot. `share` scales the distance from
    // level 1. The path goes through every node, so a step is vertical.
    void curvePath(const curves::Curve& curve, const float share) {
        beginPath();
        bool first = true;
        const auto point = [&](const double position, const double level) {
            const float x = model::plotX(position);
            const float y = model::plotY(1.0 - share * (1.0 - level));
            if (first)
                moveTo(x, y);
            else
                lineTo(x, y);
            first = false;
        };
        for (std::size_t i = 0; i + 1 < curve.count; ++i) {
            const curves::Node& from = curve.nodes[i];
            const curves::Node& to = curve.nodes[i + 1];
            const double width = static_cast<double>(to.x) - from.x;
            const int steps =
                std::max(1, static_cast<int>(std::ceil(width * kCurveSteps)));
            for (int step = 0; step <= steps; ++step) {
                const double t = static_cast<double>(step) / steps;
                point(from.x + width * t,
                      from.y + (static_cast<double>(to.y) - from.y) *
                                   curves::bend(t, from.tension));
            }
        }
    }

    // The display: the curve over one cycle. Yellow is the level of the
    // low band, light grey that of the high band. Behind them are the
    // levels of the input and the output in each part of the cycle.
    void drawDisplay() {
        const Rect r = model::displayRect();
        const Rect plot = model::plotRect();
        fillRect(r, kWell, 3.0f);
        caption(r.x + 16.0f, r.y + 22.0f, "GAIN OVER ONE CYCLE");
        float right = r.right() - 16.0f;
        const bool removed =
            static_cast<int>(parameters_[kParameterMonitor]) == kMonitorRemoved;
        right = drawLegend(right, r.y + 22.0f, removed ? "REMOVED" : "OUTPUT",
                           Color(72, 72, 76), 8.0f);
        right = drawLegend(right, r.y + 22.0f, "HIGH", kSoft, 3.0f);
        drawLegend(right, r.y + 22.0f, "LOW", kAccent, 3.0f);

        // The level at the left of the plot and the position below it.
        const char* const levels[5] = {"100", "75", "50", "25", "0"};
        for (int i = 0; i < 5; ++i)
            value(plot.x - 10.0f, plot.y + plot.height * i / 4.0f, levels[i],
                  11.0f, kMuted, ALIGN_RIGHT | ALIGN_MIDDLE);
        const char* const positions[5] = {"0", "1/4", "1/2", "3/4", "1"};
        for (int i = 0; i < 5; ++i)
            value(plot.x + plot.width * i / 4.0f, plot.bottom() + 17.0f,
                  positions[i], 11.0f, kMuted,
                  (i == 0 ? ALIGN_LEFT : i == 4 ? ALIGN_RIGHT : ALIGN_CENTER) |
                      ALIGN_MIDDLE);

        // The grid: eight columns and four rows.
        beginPath();
        for (int i = 1; i < 8; i += 2) {
            const float x = std::round(plot.x + plot.width * i / 8.0f) + 0.5f;
            moveTo(x, plot.y);
            lineTo(x, plot.bottom());
        }
        for (int i = 1; i < 4; ++i) {
            const float y = std::round(plot.y + plot.height * i / 4.0f) + 0.5f;
            moveTo(plot.x, y);
            lineTo(plot.right(), y);
        }
        strokeWidth(1.0f);
        strokeColor(kLineFaint);
        stroke();
        beginPath();
        for (int i = 0; i <= 8; i += 2) {
            const float x = std::round(plot.x + plot.width * i / 8.0f) + 0.5f;
            moveTo(x, plot.y);
            lineTo(x, plot.bottom());
        }
        for (const float y : {plot.y + 0.5f, plot.bottom() + 0.5f}) {
            moveTo(plot.x, y);
            lineTo(plot.right(), y);
        }
        strokeColor(kLine);
        stroke();

        // The levels: one bar for each part of the cycle, around the
        // middle of the plot.
        if (meters_.live) {
            const float step = plot.width / static_cast<float>(kLevelBins);
            const float half = plot.height * 0.40f;
            for (const bool output : {false, true}) {
                beginPath();
                for (std::size_t bin = 0; bin < kLevelBins; ++bin) {
                    const float level = std::min(
                        1.0f, output ? meters_.levelOut[bin]
                                     : meters_.levelIn[bin]);
                    const float height = level * half;
                    if (height < 0.5f)
                        continue;
                    rect(plot.x + step * (static_cast<float>(bin) + 0.5f) - 1.5f,
                         plot.centreY() - height, 3.0f, 2.0f * height);
                }
                fillColor(output ? Color(72, 72, 76) : Color(34, 34, 37));
                fill();
            }
        }

        const curves::Curve curve = shownCurve();
        const float high = parameters_[kParameterHigh] / 100.0f;

        // The area under the curve of the low band.
        curvePath(curve, 1.0f);
        lineTo(plot.right(), plot.bottom());
        lineTo(plot.x, plot.bottom());
        closePath();
        fillColor(alpha(kAccent, 0.10f));
        fill();

        lineJoin(ROUND);
        curvePath(curve, high);
        strokeWidth(1.5f);
        strokeColor(kSoft);
        stroke();
        curvePath(curve, 1.0f);
        strokeWidth(2.5f);
        strokeColor(kAccent);
        stroke();
        lineJoin(MITER);

        // The playhead, with a dot on each curve.
        if (meters_.live && meters_.playhead >= 0.0f) {
            const double position = std::min(1.0f, meters_.playhead);
            const float x = model::plotX(position);
            const double level = curves::valueAt(curve, position);
            beginPath();
            moveTo(x, plot.y);
            lineTo(x, plot.bottom());
            strokeWidth(1.0f);
            strokeColor(alpha(kInk, 0.55f));
            stroke();
            beginPath();
            circle(x, model::plotY(1.0 - high * (1.0 - level)), 3.5f);
            fillColor(kSoft);
            fill();
            beginPath();
            circle(x, model::plotY(level), 4.5f);
            fillColor(kAccent);
            fill();
        }

        // The handles: a ring in the middle of each line that can bend.
        for (std::size_t segment = 0; segment + 1 < curve.count; ++segment) {
            if (!model::hasHandle(curve, segment))
                continue;
            const model::Point p = model::handlePoint(curve, segment);
            const bool held = curveDrag_.kind == CurveDrag::Kind::Handle &&
                              curveDrag_.index == segment;
            const bool lit =
                held || hoveredHandle_ == static_cast<int>(segment);
            beginPath();
            circle(p.x, p.y, 4.5f);
            fillColor(lit ? kAccent : kWell);
            fill();
            strokeWidth(1.5f);
            strokeColor(kAccent);
            stroke();
        }

        // The nodes: squares on the curve.
        for (std::size_t i = 0; i < curve.count; ++i) {
            const float x = model::plotX(curve.nodes[i].x);
            const float y = model::plotY(curve.nodes[i].y);
            const bool held = curveDrag_.kind == CurveDrag::Kind::Node &&
                              curveDrag_.index == i;
            const bool lit = held || hoveredNode_ == static_cast<int>(i);
            if (lit) {
                beginPath();
                rect(x - 5.0f, y - 5.0f, 10.0f, 10.0f);
                fillColor(kInk);
                fill();
                strokeWidth(2.0f);
                strokeColor(kAccent);
                stroke();
            } else {
                fillRect({x - 4.0f, y - 4.0f, 8.0f, 8.0f}, kAccent);
            }
        }
    }

    // The band column: the high band above the low band, with how much
    // each one is lowered. The line between them is at Split.
    void drawBands() {
        const Rect r = model::bandRect();
        fillRect(r, kWell, 3.0f);
        caption(r.x + 16.0f, r.y + 22.0f, "BAND");
        value(r.right() - 16.0f, r.y + 22.0f, "20 kHz", 11.0f, kMuted,
              ALIGN_RIGHT | ALIGN_MIDDLE);
        value(r.right() - 16.0f, r.bottom() - 15.0f, "20 Hz", 11.0f, kMuted,
              ALIGN_RIGHT | ALIGN_MIDDLE);

        const float split = parameters_[kParameterSplit];
        const float depth = parameters_[kParameterDepth];
        const bool splitOn = enabled(kParameterSplit);
        const Rect highBand = model::highBandRect(split);
        const Rect divider = model::bandDividerRect(split);
        const Rect lowBand = model::lowBandRect(split);
        char text[24]{};

        fillRect(highBand, kDisc);
        caption(highBand.x + 12.0f, highBand.y + 17.0f, "HIGH", kSoft);
        std::snprintf(text, sizeof(text), "%.0f%%",
                      static_cast<double>(model::highDepth(
                          depth, parameters_[kParameterHigh])));
        value(highBand.x + 12.0f, highBand.bottom() - 21.0f, text, 22.0f, kInk,
              ALIGN_LEFT | ALIGN_MIDDLE);

        // The line at Split: a square, the frequency, and the line.
        const bool held = curveDrag_.kind == CurveDrag::Kind::Band;
        const Color mark = !splitOn ? kBorderHover
                           : held || hover(model::Target::Band) ? kAccent
                                                                : kInk;
        fillRect({divider.x, divider.centreY() - 5.0f, 10.0f, 10.0f}, mark);
        model::formatValue(kParameterSplit, split, text, sizeof(text));
        value(divider.x + 18.0f, divider.centreY() + 0.5f, text, 13.0f,
              splitOn ? kInk : kMuted, ALIGN_LEFT | ALIGN_MIDDLE);
        fontFace("mono");
        fontSize(13.0f);
        const float textEnd = divider.x + 18.0f + textWidth(text) + 8.0f;
        fontFace("regular");
        fillRect({textEnd, divider.centreY() - 0.5f, divider.right() - textEnd,
                  1.0f},
                 mark);

        fillRect(lowBand, kAccent);
        caption(lowBand.x + 12.0f, lowBand.y + 17.0f, "LOW", kOnAccent);
        if (parameters_[kParameterMonoLow] >= 0.5f)
            caption(lowBand.right() - 12.0f, lowBand.y + 17.0f, "MONO",
                    kOnAccent, ALIGN_RIGHT | ALIGN_MIDDLE);
        std::snprintf(text, sizeof(text), "%.0f%%",
                      static_cast<double>(model::lowDepth(depth)));
        value(lowBand.x + 12.0f, lowBand.bottom() - 21.0f, text, 22.0f,
              kOnAccent, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    // The row of factory shapes. The shape in use has the accent.
    void drawShapes() {
        caption(model::kPadding, model::kShapeY + model::kShapeHeight * 0.5f,
                "SHAPE");
        const int selected = static_cast<int>(parameters_[kParameterShape]);
        for (std::size_t shape = 0; shape < model::kShapeCount; ++shape) {
            const Rect r = model::shapeRect(shape);
            const bool on = selected == static_cast<int>(shape);
            const bool lit =
                hover(model::Target::Shape, static_cast<int>(shape));
            if (on)
                fillRect(r, kWell, 2.0f);
            outline(r, on ? kAccent : lit ? kBorderHover : kBorder);
            // A small picture of the curve.
            const curves::Curve curve =
                curves::factoryCurve(static_cast<int>(shape));
            const float width = 48.0f;
            const float height = 20.0f;
            const float left = r.centreX() - width * 0.5f;
            const float top = r.centreY() - height * 0.5f;
            beginPath();
            for (int i = 0; i <= 48; ++i) {
                const double position = i / 48.0;
                const float x = left + width * static_cast<float>(position);
                const float y =
                    top + height * static_cast<float>(
                                       1.0 - curves::valueAt(curve, position));
                if (i == 0)
                    moveTo(x, y);
                else
                    lineTo(x, y);
            }
            lineJoin(ROUND);
            lineCap(ROUND);
            strokeWidth(1.8f);
            strokeColor(on ? kAccent : lit ? kInk : kMuted);
            stroke();
            lineJoin(MITER);
            lineCap(BUTT);
        }

        const Rect snap = model::snapRect();
        drawField(snap, hover(model::Target::Snap), snap_);
        label(snap.x + 12.0f, snap.centreY() + 0.5f, "Snap", 13.0f,
              snap_ ? kInk : kMuted, ALIGN_LEFT | ALIGN_MIDDLE);
        if (snap_)
            fillRect({snap.right() - 20.0f, snap.centreY() - 4.0f, 8.0f, 8.0f},
                     kAccent);
    }

    void drawGroupTitles() {
        for (std::size_t group = 0; group < model::kGroupCount; ++group) {
            const float x = model::kGroupX[group];
            fillRect({x, model::kControlsY, model::kGroupWidth[group], 1.0f},
                     kBorder);
            caption(x, model::kControlsY + 17.0f,
                    model::kGroupCaptions[group]);
        }
    }

    void drawTriggerGroup() {
        // The three Trigger buttons share one outline.
        const int selected = static_cast<int>(parameters_[kParameterTrigger]);
        const Rect first = model::triggerRect(0);
        const Rect whole{first.x, first.y, model::kGroupWidth[0], first.height};
        for (std::size_t trigger = 0; trigger < model::kTriggerCount;
             ++trigger) {
            const Rect r = model::triggerRect(trigger);
            const bool on = selected == static_cast<int>(trigger);
            if (on)
                fillRect(r, kAccent, 2.0f);
            label(r.centreX(), r.centreY() + 0.5f, kTriggerNames[trigger],
                  13.0f,
                  on ? kOnAccent
                     : hover(model::Target::Trigger,
                             static_cast<int>(trigger))
                           ? kInk
                           : kMuted);
        }
        outline(whole, kBorder);

        char text[24]{};
        // Rate, with an arrow head at each end of the field.
        const Rect rate = model::rateRect();
        caption(model::kGroupX[0], rate.centreY(), "RATE");
        const bool rateLit =
            hover(model::Target::Rate) || menu_ == model::kMenuRate;
        drawField(rate, rateLit);
        model::formatValue(kParameterRate, parameters_[kParameterRate], text,
                           sizeof(text));
        // The value and the mark of the list, together in the centre.
        fontFace("mono");
        fontSize(13.0f);
        const float rateWidth = textWidth(text);
        fontFace("regular");
        const float rateLeft = rate.centreX() - (rateWidth + 15.0f) * 0.5f;
        value(rateLeft, rate.centreY() + 0.5f, text, 13.0f, kInk,
              ALIGN_LEFT | ALIGN_MIDDLE);
        drawListArrow(rateLeft + rateWidth + 11.0f, rate.centreY(),
                      rateLit ? kInk : kMuted);
        drawChevron(rate.x + 12.0f, rate.centreY(), false,
                    rateLit ? kInk : kMuted);
        drawChevron(rate.right() - 12.0f, rate.centreY(), true,
                    rateLit ? kInk : kMuted);

        // Threshold: a field with a bar that shows the position.
        const Rect threshold = model::thresholdRect();
        const bool on = enabled(kParameterThreshold);
        caption(model::kGroupX[0], threshold.centreY(), "THRESH",
                on ? kMuted : kBorderHover);
        const bool held =
            drag_.parameter() == static_cast<int>(kParameterThreshold);
        drawField(threshold, on && (held || hover(model::Target::Threshold)));
        const float position = normaliseParameter(
            kParameterThreshold, parameters_[kParameterThreshold]);
        fillRect({threshold.x + 1.0f, threshold.bottom() - 4.0f,
                  (threshold.width - 2.0f) * position, 3.0f},
                 on ? kAccent : kBorder);
        model::formatValue(kParameterThreshold,
                           parameters_[kParameterThreshold], text,
                           sizeof(text));
        value(threshold.centreX(), threshold.centreY() - 0.5f, text, 13.0f,
              on ? kInk : kBorderHover);
    }

    void drawKnobControl(const std::size_t slot) {
        const std::uint32_t index = model::kKnobParameters[slot];
        const int parameter = static_cast<int>(index);
        const float cx = model::knobCentreX(slot);
        KnobStyle style;
        style.active = drag_.parameter() == parameter;
        style.highlighted = hovered_.parameter == parameter &&
                            (hovered_.target == model::Target::Knob ||
                             hovered_.target == model::Target::Value);
        style.focused = focused_ == parameter;
        style.dimmed = !enabled(index);
        style.bipolar = index == kParameterOffset;
        style.soft = index == kParameterHigh;
        caption(cx, model::knobCaptionY(), model::kKnobCaptions[slot],
                style.dimmed ? kBorderHover : kMuted,
                ALIGN_CENTER | ALIGN_MIDDLE);
        drawKnob(cx, model::knobCentreY(), model::kKnobRadius,
                 normaliseParameter(index, parameters_[index]), style);
        if (entry_.parameter == parameter) {
            drawEntry(model::valueRect(index), entry_.text, 13.0f);
            return;
        }
        char text[24]{};
        model::formatValue(index, parameters_[index], text, sizeof(text));
        value(cx, model::knobValueY(), text, 13.0f,
              style.dimmed ? kMuted : kInk);
    }

    void drawFieldControl(const std::size_t slot) {
        const std::uint32_t index = model::kFieldParameters[slot];
        const Rect r = model::fieldRect(slot);
        const bool on = enabled(index);
        caption(r.x, model::fieldCaptionY(slot), model::kFieldCaptions[slot],
                on ? kMuted : kBorderHover);
        // A field that is not at its default value has the accent.
        const bool changed =
            parameters_[index] != kParameterSpecs[index].defaultValue;
        const int menu = model::parameterMenu(index);
        const bool open = menu != model::kMenuNone && menu_ == menu;
        drawField(r,
                  hover(model::Target::Field, static_cast<int>(index)) || open,
                  changed && on);
        char text[24]{};
        model::formatValue(index, parameters_[index], text, sizeof(text));
        label(r.x + 12.0f, r.centreY() + 0.5f, text, 13.0f,
              on ? kInk : kMuted, ALIGN_LEFT | ALIGN_MIDDLE);
        // A selector with a list has an arrow head. A switch that is on has
        // a square.
        if (menu != model::kMenuNone)
            drawListArrow(r.right() - 16.0f, r.centreY(),
                          changed && on ? kAccent : open ? kInk : kMuted);
        else if (changed && on)
            fillRect({r.right() - 20.0f, r.centreY() - 4.0f, 8.0f, 8.0f},
                     kAccent);
    }

    // One entry of the status line: a caption and a value. Returns the
    // position after it.
    float drawStatus(const float x, const char* const name,
                     const char* const text) {
        caption(x, model::kStatusY, name);
        textLetterSpacing(1.3f);
        fontSize(11.0f);
        const float valueX = x + textWidth(name) + 9.0f;
        textLetterSpacing(0.0f);
        value(valueX, model::kStatusY, text, 12.0f, kInk,
              ALIGN_LEFT | ALIGN_MIDDLE);
        fontFace("mono");
        fontSize(12.0f);
        const float end = valueX + textWidth(text) + 24.0f;
        fontFace("regular");
        return end;
    }

    // The status line: the tempo, the length of one cycle and the latency.
    // At the right it reports a state that changes what the user hears.
    void drawStatusLine() {
        fillRect({model::kPadding, model::kStatusLineY,
                  model::kWidth - 2.0f * model::kPadding, 1.0f},
                 kLine);
        char text[32]{};
        float x = model::kPadding;
        const double tempo = meters_.live ? meters_.tempo : 0.0;
        if (tempo > 0.0)
            model::formatTempo(tempo, text, sizeof(text));
        else
            std::snprintf(text, sizeof(text), "--");
        x = drawStatus(x, "TEMPO", text);
        if (tempo > 0.0)
            model::formatCycle(
                model::cycleMilliseconds(parameters_[kParameterRate], tempo),
                text, sizeof(text));
        x = drawStatus(x, "CYCLE", text);
        // Without access to the processor, compute the latency.
        const double rate = hostSampleRate();
        const bool linear =
            static_cast<int>(parameters_[kParameterPhase]) == kPhaseLinear;
        const std::uint32_t latency =
            meters_.live ? meters_.latency
                         : linear ? static_cast<std::uint32_t>(
                                        curves::kernelLengthFor(rate) * 9 / 16)
                                  : 0;
        model::formatLatency(latency, rate, text, sizeof(text));
        drawStatus(x, "LATENCY", text);

        const float right = model::kWidth - model::kPadding;
        if (!notice_.empty())
            caption(right, model::kStatusY, notice_.c_str(), kAccent,
                    ALIGN_RIGHT | ALIGN_MIDDLE);
        else if (parameters_[kParameterBypass] >= 0.5f)
            caption(right, model::kStatusY, "BYPASSED", kAccent,
                    ALIGN_RIGHT | ALIGN_MIDDLE);
        else if (static_cast<int>(parameters_[kParameterMonitor]) ==
                 kMonitorRemoved)
            caption(right, model::kStatusY, "LISTENING TO THE REMOVED SIGNAL",
                    kAccent, ALIGN_RIGHT | ALIGN_MIDDLE);
        else
            caption(right, model::kStatusY, "V0.1.0", kMuted,
                    ALIGN_RIGHT | ALIGN_MIDDLE);
    }

    std::array<float, kParameterCount> parameters_{};
    curves::Curve custom_ = curves::factoryCurve(0);
    ducker::ui::shared::VerticalDrag drag_;
    ducker::ui::shared::ScrollAccumulator scroll_;
    CurveDrag curveDrag_;
    Entry entry_;
    Meters meters_;
    MeterData* source_ = nullptr;
    model::Hit hovered_{model::Target::None, -1};
    int hoveredNode_ = -1;
    int hoveredHandle_ = -1;
    int menu_ = model::kMenuNone;
    // The name of the preset in use. Empty after a change of a control.
    std::string presetName_ = kPrograms[0].name;
    // A message for the status line. The next click removes it.
    std::string notice_;
    bool savingPreset_ = false;
    bool applyingPreset_ = false;
    int hoveredItem_ = -1;
    int focused_ = -1;
    int scale_ = 100;
    bool snap_ = true;
    model::Target lastClickTarget_ = model::Target::None;
    int lastClickParameter_ = -1;
    std::uint32_t lastClickTime_ = 0;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DuckerUI)
};

UI* createUI() { return new DuckerUI(); }

END_NAMESPACE_DISTRHO
