#pragma once

// A preset: a name, a value for each parameter, and the curve for Shape
// Custom. A preset file is JSON text:
//
//   {
//     "format": "ducker-preset",
//     "version": 1,
//     "name": "Long Tail",
//     "parameters": { "depth": 100, "smooth": 25, ... },
//     "curve": [[0, 0, 0], [0.06, 0, -0.25], [1, 1, 0]]
//   }
//
// - The keys of "parameters" are the parameter symbols of Parameters.hpp.
//   Bypass and Monitor are not in a file. A parameter that is not in the
//   file gets its default value.
// - Each entry of "curve" is one node: position, level, tension.
// - A reader ignores the keys that it does not know.
// - The numbers have a point as the decimal mark on every system. The code
//   does not use the number functions of the C library, because their
//   decimal mark depends on the locale of the host.

#include "Parameters.hpp"
#include "curve.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <cwchar>
#endif

namespace ducker::plugin {

inline constexpr const char* kPresetFormat = "ducker-preset";
inline constexpr int kPresetVersion = 1;
inline constexpr const char* kPresetExtension = ".json";
// The longest name, in bytes.
inline constexpr std::size_t kPresetNameSize = 64;

struct Preset {
    std::string name;
    std::array<float, kParameterCount> values{};
    dsp::Curve curve;
};

// A preset file does not hold these parameters, and a preset does not
// change them.
inline constexpr bool presetHolds(const std::uint32_t index) noexcept {
    return index < kParameterCount && index != kParameterBypass &&
           index != kParameterMonitor;
}

// The curve of a factory program: its own curve, or the curve of its shape.
inline dsp::Curve programCurve(const Program& program) noexcept {
    dsp::Curve curve;
    if (program.curve != nullptr && dsp::parseCurve(program.curve, curve))
        return curve;
    return dsp::factoryCurve(static_cast<int>(program.values[kParameterShape]));
}

inline Preset programPreset(const Program& program) {
    return {program.name, program.values, programCurve(program)};
}

// The number of the factory program with this name, or -1.
inline int programIndex(const char* const name) noexcept {
    for (std::size_t i = 0; i < kPrograms.size(); ++i) {
        if (std::strcmp(kPrograms[i].name, name) == 0)
            return static_cast<int>(i);
    }
    return -1;
}

namespace detail {

// A number with at most four decimal places and no zeros at the end.
inline void appendNumber(std::string& text, const double value) {
    long scaled = std::lround(value * 10000.0);
    if (scaled < 0) {
        text += '-';
        scaled = -scaled;
    }
    text += std::to_string(scaled / 10000);
    long fraction = scaled % 10000;
    if (fraction == 0)
        return;
    char digits[5] = {
        static_cast<char>('0' + fraction / 1000),
        static_cast<char>('0' + fraction / 100 % 10),
        static_cast<char>('0' + fraction / 10 % 10),
        static_cast<char>('0' + fraction % 10),
        '\0',
    };
    for (int i = 3; i >= 0 && digits[i] == '0'; --i)
        digits[i] = '\0';
    text += '.';
    text += digits;
}

inline void appendString(std::string& text, const std::string& value) {
    static constexpr char kHex[] = "0123456789abcdef";
    text += '"';
    for (const char character : value) {
        const auto code = static_cast<unsigned char>(character);
        if (character == '"' || character == '\\') {
            text += '\\';
            text += character;
        } else if (code < 0x20) {
            text += "\\u00";
            text += kHex[code >> 4];
            text += kHex[code & 15];
        } else {
            text += character;
        }
    }
    text += '"';
}

// A reader of JSON text. After an error, `ok` is false and every function
// returns at once.
struct JsonReader {
    const char* at;
    const char* end;
    bool ok = true;

    void fail() noexcept { ok = false; }

