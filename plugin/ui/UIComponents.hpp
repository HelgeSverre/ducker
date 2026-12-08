#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#ifdef DUCKER_UI_CAPTURE
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#ifdef __APPLE__
#include <OpenGL/gl.h>
#else
#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>
#endif
#endif

#include "DistrhoUI.hpp"
#ifdef DUCKER_UI_CAPTURE
#include "Application.hpp"
#endif
#include "DuckerUIResources.hpp"
#include "UIInteraction.hpp"

namespace ducker::ui::shared {

using Color = DGL_NAMESPACE::Color;

inline constexpr float kPi = 3.14159265358979323846f;
// A knob turns through 270 degrees. The gap is at the bottom.
inline constexpr float kArcStart = 0.75f * kPi;
inline constexpr float kArcRange = 1.5f * kPi;

inline Color alpha(const Color& color, const float value) noexcept {
    Color result = color;
    result.alpha = value;
    return result;
}

// The look of the editor: one flat charcoal surface with darker wells. All
// parts are flat: no shadow, no gradient, no texture. Yellow is the only
// colour. It marks what the plugin does to the signal and what is on.
inline const Color kSurface(28, 28, 30);     // window
inline const Color kWell(17, 17, 19);        // display, fields
inline const Color kDisc(44, 44, 47);        // knob, quiet block
inline const Color kDiscHover(54, 54, 58);
inline const Color kBorder(58, 58, 61);      // field outline, knob track
inline const Color kBorderHover(96, 96, 102);
inline const Color kLine(46, 46, 49);        // strong grid line, hairline
inline const Color kLineFaint(30, 30, 33);   // weak grid line
inline const Color kInk(244, 244, 245);      // text, values
inline const Color kMuted(163, 163, 168);    // captions
inline const Color kSoft(212, 212, 216);     // the high band
inline const Color kAccent(253, 224, 71);    // #FDE047
inline const Color kOnAccent(28, 28, 30);    // text on the accent

struct KnobStyle {
    bool active = false;      // the pointer drags this knob
    bool highlighted = false; // hover
    bool focused = false;     // keyboard focus
    bool dimmed = false;      // the control has no effect now
    bool bipolar = false;     // the value arc starts at the centre
    bool soft = false;        // the value arc has the colour of the high band
};

class Canvas : public DISTRHO_NAMESPACE::UI {
protected:
    Canvas(const uint width, const uint height, const float logicalWidth,
           const float logicalHeight)
        : UI(width, height), logicalWidth_(logicalWidth),
          logicalHeight_(logicalHeight) {
        loadSharedResources();
        // Text uses Schibsted Grotesk, Medium and Bold, and values use
        // JetBrains Mono. Both have the SIL Open Font License
        // (assets/ui/ui-font-OFL.txt, assets/ui/ui-mono-OFL.txt).
        createFontFromMemory("regular", DuckerUIResources::ui_regularData,
                             DuckerUIResources::ui_regularDataSize, false);
        createFontFromMemory("bold", DuckerUIResources::ui_boldData,
                             DuckerUIResources::ui_boldDataSize, false);
        createFontFromMemory("mono", DuckerUIResources::ui_monoData,
                             DuckerUIResources::ui_monoDataSize, false);
    }

    void beginLogicalFrame() {
        // NanoVG fills a path that has several parts with the stencil
        // buffer and expects it to be zero. After the window moves to a
        // display with another scale, the buffer is new and holds other
        // values. The first frame then fills the whole bounding box of such
        // a path. Clear the buffer for each frame.
        glStencilMask(0xffffffffu);
        glClearStencil(0);
        glClear(GL_STENCIL_BUFFER_BIT);
        save();
        scale(static_cast<float>(getWidth()) / logicalWidth_,
              static_cast<float>(getHeight()) / logicalHeight_);
        fontFace("regular");
    }

    void endLogicalFrame() { restore(); }

    double logicalX(const double x) const noexcept {
        return logicalCoordinate(x, logicalWidth_,
                                 static_cast<double>(getWidth()));
    }

    double logicalY(const double y) const noexcept {
        return logicalCoordinate(y, logicalHeight_,
                                 static_cast<double>(getHeight()));
    }

