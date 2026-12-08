#pragma once

// The curve that the ducker plays: the gain over one cycle.
//
// A curve is a list of nodes. A node has a position `x` in the cycle, 0 to
// 1, and a level `y`, 0 to 1. Level 1 leaves the signal as it is and level 0
// removes it at Depth 100 %. The first node is at x = 0 and the last one at
// x = 1. The positions do not decrease. Two nodes at the same position make
// a step.
//
// `tension` of a node bends the line from that node to the next one. 0 is a
// straight line. A negative value rises fast at the start, a positive value
// rises fast at the end.
//
// The processor does not read the nodes. It reads a table that fillTable()
// makes from them.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace ducker::dsp {

struct Node {
    float x;
    float y;
    float tension; // -1 to 1
};

inline constexpr std::size_t kMaxNodes = 16;
inline constexpr std::size_t kFactoryCurveCount = 8;

struct Curve {
    std::array<Node, kMaxNodes> nodes{};
    std::size_t count = 0;
};

// The table has one value for each step of the cycle and one more for the
// end of the cycle.
inline constexpr std::size_t kTableSteps = 1024;
inline constexpr std::size_t kTableSize = kTableSteps + 1;

// The share of the way from one node to the next, for a share `t` of the
// distance between them.
inline double bend(const double t, const double tension) noexcept {
    const double k = 6.0 * std::clamp(tension, -1.0, 1.0);
    if (std::abs(k) < 1e-4)
        return t;
    return std::expm1(k * t) / std::expm1(k);
}

inline double valueAt(const Curve& curve, const double position) noexcept {
    if (curve.count == 0)
        return 1.0;
    const double x = std::clamp(position, 0.0, 1.0);
    for (std::size_t i = 0; i + 1 < curve.count; ++i) {
        const Node& from = curve.nodes[i];
        const Node& to = curve.nodes[i + 1];
        if (x < to.x) {
            const double width = static_cast<double>(to.x) - from.x;
            const double t = width > 0.0 ? (x - from.x) / width : 0.0;
            return from.y + (static_cast<double>(to.y) - from.y) *
                                bend(std::clamp(t, 0.0, 1.0), from.tension);
        }
    }
    return curve.nodes[curve.count - 1].y;
}

// `table` has kTableSize values.
template <typename Table>
inline void fillTable(const Curve& curve, Table& table) noexcept {
    for (std::size_t i = 0; i < kTableSize; ++i)
        table[i] = static_cast<float>(
            valueAt(curve, static_cast<double>(i) / kTableSteps));
}

// Make a list of nodes a valid curve: values inside their ranges, positions
// that do not decrease, the first node at 0 and the last one at 1.
inline Curve sanitised(Curve curve) noexcept {
    curve.count = std::min(curve.count, kMaxNodes);
    if (curve.count < 2) {
        curve.nodes[0] = {0.0f, 0.0f, 0.0f};
        curve.nodes[1] = {1.0f, 1.0f, 0.0f};
        curve.count = 2;
        return curve;
    }
    float previous = 0.0f;
    for (std::size_t i = 0; i < curve.count; ++i) {
        Node& node = curve.nodes[i];
        const auto finite = [](const float value, const float fallback) {
            return std::isfinite(value) ? value : fallback;
        };
        node.x = std::clamp(finite(node.x, previous), previous, 1.0f);
        node.y = std::clamp(finite(node.y, 1.0f), 0.0f, 1.0f);
        node.tension = std::clamp(finite(node.tension, 0.0f), -1.0f, 1.0f);
        previous = node.x;
    }
    curve.nodes[0].x = 0.0f;
    curve.nodes[curve.count - 1].x = 1.0f;
    return curve;
}

inline Curve makeCurve(std::initializer_list<Node> nodes) noexcept {
    Curve curve;
    for (const Node& node : nodes) {
        if (curve.count < kMaxNodes)
            curve.nodes[curve.count++] = node;
    }
    return curve;
}

