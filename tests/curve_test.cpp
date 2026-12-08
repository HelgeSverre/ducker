// The curve: the value between nodes, the factory curves, the text form,
// and the edits that the editor makes.

#include <array>
#include <cstring>

#include "check.h"
#include "curve.h"

using namespace ducker::dsp;

int main() {
    // A straight line.
    const Curve line = factoryCurve(3);
    CHECK(line.count == 2);
    CHECK_NEAR(valueAt(line, 0.0), 0.0, 1e-9);
    CHECK_NEAR(valueAt(line, 0.25), 0.25, 1e-6);
    CHECK_NEAR(valueAt(line, 1.0), 1.0, 1e-9);
    // Positions outside the cycle give the ends.
    CHECK_NEAR(valueAt(line, -1.0), 0.0, 1e-9);
    CHECK_NEAR(valueAt(line, 2.0), 1.0, 1e-9);

    // The bend keeps the ends, and its sign sets the side of the line.
    CHECK_NEAR(bend(0.0, 0.7), 0.0, 1e-12);
    CHECK_NEAR(bend(1.0, 0.7), 1.0, 1e-12);
    CHECK_NEAR(bend(0.3, 0.0), 0.3, 1e-12);
    CHECK(bend(0.5, -0.5) > 0.5);
    CHECK(bend(0.5, 0.5) < 0.5);
    for (int i = 1; i <= 20; ++i)
        CHECK(bend(i / 20.0, 0.8) > bend((i - 1) / 20.0, 0.8));

    // Every factory curve is valid, stays in the range, and ends open.
    for (std::size_t shape = 0; shape < kFactoryCurveCount; ++shape) {
        const Curve curve = factoryCurve(static_cast<int>(shape));
        CHECK(curve.count >= 2 && curve.count <= kMaxNodes);
        CHECK(curve.nodes[0].x == 0.0f);
        CHECK(curve.nodes[curve.count - 1].x == 1.0f);
        for (std::size_t i = 1; i < curve.count; ++i)
            CHECK(curve.nodes[i].x >= curve.nodes[i - 1].x);
        for (int i = 0; i <= 200; ++i) {
            const double value = valueAt(curve, i / 200.0);
            CHECK(value >= 0.0 && value <= 1.0);
        }
        CHECK_NEAR(valueAt(curve, 1.0), 1.0, 1e-9);
    }

    // Pump is closed at the start and open in the second half.
    const Curve pump = factoryCurve(0);
    CHECK_NEAR(valueAt(pump, 0.0), 0.0, 1e-9);
    CHECK_NEAR(valueAt(pump, 0.03), 0.0, 1e-9);
    CHECK(valueAt(pump, 0.2) > 0.5);
    CHECK_NEAR(valueAt(pump, 0.75), 1.0, 1e-9);

    // Gate has a step: two nodes at the same position.
    const Curve gate = factoryCurve(4);
    CHECK_NEAR(valueAt(gate, 0.499), 0.0, 1e-9);
    CHECK_NEAR(valueAt(gate, 0.5), 1.0, 1e-9);

    // The table holds the curve, and one more value for the end.
    std::array<float, kTableSize> table{};
    fillTable(pump, table);
    CHECK_NEAR(table[0], 0.0, 1e-6);
    CHECK_NEAR(table[kTableSteps], 1.0, 1e-6);
    CHECK_NEAR(table[kTableSteps / 4], valueAt(pump, 0.25), 1e-6);

    // The text form gives the same curve back.
    for (std::size_t shape = 0; shape < kFactoryCurveCount; ++shape) {
        const Curve curve = factoryCurve(static_cast<int>(shape));
        char text[512]{};
        formatCurve(curve, text, sizeof(text));
        Curve read;
        CHECK(parseCurve(text, read));
        CHECK(read.count == curve.count);
        for (int i = 0; i <= 100; ++i)
            CHECK_NEAR(valueAt(read, i / 100.0), valueAt(curve, i / 100.0),
                       1e-3);
    }
    char text[512]{};
    formatCurve(line, text, sizeof(text));
    CHECK(std::strcmp(text, "0:0:0;10000:10000:0") == 0);

    // Text that is not a curve is refused, and the result is not changed.
    Curve kept = line;
    CHECK(!parseCurve(nullptr, kept));
    CHECK(!parseCurve("", kept));
    CHECK(!parseCurve("0:0:0", kept));
    CHECK(!parseCurve("0:0;10000:10000:0", kept));
    CHECK(!parseCurve("a:b:c;1:2:3", kept));
    CHECK(kept.count == 2);
    // Values outside the ranges are brought inside.
    Curve wild;
    CHECK(parseCurve("5000:-90000:0;2000:90000:99999;7000:5000:0", wild));
    CHECK(wild.nodes[0].x == 0.0f);
    CHECK(wild.nodes[0].y == 0.0f);
    CHECK(wild.nodes[1].x >= wild.nodes[0].x);
    CHECK(wild.nodes[1].y == 1.0f);
    CHECK(wild.nodes[1].tension == 1.0f);
    CHECK(wild.nodes[2].x == 1.0f);

    // A new node goes between its neighbours.
    Curve edit = line;
    CHECK(insertNode(edit, 0.5f, 0.2f) == 1);
    CHECK(edit.count == 3);
    CHECK_NEAR(valueAt(edit, 0.5), 0.2, 1e-6);
    CHECK(insertNode(edit, 0.75f, 0.9f) == 2);
    CHECK(insertNode(edit, 0.1f, 0.9f) == 1);
    CHECK(edit.count == 5);
    for (std::size_t i = 1; i < edit.count; ++i)
        CHECK(edit.nodes[i].x >= edit.nodes[i - 1].x);

    // A node cannot pass its neighbours, and the ends keep their positions.
    moveNode(edit, 2, 0.99f, 0.3f);
    CHECK(edit.nodes[2].x == edit.nodes[3].x);
    CHECK_NEAR(edit.nodes[2].y, 0.3, 1e-6);
    moveNode(edit, 0, 0.5f, 0.4f);
    CHECK(edit.nodes[0].x == 0.0f);
    CHECK_NEAR(edit.nodes[0].y, 0.4, 1e-6);
    moveNode(edit, edit.count - 1, 0.2f, 2.0f);
    CHECK(edit.nodes[edit.count - 1].x == 1.0f);
    CHECK(edit.nodes[edit.count - 1].y == 1.0f);

    // The first and the last node cannot be removed.
    CHECK(!removeNode(edit, 0));
    CHECK(!removeNode(edit, edit.count - 1));
    CHECK(removeNode(edit, 1));
    CHECK(edit.count == 4);

    // A full curve takes no more nodes.
    Curve full = line;
    while (full.count < kMaxNodes)
        CHECK(insertNode(full, 0.5f, 0.5f) >= 0);
    CHECK(insertNode(full, 0.5f, 0.5f) == -1);
    char longText[512]{};
    formatCurve(full, longText, sizeof(longText));
    Curve longRead;
    CHECK(parseCurve(longText, longRead));
    CHECK(longRead.count == kMaxNodes);

    return test::result("curve");
}