    // True only in the screenshot build while it writes images. Pointer
    // motion and animation must not change a scripted image.
    bool capturing() const noexcept {
#ifdef DUCKER_UI_CAPTURE
        return captureDirectory_ != nullptr;
#else
        return false;
#endif
    }

    void roundedPath(const Rect& r, const float radius) {
        beginPath();
        roundedRect(r.x, r.y, r.width, r.height, radius);
    }

    void fillRect(const Rect& r, const Color& color,
                  const float radius = 0.0f) {
        roundedPath(r, radius);
        fillColor(color);
        fill();
    }

    // A line of 1 unit inside the edge of `r`.
    void outline(const Rect& r, const Color& color, const float radius = 2.0f,
                 const float width = 1.0f) {
        const float half = width * 0.5f;
        roundedPath({r.x + half, r.y + half, r.width - width,
                     r.height - width},
                    radius);
        strokeWidth(width);
        strokeColor(color);
        stroke();
    }

    // One line of text in the regular face.
    void label(const float x, const float y, const char* const string,
               const float size, const Color& color,
               const int align = ALIGN_CENTER | ALIGN_MIDDLE) {
        fontSize(size);
        textAlign(align);
        fillColor(color);
        text(x, y, string, nullptr);
    }

    // One line of text in the bold face.
    void boldLabel(const float x, const float y, const char* const string,
                   const float size, const Color& color,
                   const int align = ALIGN_CENTER | ALIGN_MIDDLE) {
        fontFace("bold");
        label(x, y, string, size, color, align);
        fontFace("regular");
    }

    // A value: one line of text in the fixed-width face.
    void value(const float x, const float y, const char* const string,
               const float size, const Color& color,
               const int align = ALIGN_CENTER | ALIGN_MIDDLE) {
        fontFace("mono");
        label(x, y, string, size, color, align);
        fontFace("regular");
    }

    // A caption: small capital letters with wide spacing.
    void caption(const float x, const float y, const char* const string,
                 const Color& color = kMuted,
                 const int align = ALIGN_LEFT | ALIGN_MIDDLE) {
        textLetterSpacing(1.3f);
        label(x, y, string, 11.0f, color, align);
        textLetterSpacing(0.0f);
    }

    // The window background: the flat surface.
    void drawSurface() {
        fillRect({0.0f, 0.0f, logicalWidth_, logicalHeight_}, kSurface);
    }

    // A knob: a flat disc with a line that shows the position, and an arc
    // around it that shows the value.
    void drawKnob(const float cx, const float cy, const float radius,
                  const float position, const KnobStyle& style = {}) {
        const float limited = std::clamp(position, 0.0f, 1.0f);
        const float ring = radius + 8.0f;
        lineCap(BUTT);
        beginPath();
        arc(cx, cy, ring, kArcStart, kArcStart + kArcRange, CW);
        strokeWidth(3.0f);
        strokeColor(kBorder);
        stroke();

        const float from = style.bipolar ? 0.5f : 0.0f;
        const float low = std::min(from, limited);
        const float high = std::max(from, limited);
        const Color& colour =
            style.dimmed ? kBorderHover : style.soft ? kSoft : kAccent;
        if (high - low > 0.002f) {
            beginPath();
            arc(cx, cy, ring, kArcStart + kArcRange * low,
                kArcStart + kArcRange * high, CW);
            strokeWidth(3.0f);
            strokeColor(colour);
            stroke();
        }
        if (style.bipolar) {
            // A mark at the centre of the travel.
            beginPath();
            moveTo(cx, cy - ring - 3.0f);
            lineTo(cx, cy - ring + 3.0f);
            strokeWidth(3.0f);
            strokeColor(colour);
            stroke();
        }

        beginPath();
        circle(cx, cy, radius);
        fillColor(style.highlighted || style.active ? kDiscHover : kDisc);
        fill();
        if (style.focused) {
            beginPath();
            circle(cx, cy, radius - 0.5f);
            strokeWidth(1.0f);
            strokeColor(alpha(kAccent, 0.8f));
            stroke();
        }

        const float angle = kArcStart + kArcRange * limited;
        beginPath();
        moveTo(cx + std::cos(angle) * radius * 0.30f,
               cy + std::sin(angle) * radius * 0.30f);
        lineTo(cx + std::cos(angle) * radius * 0.86f,
               cy + std::sin(angle) * radius * 0.86f);
        lineCap(ROUND);
        strokeWidth(2.5f);
        strokeColor(style.dimmed ? kMuted : kInk);
        stroke();
        lineCap(BUTT);
    }

