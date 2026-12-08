// The factory programs and the preset file format.

#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "Presets.hpp"
#include "check.h"

using namespace ducker::plugin;
namespace curves = ducker::dsp;

namespace {

bool sameCurve(const curves::Curve& a, const curves::Curve& b) {
    if (a.count != b.count)
        return false;
    for (std::size_t i = 0; i < a.count; ++i) {
        if (!test::near(a.nodes[i].x, b.nodes[i].x, 1e-4) ||
            !test::near(a.nodes[i].y, b.nodes[i].y, 1e-4) ||
            !test::near(a.nodes[i].tension, b.nodes[i].tension, 1e-4))
            return false;
    }
    return true;
}

bool parse(const std::string& text, Preset& preset) {
    return parsePreset(text.data(), text.size(), preset);
}

} // namespace

int main(const int argc, const char* const* const argv) {
    // Each program has its own name. A program has a curve of its own if,
    // and only if, its shape is Custom, and that curve is valid text.
    std::set<std::string> names;
    for (const Program& program : kPrograms) {
        CHECK(names.insert(program.name).second);
        CHECK(std::strlen(program.name) < kPresetNameSize);
        const bool custom =
            static_cast<int>(program.values[kParameterShape]) == kShapeCustom;
        CHECK(custom == (program.curve != nullptr));
        if (program.curve != nullptr) {
            curves::Curve curve;
            CHECK(curves::parseCurve(program.curve, curve));
            // The text is what formatCurve() writes for the curve.
            char text[512]{};
            curves::formatCurve(curve, text, sizeof(text));
            CHECK(std::strcmp(text, program.curve) == 0);
        }
    }
    // No two programs have the same settings.
    for (std::size_t a = 0; a < kPrograms.size(); ++a) {
        for (std::size_t b = a + 1; b < kPrograms.size(); ++b) {
            const bool same =
                kPrograms[a].values == kPrograms[b].values &&
                sameCurve(programCurve(kPrograms[a]),
                          programCurve(kPrograms[b]));
            CHECK(!same);
        }
    }
    CHECK(programIndex("Classic Pump") == 0);
    CHECK(programIndex("Kick Follower") == 14);
    CHECK(programIndex("") == -1);
    CHECK(programIndex("classic pump") == -1);

    // A preset that is written and read again is the same preset.
    for (const Program& program : kPrograms) {
        const Preset written = programPreset(program);
        Preset read;
        CHECK(parse(formatPreset(written), read));
        CHECK(read.name == written.name);
        for (std::uint32_t i = 0; i < kParameterCount; ++i)
            CHECK_NEAR(read.values[i], written.values[i], 1e-4);
        CHECK(sameCurve(read.curve, written.curve));
    }

    // Values with decimal places, a negative value, and a name with
    // characters that JSON escapes.
    {
        Preset preset = programPreset(kPrograms[0]);
        preset.name = "A \"quoted\" \\ name\twith \xC3\xA6";
        preset.values[kParameterOffset] = -12.3456f;
        preset.values[kParameterSplit] = 0.5f * 333.25f;
        preset.values[kParameterThreshold] = -0.05f;
        preset.curve = curves::makeCurve({{0.0f, 0.1234f, -0.75f},
                                          {0.3333f, 1.0f, 0.5f},
                                          {1.0f, 0.0f, 0.0f}});
        Preset read;
        CHECK(parse(formatPreset(preset), read));
        CHECK(read.name == preset.name);
        CHECK_NEAR(read.values[kParameterOffset], -12.3456, 1e-4);
        CHECK_NEAR(read.values[kParameterSplit], 166.625, 1e-4);
        CHECK_NEAR(read.values[kParameterThreshold], -0.05, 1e-4);
        CHECK(sameCurve(read.curve, preset.curve));
    }

    // A file does not hold Bypass and Monitor, and does not set them.
    {
        Preset preset = programPreset(kPrograms[0]);
        preset.values[kParameterBypass] = 1.0f;
        preset.values[kParameterMonitor] = 1.0f;
        const std::string text = formatPreset(preset);
        CHECK(text.find("dpf_bypass") == std::string::npos);
        CHECK(text.find("monitor") == std::string::npos);
        Preset read;
        CHECK(parse("{\"format\":\"ducker-preset\",\"parameters\":"
                    "{\"dpf_bypass\":1,\"monitor\":1,\"depth\":40}}",
                    read));
        CHECK(read.values[kParameterBypass] == 0.0f);
        CHECK(read.values[kParameterMonitor] == 0.0f);
        CHECK(read.values[kParameterDepth] == 40.0f);
    }

    // A file from another writer: other spacing, other order, unknown keys,
    // exponents, escapes, missing parameters.
    {
        Preset read;
        CHECK(parse("\xEF\xBB\xBF{ \"extra\" : {\"a\":[1,2,{\"b\":null}],"
                    "\"c\":true}, \"curve\":[[0,1,0],[1,0,0.25]],\r\n"
                    "\t\"parameters\":{\"shape\":8,\"depth\":5e1,"
                    "\"split\":2.5E+2,\"unknown\":3,\"offset\":-1.5e-1},"
                    "\"name\":\"Bl\\u00e5 \\/ \\u0041\","
                    "\"format\":\"ducker-preset\",\"version\":7}",
                    read));
        CHECK(read.name == "Bl\xC3\xA5 / A");
        CHECK(read.values[kParameterDepth] == 50.0f);
        CHECK(read.values[kParameterSplit] == 250.0f);
        CHECK_NEAR(read.values[kParameterOffset], -0.15, 1e-6);
        CHECK(read.values[kParameterShape] == 8.0f);
        // A parameter that is not in the file has its default value.
        CHECK(read.values[kParameterSmooth] ==
              kParameterSpecs[kParameterSmooth].defaultValue);
        CHECK(read.curve.count == 2);
        CHECK(read.curve.nodes[0].y == 1.0f);
        CHECK(read.curve.nodes[1].tension == 0.25f);
    }

    // The values are limited to the ranges, and the curve is made valid.
    {
        Preset read;
        CHECK(parse("{\"format\":\"ducker-preset\",\"parameters\":"
                    "{\"depth\":900,\"rate\":-4,\"shape\":3.6},"
                    "\"curve\":[[0.5,7,-9],[0.2,-1,0],[0.9,0.5,0]]}",
                    read));
        CHECK(read.values[kParameterDepth] == 100.0f);
        CHECK(read.values[kParameterRate] == 0.0f);
        CHECK(read.values[kParameterShape] == 4.0f);
        CHECK(read.curve.count == 3);
        CHECK(read.curve.nodes[0].x == 0.0f);
        CHECK(read.curve.nodes[0].y == 1.0f);
        CHECK(read.curve.nodes[0].tension == -1.0f);
        CHECK(read.curve.nodes[1].x >= read.curve.nodes[0].x);
        CHECK(read.curve.nodes[2].x == 1.0f);
    }

    // Without a curve, the preset has the curve of its shape.
    {
        Preset read;
        CHECK(parse("{\"format\":\"ducker-preset\",\"parameters\":"
                    "{\"shape\":4}}",
                    read));
        CHECK(sameCurve(read.curve, curves::factoryCurve(4)));
    }

    // More nodes than a curve can hold: the first 16 stay.
    {
        std::string text = "{\"format\":\"ducker-preset\",\"curve\":[";
        for (int i = 0; i <= 20; ++i) {
            text += i == 0 ? "[" : ",[";
            text += "0." + std::to_string(10 + i) + ",0.5,0]";
        }
        text += "]}";
        Preset read;
        CHECK(parse(text, read));
        CHECK(read.curve.count == curves::kMaxNodes);
    }

    // A long name is cut between two characters.
    {
        std::string name;
        for (int i = 0; i < 40; ++i)
            name += "\xC3\xB8";
        Preset preset = programPreset(kPrograms[0]);
        preset.name = name;
        Preset read;
        CHECK(parse(formatPreset(preset), read));
        CHECK(read.name.size() < kPresetNameSize);
        CHECK(read.name.size() % 2 == 0);
        CHECK(name.compare(0, read.name.size(), read.name) == 0);
    }

    // Text that is not a preset. `result` stays as it was.
    {
        Preset read = programPreset(kPrograms[3]);
        const char* const bad[] = {
            "",
            "   ",
            "[]",
            "null",
            "{",
            "{}",
            "{\"format\":\"other\"}",
            "{\"name\":\"No format\",\"parameters\":{\"depth\":1}}",
            "{\"format\":\"ducker-preset\",}",
            "{\"format\":\"ducker-preset\" \"name\":\"x\"}",
            "{\"format\":\"ducker-preset\",\"parameters\":{\"depth\":\"1\"}}",
            "{\"format\":\"ducker-preset\",\"parameters\":{\"depth\":}}",
            "{\"format\":\"ducker-preset\",\"parameters\":[1,2]}",
            "{\"format\":\"ducker-preset\",\"curve\":[[0,1],[1,1,0]]}",
            "{\"format\":\"ducker-preset\",\"curve\":[0,1,0]}",
            "{\"format\":\"ducker-preset\",\"name\":\"open",
            "{\"format\":\"ducker-preset\",\"name\":\"bad \\u12\"}",
            "{\"format\":\"ducker-preset\",\"x\":1e}",
            "{\"format\":\"ducker-preset\"} trailing",
        };
        for (const char* const text : bad) {
            if (parse(text, read))
                std::fprintf(stderr, "accepted: %s\n", text);
            CHECK(!parse(text, read));
        }
        CHECK(read.name == kPrograms[3].name);
        // Deep nesting ends with an error, not with a crash.
        const std::string deep = "{\"format\":\"ducker-preset\",\"x\":" +
                                 std::string(5000, '[') + "}";
        CHECK(!parse(deep, read));
        // The reader does not go past the given size.
        const std::string whole = formatPreset(programPreset(kPrograms[0]));
        for (std::size_t size = 0; size + 2 < whole.size(); size += 7)
            CHECK(!parsePreset(whole.data(), size, read));
    }

    // File names.
    CHECK(fileTitle("/a/b.c/Long Tail.json") == "Long Tail");
    CHECK(fileTitle("C:\\presets\\Deep.json") == "Deep");
    CHECK(fileTitle("plain") == "plain");
    CHECK(fileTitle(".hidden") == ".hidden");
    CHECK(presetFileName("/a/b.c/name") == "/a/b.c/name.json");
    CHECK(presetFileName("/a/name.json") == "/a/name.json");
    CHECK(presetFileName("name.txt") == "name.txt");
    CHECK(presetFileName("/a/.hidden") == "/a/.hidden.json");

    // A preset goes to a file and comes back. The folder is the first
    // argument of the program, or the current folder.
    {
        const std::string folder = argc > 1 ? argv[1] : ".";
        const std::string name =
            folder + "/ducker-preset-test.json";
        const Preset written = programPreset(kPrograms[10]);
        CHECK(writePresetFile(name.c_str(), written));
        Preset read;
        CHECK(readPresetFile(name.c_str(), read));
        CHECK(read.name == written.name);
        CHECK(read.values == written.values);
        CHECK(sameCurve(read.curve, written.curve));
        std::remove(name.c_str());
        CHECK(!readPresetFile(name.c_str(), read));
        CHECK(!writePresetFile((folder + "/no-such-folder/x.json").c_str(),
                               written));
    }

    return test::result("preset");
}