// The factory curves, in the order of the Shape parameter.
inline Curve factoryCurve(const int shape) noexcept {
    switch (shape) {
    default:
    case 0: // Pump: a short hold, then a rise that slows down
        return makeCurve({{0.0f, 0.0f, 0.0f},
                          {0.05f, 0.0f, -0.55f},
                          {0.50f, 1.0f, 0.0f},
                          {1.0f, 1.0f, 0.0f}});
    case 1: // Fast
        return makeCurve(
            {{0.0f, 0.0f, -0.6f}, {0.25f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}});
    case 2: // Slow
        return makeCurve({{0.0f, 0.0f, 0.35f}, {1.0f, 1.0f, 0.0f}});
    case 3: // Linear
        return makeCurve({{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}});
    case 4: // Gate: closed for the first half
        return makeCurve({{0.0f, 0.0f, 0.0f},
                          {0.5f, 0.0f, 0.0f},
                          {0.5f, 1.0f, 0.0f},
                          {1.0f, 1.0f, 0.0f}});
    case 5: // Hold: closed for a quarter of the cycle, then a rise
        return makeCurve({{0.0f, 0.0f, 0.0f},
                          {0.25f, 0.0f, -0.5f},
                          {0.70f, 1.0f, 0.0f},
                          {1.0f, 1.0f, 0.0f}});
    case 6: // Double: two pumps in one cycle
        return makeCurve({{0.0f, 0.0f, -0.6f},
                          {0.40f, 1.0f, 0.0f},
                          {0.50f, 1.0f, 0.0f},
                          {0.50f, 0.0f, -0.6f},
                          {0.90f, 1.0f, 0.0f},
                          {1.0f, 1.0f, 0.0f}});
    case 7: // Sine: open at the start and the end, closed in the middle
        return makeCurve({{0.0f, 1.0f, 0.45f},
                          {0.25f, 0.5f, -0.45f},
                          {0.50f, 0.0f, 0.45f},
                          {0.75f, 0.5f, -0.45f},
                          {1.0f, 1.0f, 0.0f}});
    }
}

// The text form of a curve: "x:y:tension" for each node, separated by ";".
// The numbers are whole: the value times 10000. The text does not depend on
// the decimal separator of the system.
inline void formatCurve(const Curve& curve, char* const result,
                        const std::size_t size) noexcept {
    if (size == 0)
        return;
    result[0] = '\0';
    std::size_t used = 0;
    for (std::size_t i = 0; i < curve.count && used + 1 < size; ++i) {
        const Node& node = curve.nodes[i];
        const int written = std::snprintf(
            result + used, size - used, "%s%ld:%ld:%ld", i == 0 ? "" : ";",
            std::lround(node.x * 10000.0f), std::lround(node.y * 10000.0f),
            std::lround(node.tension * 10000.0f));
        if (written < 0)
            break;
        used += static_cast<std::size_t>(written);
    }
}

// Returns false when the text holds fewer than two nodes. The result is a
// valid curve.
inline bool parseCurve(const char* text, Curve& result) noexcept {
    if (text == nullptr)
        return false;
    Curve curve;
    while (*text != '\0' && curve.count < kMaxNodes) {
        long values[3]{};
        for (int field = 0; field < 3; ++field) {
            char* end = nullptr;
            values[field] = std::strtol(text, &end, 10);
            if (end == text)
                return false;
            text = end;
            if (field < 2) {
                if (*text != ':')
                    return false;
                ++text;
            }
        }
        curve.nodes[curve.count++] = {static_cast<float>(values[0]) / 10000.0f,
                                      static_cast<float>(values[1]) / 10000.0f,
                                      static_cast<float>(values[2]) / 10000.0f};
        if (*text == ';')
            ++text;
        else if (*text != '\0')
            return false;
    }
    if (curve.count < 2)
        return false;
    result = sanitised(curve);
    return true;
}

// Add a node at a position. The new node takes the tension of the line that
// it divides. Returns the index of the new node, or -1 when the curve is
// full.
inline int insertNode(Curve& curve, const float x, const float y) noexcept {
    if (curve.count >= kMaxNodes || curve.count < 2)
        return -1;
    const float position = std::clamp(x, 0.0f, 1.0f);
    std::size_t index = 1;
    while (index + 1 < curve.count && curve.nodes[index].x <= position)
        ++index;
    for (std::size_t i = curve.count; i > index; --i)
        curve.nodes[i] = curve.nodes[i - 1];
    curve.nodes[index] = {position, std::clamp(y, 0.0f, 1.0f),
                          curve.nodes[index - 1].tension};
    ++curve.count;
    return static_cast<int>(index);
}

// The first and the last node stay.
inline bool removeNode(Curve& curve, const std::size_t index) noexcept {
    if (index == 0 || index + 1 >= curve.count)
        return false;
    for (std::size_t i = index; i + 1 < curve.count; ++i)
        curve.nodes[i] = curve.nodes[i + 1];
    --curve.count;
    return true;
}

// Move a node. It stays between its neighbours, and the first and the last
// node keep their positions.
inline void moveNode(Curve& curve, const std::size_t index, const float x,
                     const float y) noexcept {
    if (index >= curve.count)
        return;
    Node& node = curve.nodes[index];
    node.y = std::clamp(y, 0.0f, 1.0f);
    if (index == 0 || index + 1 == curve.count)
        return;
    node.x = std::clamp(x, curve.nodes[index - 1].x, curve.nodes[index + 1].x);
}

} // namespace ducker::dsp