    // A field: a dark box with a thin outline. `on` gives it the accent
    // outline.
    void drawField(const Rect& r, const bool highlighted,
                   const bool on = false) {
        fillRect(r, kWell, 2.0f);
        outline(r, on ? kAccent : highlighted ? kBorderHover : kBorder);
    }

    // A small arrow head that points left or right, at a centre.
    void drawChevron(const float cx, const float cy, const bool right,
                     const Color& color) {
        const float d = right ? 2.5f : -2.5f;
        beginPath();
        moveTo(cx - d, cy - 4.5f);
        lineTo(cx + d, cy);
        lineTo(cx - d, cy + 4.5f);
        strokeWidth(1.5f);
        lineCap(ROUND);
        lineJoin(ROUND);
        strokeColor(color);
        stroke();
        lineCap(BUTT);
        lineJoin(MITER);
    }

    float textWidth(const char* const string) {
        DGL_NAMESPACE::Rectangle<float> bounds;
        return textBounds(0.0f, 0.0f, string, nullptr, bounds);
    }

    // The field for a typed value: the text and a cursor after it.
    void drawEntry(const Rect& r, const char* const string,
                   const float textSize) {
        fillRect(r, kWell, 2.0f);
        outline(r, kAccent);
        fontFace("mono");
        fontSize(textSize);
        const float width = textWidth(string);
        label(r.centreX(), r.centreY() + 0.5f, string, textSize, kInk);
        fontFace("regular");
        fillRect({r.centreX() + width * 0.5f + 1.5f, r.y + 4.0f, 1.2f,
                  r.height - 8.0f},
                 kInk);
    }

    // Called from the host's UI timer. A subclass uses it for work that it
    // delayed.
    virtual void onIdle() {}

    void uiIdle() override {
        onIdle();
#ifdef DUCKER_UI_CAPTURE
        captureIdle();
#endif
    }

#ifdef DUCKER_UI_CAPTURE
    // Capture build only (`just screenshots`). The UI applies each state that
    // the subclass defines, draws it, and writes the framebuffer to
    // $DUCKER_UI_CAPTURE_DIR/<state name>.bmp. It quits after the last one.
    virtual std::size_t captureStateCount() const { return 1; }
    virtual const char* captureStateName(std::size_t) const { return "ui"; }
    virtual void applyCaptureState(std::size_t) {}

    // Display test (`tools/display_test.sh`): DUCKER_UI_MOVE holds window
    // positions as "x,y;x,y". The editor moves its window to each position
    // in turn, with a pause between the moves, and prints its size and scale factor.
    void moveIdle() {
        if (movePositions_ == nullptr || ++moveTicks_ % 150 != 0)
            return;
        int x = 0;
        int y = 0;
        int used = 0;
        if (std::sscanf(movePositions_, "%d,%d%n", &x, &y, &used) != 2) {
            movePositions_ = nullptr;
            return;
        }
        movePositions_ += used;
        if (*movePositions_ == ';')
            ++movePositions_;
        getWindow().setOffset(x, y);
        std::printf("move %d,%d\n", x, y);
        std::fflush(stdout);
        moveReport_ = 75;
    }

    void captureIdle() {
        moveIdle();
        if (moveReport_ > 0 && --moveReport_ == 0) {
            std::printf("size %ux%u scale %.2f\n", getWidth(), getHeight(),
                        getScaleFactor());
            std::fflush(stdout);
        }
        if (captureDirectory_ == nullptr)
            return;
        // Let the host window reach its final size before the first frame.
        if (++captureIdleTicks_ < 30)
            return;
        if (captureState_ >= captureStateCount()) {
            getApp().quit();
            return;
        }
        if (!captureApplied_) {
            applyCaptureState(captureState_);
            captureApplied_ = true;
            captureWritten_ = false;
            captureFrames_ = 0;
        } else if (captureWritten_) {
            ++captureState_;
            captureApplied_ = false;
            return;
        }
        repaint();
    }

private:
    void onDisplay() override {
        NanoVG::beginFrame(getWidth(), getHeight());
        onNanoDisplay();
        NanoVG::endFrame();
        if (captureApplied_ && !captureWritten_ && ++captureFrames_ >= 2)
            writeCapture();
    }

