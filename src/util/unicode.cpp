#include "unicode.h"
#include "unicode_widths.h"
#include <algorithm>
#include <iterator>

namespace glia::util {

namespace {
constexpr char32_t kReplacement = 0xFFFD;
constexpr char32_t kJoiner = 0x200D;

template <size_t N>
bool within(const widths::Range (&table)[N], char32_t value) {
    const auto* found = std::lower_bound(std::begin(table), std::end(table), value,
                                         [](const widths::Range& range, char32_t wanted) {
                                             const bool before = range.last < wanted;
                                             return before;
                                         });
    return found != std::end(table) && found->first <= value;
}

int widthOf(char32_t value) {
    if (value == '\t') return 1;
    if (value < 0x20 || value == 0x7F) return 0;
    if (value < 0x80) return 1;
    if (within(widths::kZero, value)) return 0;
    return within(widths::kWide, value) ? 2 : 1;
}

bool extendsCharacter(char32_t value) {
    const bool mark = value >= 0x300 && value != 0xFEFF && within(widths::kZero, value) && !unsafeToShow(value);
    return mark || (value >= 0x1F3FB && value <= 0x1F3FF);  // skin tones
}

bool regional(char32_t value) {
    const bool letter = value >= 0x1F1E6 && value <= 0x1F1FF;
    return letter;
}

bool continues(unsigned char byte) {
    const bool inside = (byte & 0xC0) == 0x80;
    return inside;
}
}

CodePoint codePointAt(const std::string& text, size_t at) {
    CodePoint point;
    if (at >= text.size()) {
        point.size = 0;
        return point;
    }
    const auto lead = static_cast<unsigned char>(text[at]);
    size_t size = 1;
    char32_t value = lead;
    char32_t least = 0;
    if (lead >= 0xC0 && lead < 0xE0) {
        size = 2;
        value = lead & 0x1F;
        least = 0x80;
    } else if (lead >= 0xE0 && lead < 0xF0) {
        size = 3;
        value = lead & 0x0F;
        least = 0x800;
    } else if (lead >= 0xF0 && lead < 0xF8) {
        size = 4;
        value = lead & 0x07;
        least = 0x10000;
    } else if (lead >= 0x80) {
        point.valid = false;
    }
    for (size_t i = 1; i < size && point.valid; ++i) {
        if (at + i >= text.size() || !continues(static_cast<unsigned char>(text[at + i]))) point.valid = false;
        else value = (value << 6) | (static_cast<unsigned char>(text[at + i]) & 0x3F);
    }
    if (point.valid && (value < least || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))) point.valid = false;
    point.value = point.valid ? value : kReplacement;
    point.size = point.valid ? size : 1;
    point.width = widthOf(point.value);
    return point;
}

void appendUtf8(std::string& out, char32_t value) {
    if (value < 0x80) {
        out += static_cast<char>(value);
    } else if (value < 0x800) {
        out += static_cast<char>(0xC0 | (value >> 6));
        out += static_cast<char>(0x80 | (value & 0x3F));
    } else if (value < 0x10000) {
        out += static_cast<char>(0xE0 | (value >> 12));
        out += static_cast<char>(0x80 | ((value >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (value & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (value >> 18));
        out += static_cast<char>(0x80 | ((value >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((value >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (value & 0x3F));
    }
}

size_t nextCluster(const std::string& text, size_t at) {
    if (at >= text.size()) return text.size();
    const CodePoint first = codePointAt(text, at);
    size_t end = at + first.size;
    if (first.value < 0x20) return end;
    if (regional(first.value) && end < text.size()) {
        const CodePoint second = codePointAt(text, end);
        if (regional(second.value)) return end + second.size;
    }
    bool joined = false;
    while (end < text.size()) {
        const CodePoint next = codePointAt(text, end);
        if (!joined && !extendsCharacter(next.value)) break;
        if (next.value < 0x20) break;
        joined = next.value == kJoiner;
        end += next.size;
    }
    return end;
}

size_t clusterStart(const std::string& text, size_t at) {
    if (at >= text.size()) return text.size();
    size_t start = 0;
    // ASCII followed by ASCII is always a boundary, so the search can begin there.
    for (size_t i = at; i > 0; --i) {
        if (static_cast<unsigned char>(text[i]) < 0x80 && static_cast<unsigned char>(text[i - 1]) < 0x80) {
            start = i;
            break;
        }
    }
    for (size_t next = nextCluster(text, start); next <= at; next = nextCluster(text, start)) start = next;
    return start;
}

size_t previousCluster(const std::string& text, size_t at) {
    if (at == 0) return 0;
    return clusterStart(text, std::min(at, text.size()) - 1);
}

int textWidth(const std::string& text) {
    int width = 0;
    for (size_t at = 0; at < text.size();) {
        const CodePoint point = codePointAt(text, at);
        width += point.width;
        at += point.size;
    }
    return width;
}

size_t byteAtColumn(const std::string& text, int column) {
    int used = 0;
    for (size_t at = 0; at < text.size();) {
        const size_t next = nextCluster(text, at);
        used += textWidth(text.substr(at, next - at));
        if (used > column) return at;
        at = next;
    }
    return text.size();
}

bool breaksAnywhere(char32_t value) {
    const bool ideographic = (value >= 0x2E80 && value <= 0x9FFF) || (value >= 0xAC00 && value <= 0xD7AF) ||
                             (value >= 0xF900 && value <= 0xFAFF) || (value >= 0xFF00 && value <= 0xFF60) ||
                             (value >= 0x20000 && value <= 0x3FFFF);
    return ideographic;
}

bool staysWithPrevious(char32_t value) {
    const std::u32string closing = U"、。，．：；？！）】》」』〉〕ー％";
    const bool sticks = closing.find(value) != std::u32string::npos;
    return sticks;
}

bool unsafeToShow(char32_t value) {
    const bool control = (value < 0x20 && value != '\t') || (value >= 0x7F && value <= 0x9F);
    const bool reorders = (value >= 0x202A && value <= 0x202E) || (value >= 0x2066 && value <= 0x2069);
    return control || reorders;
}

}