    void space() noexcept {
        while (at < end &&
               (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r'))
            ++at;
    }

    // True if the next character is `character`. The reader goes past it.
    bool take(const char character) noexcept {
        space();
        if (!ok || at >= end || *at != character)
            return false;
        ++at;
        return true;
    }

    void expect(const char character) noexcept {
        if (!take(character))
            fail();
    }

    bool word(const char* const text) noexcept {
        const std::size_t length = std::strlen(text);
        if (static_cast<std::size_t>(end - at) < length ||
            std::strncmp(at, text, length) != 0)
            return false;
        at += length;
        return true;
    }

    int hexDigit() noexcept {
        if (at >= end) {
            fail();
            return 0;
        }
        const char c = *at++;
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        fail();
        return 0;
    }

    std::string string() {
        std::string result;
        expect('"');
        while (ok) {
            if (at >= end) {
                fail();
                break;
            }
            const char c = *at++;
            if (c == '"')
                break;
            if (c != '\\') {
                result += c;
                continue;
            }
            if (at >= end) {
                fail();
                break;
            }
            const char escape = *at++;
            switch (escape) {
            case 'n':
                result += '\n';
                break;
            case 't':
                result += '\t';
                break;
            case 'r':
                result += '\r';
                break;
            case 'b':
                result += '\b';
                break;
            case 'f':
                result += '\f';
                break;
            case 'u': {
                unsigned code = 0;
                for (int i = 0; i < 4; ++i)
                    code = code * 16 + static_cast<unsigned>(hexDigit());
                // The text is UTF-8. A code above U+FFFF comes as two
                // escapes; each half becomes a question mark.
                if (code >= 0xD800 && code <= 0xDFFF) {
                    result += '?';
                } else if (code < 0x80) {
                    result += static_cast<char>(code);
                } else if (code < 0x800) {
                    result += static_cast<char>(0xC0 | (code >> 6));
                    result += static_cast<char>(0x80 | (code & 0x3F));
                } else {
                    result += static_cast<char>(0xE0 | (code >> 12));
                    result += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                    result += static_cast<char>(0x80 | (code & 0x3F));
                }
                break;
            }
            default:
                // A quote, a backslash or a slash.
                result += escape;
                break;
            }
        }
        return result;
    }

    double number() noexcept {
        space();
        const char* const start = at;
        const bool negative = at < end && *at == '-';
        if (negative)
            ++at;
        double value = 0.0;
        int digits = 0;
        for (; at < end && *at >= '0' && *at <= '9'; ++at, ++digits)
            value = value * 10.0 + (*at - '0');
        if (at < end && *at == '.') {
            ++at;
            double place = 0.1;
            for (; at < end && *at >= '0' && *at <= '9';
                 ++at, ++digits, place *= 0.1)
                value += (*at - '0') * place;
        }
        if (digits == 0) {
            at = start;
            fail();
            return 0.0;
        }
        if (at < end && (*at == 'e' || *at == 'E')) {
            ++at;
            const bool down = at < end && *at == '-';
            if (at < end && (*at == '-' || *at == '+'))
                ++at;
            int exponent = 0;
            int exponentDigits = 0;
            for (; at < end && *at >= '0' && *at <= '9'; ++at, ++exponentDigits)
                exponent = std::min(exponent * 10 + (*at - '0'), 400);
            if (exponentDigits == 0)
                fail();
            value *= std::pow(10.0, down ? -exponent : exponent);
        }
        return negative ? -value : value;
    }

    // Go past one value of any type.
    void skip(const int depth = 0) {
        space();
        if (!ok || at >= end || depth > 32) {
            fail();
            return;
        }
        if (*at == '"') {
            string();
        } else if (*at == '{') {
            ++at;
            if (take('}'))
                return;
            do {
                string();
                expect(':');
                skip(depth + 1);
            } while (ok && take(','));
            expect('}');
        } else if (*at == '[') {
            ++at;
            if (take(']'))
                return;
            do {
                skip(depth + 1);
            } while (ok && take(','));
            expect(']');
        } else if (!word("true") && !word("false") && !word("null")) {
            number();
        }
    }
};

} // namespace detail

inline std::string formatPreset(const Preset& preset) {
    std::string text = "{\n  \"format\": \"";
    text += kPresetFormat;
    text += "\",\n  \"version\": ";
    text += std::to_string(kPresetVersion);
    text += ",\n  \"name\": ";
    detail::appendString(text, preset.name);
    text += ",\n  \"parameters\": {";
    bool first = true;
    for (std::uint32_t i = 0; i < kParameterCount; ++i) {
        if (!presetHolds(i))
            continue;
        text += first ? "\n    \"" : ",\n    \"";
        first = false;
        text += kParameterSpecs[i].symbol;
        text += "\": ";
        detail::appendNumber(text, preset.values[i]);
    }
    text += "\n  },\n  \"curve\": [";
    for (std::size_t i = 0; i < preset.curve.count; ++i) {
        const dsp::Node& node = preset.curve.nodes[i];
        text += i == 0 ? "\n    [" : ",\n    [";
        detail::appendNumber(text, node.x);
        text += ", ";
        detail::appendNumber(text, node.y);
        text += ", ";
        detail::appendNumber(text, node.tension);
        text += ']';
    }
    text += "\n  ]\n}\n";
    return text;
}

// Read a preset file. Returns false, and leaves `result` as it is, if the
// text is not JSON or not a preset of this plugin. The values are limited to
// the ranges of the parameters.
inline bool parsePreset(const char* const text, const std::size_t size,
                        Preset& result) {
    Preset preset;
    for (std::uint32_t i = 0; i < kParameterCount; ++i)
        preset.values[i] = kParameterSpecs[i].defaultValue;
    preset.curve = dsp::factoryCurve(0);
    bool isPreset = false;
    bool hasCurve = false;

    detail::JsonReader reader{text, text + size};
    // A byte order mark at the start is not part of the text.
    if (size >= 3 && std::memcmp(text, "\xEF\xBB\xBF", 3) == 0)
        reader.at += 3;
    reader.expect('{');
    if (!reader.take('}')) {
        do {
            const std::string key = reader.string();
            reader.expect(':');
            if (key == "format") {
                isPreset = reader.string() == kPresetFormat;
            } else if (key == "name") {
                preset.name = reader.string();
            } else if (key == "parameters") {
                reader.expect('{');
                if (reader.take('}'))
                    continue;
                do {
                    const std::string symbol = reader.string();
                    reader.expect(':');
                    const double value = reader.number();
                    for (std::uint32_t i = 0; i < kParameterCount; ++i) {
                        if (presetHolds(i) &&
                            symbol == kParameterSpecs[i].symbol)
                            preset.values[i] =
                                clampParameter(i, static_cast<float>(value));
                    }
                } while (reader.ok && reader.take(','));
                reader.expect('}');
            } else if (key == "curve") {
                dsp::Curve curve;
                curve.count = 0;
                reader.expect('[');
                if (!reader.take(']')) {
                    do {
                        dsp::Node node{};
                        reader.expect('[');
                        node.x = static_cast<float>(reader.number());
                        reader.expect(',');
                        node.y = static_cast<float>(reader.number());
                        reader.expect(',');
                        node.tension = static_cast<float>(reader.number());
                        reader.expect(']');
                        if (curve.count < dsp::kMaxNodes)
                            curve.nodes[curve.count++] = node;
                    } while (reader.ok && reader.take(','));
                    reader.expect(']');
                }
                if (curve.count >= 2) {
                    preset.curve = dsp::sanitised(curve);
                    hasCurve = true;
                }
            } else {
                reader.skip();
            }
        } while (reader.ok && reader.take(','));
        reader.expect('}');
    }
    // Only white space may follow the object.
    reader.space();
    if (!reader.ok || reader.at != reader.end || !isPreset)
        return false;
    // A file with a factory shape and no curve gets the curve of the shape.
    if (!hasCurve)
        preset.curve =
            dsp::factoryCurve(static_cast<int>(preset.values[kParameterShape]));
    // Keep whole characters: cut at the start of a UTF-8 sequence.
    if (preset.name.size() >= kPresetNameSize) {
        std::size_t length = kPresetNameSize - 1;
        while (length > 0 &&
               (static_cast<unsigned char>(preset.name[length]) & 0xC0) == 0x80)
            --length;
        preset.name.resize(length);
    }
    result = preset;
    return true;
}

// Open a file. The name is UTF-8 text on every system.
inline std::FILE* openFile(const char* const name, const bool write) {
#ifdef _WIN32
    // Windows takes the name as UTF-16. The conversion is here, because the
    // header of the Windows API defines macros with common names.
    std::wstring wide;
    const auto* at = reinterpret_cast<const unsigned char*>(name);
    while (*at != 0) {
        unsigned long code = *at++;
        int more = code >= 0xF0 ? 3 : code >= 0xE0 ? 2 : code >= 0xC0 ? 1 : 0;
        if (more > 0)
            code &= 0x3FU >> more;
        for (; more > 0 && (*at & 0xC0) == 0x80; --more)
            code = (code << 6) | (*at++ & 0x3F);
        if (code >= 0x10000) {
            code -= 0x10000;
            wide += static_cast<wchar_t>(0xD800 + (code >> 10));
            wide += static_cast<wchar_t>(0xDC00 + (code & 0x3FF));
        } else {
            wide += static_cast<wchar_t>(code);
        }
    }
    // The Microsoft headers mark _wfopen as deprecated. Its replacement is
    // not in every MinGW runtime.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
    return _wfopen(wide.c_str(), write ? L"wb" : L"rb");
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#else
    return std::fopen(name, write ? "wb" : "rb");
#endif
}

// The name of a file without its folders and without its extension.
inline std::string fileTitle(const std::string& name) {
    const std::size_t slash = name.find_last_of("/\\");
    std::string title =
        slash == std::string::npos ? name : name.substr(slash + 1);
    const std::size_t dot = title.rfind('.');
    if (dot != std::string::npos && dot > 0)
        title.resize(dot);
    return title;
}

// The file name to save to: a name without an extension gets ".json".
inline std::string presetFileName(const std::string& name) {
    const std::size_t slash = name.find_last_of("/\\");
    const std::size_t start = slash == std::string::npos ? 0 : slash + 1;
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot <= start)
        return name + kPresetExtension;
    return name;
}

inline bool writePresetFile(const char* const name, const Preset& preset) {
    const std::string text = formatPreset(preset);
    std::FILE* const file = openFile(name, true);
    if (file == nullptr)
        return false;
    const bool written =
        std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && written;
}

// False if the file cannot be read or is not a preset. A preset file is
// small: a file of 64 KiB or more is not a preset.
inline bool readPresetFile(const char* const name, Preset& result) {
    static constexpr std::size_t kLimit = 65536;
    std::FILE* const file = openFile(name, false);
    if (file == nullptr)
        return false;
    std::string text(kLimit, '\0');
    text.resize(std::fread(text.data(), 1, kLimit, file));
    std::fclose(file);
    return text.size() < kLimit &&
           parsePreset(text.data(), text.size(), result);
}

} // namespace ducker::plugin