    // Draw the editor into an offscreen buffer and write that buffer. The
    // window itself can be smaller than the editor at the capture scale,
    // when the screen is too small for it. The offscreen buffer always has
    // the full size.
    void writeCapture() {
        const int width = static_cast<int>(getWidth());
        const int height = static_cast<int>(getHeight());
        const std::size_t rowBytes =
            (static_cast<std::size_t>(width) * 3U + 3U) & ~std::size_t{3};
        std::vector<unsigned char> pixels(rowBytes *
                                          static_cast<std::size_t>(height));

        GLint previousBuffer = 0;
        GLint viewport[4]{};
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousBuffer);
        glGetIntegerv(GL_VIEWPORT, viewport);
        GLuint buffer = 0;
        GLuint colour = 0;
        GLuint stencil = 0;
        glGenFramebuffers(1, &buffer);
        glBindFramebuffer(GL_FRAMEBUFFER, buffer);
        glGenTextures(1, &colour);
        glBindTexture(GL_TEXTURE_2D, colour);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, colour, 0);
        // NanoVG fills paths with the stencil buffer.
        glGenRenderbuffers(1, &stencil);
        glBindRenderbuffer(GL_RENDERBUFFER, stencil);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width,
                              height);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                  GL_RENDERBUFFER, stencil);

        const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) ==
                              GL_FRAMEBUFFER_COMPLETE;
        if (complete) {
            glViewport(0, 0, width, height);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT |
                    GL_STENCIL_BUFFER_BIT);
            NanoVG::beginFrame(getWidth(), getHeight());
            onNanoDisplay();
            NanoVG::endFrame();
            glPixelStorei(GL_PACK_ALIGNMENT, 4);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            // BMP stores BGR rows from the bottom up with 4-byte row
            // alignment. OpenGL returns the same layout, so the pixels need
            // no conversion.
            glReadPixels(0, 0, width, height, GL_BGR, GL_UNSIGNED_BYTE,
                         pixels.data());
        } else {
            std::fprintf(stderr, "capture: the offscreen buffer is not complete\n");
        }
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousBuffer));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glDeleteRenderbuffers(1, &stencil);
        glDeleteTextures(1, &colour);
        glDeleteFramebuffers(1, &buffer);
        captureWritten_ = true;
        if (!complete)
            return;

        const std::string path = std::string(captureDirectory_) + "/" +
                                 captureStateName(captureState_) + ".bmp";
        if (std::FILE* const file = std::fopen(path.c_str(), "wb")) {
            const auto size = static_cast<unsigned>(54U + pixels.size());
            const auto word = [](unsigned char* out, const unsigned value) {
                out[0] = static_cast<unsigned char>(value);
                out[1] = static_cast<unsigned char>(value >> 8);
                out[2] = static_cast<unsigned char>(value >> 16);
                out[3] = static_cast<unsigned char>(value >> 24);
            };
            unsigned char header[54] = {'B', 'M'};
            word(header + 2, size);
            word(header + 10, 54);
            word(header + 14, 40);
            word(header + 18, static_cast<unsigned>(width));
            word(header + 22, static_cast<unsigned>(height));
            header[26] = 1;
            header[28] = 24;
            word(header + 34, static_cast<unsigned>(pixels.size()));
            std::fwrite(header, 1, sizeof(header), file);
            std::fwrite(pixels.data(), 1, pixels.size(), file);
            std::fclose(file);
            std::printf("%s\n", path.c_str());
        }
    }

    const char* captureDirectory_ = std::getenv("DUCKER_UI_CAPTURE_DIR");
    const char* movePositions_ = std::getenv("DUCKER_UI_MOVE");
    int moveTicks_ = 0;
    int moveReport_ = 0;
    std::size_t captureState_ = 0;
    int captureIdleTicks_ = 0;
    int captureFrames_ = 0;
    bool captureApplied_ = false;
    bool captureWritten_ = false;
#endif

private:
    float logicalWidth_;
    float logicalHeight_;
};

} // namespace ducker::ui::shared
