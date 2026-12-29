#include "json_value.h"
#include <cstdint>

namespace glia::util::json {

namespace {
constexpr int kDeepest = 64;

class Reader {
public:
    explicit Reader(const std::string& text) : m_text(text) {}

    std::string read(Value& value) {
        value = Value();
        skipSpace();
        if (!element(value, 0)) return problem();
        skipSpace();
        if (m_at != m_text.size()) return "Unexpected text after the JSON value at " + std::to_string(m_at);
        return "";
    }

private:
    std::string problem() const {
        const std::string where = m_problem.empty() ? "Invalid JSON" : m_problem;
        return where + " at " + std::to_string(m_at);
    }

    bool fail(const std::string& why) {
        if (m_problem.empty()) m_problem = why;
        return false;
    }

    void skipSpace() {
        while (m_at < m_text.size() && (m_text[m_at] == ' ' || m_text[m_at] == '\n' || m_text[m_at] == '\r' || m_text[m_at] == '\t')) ++m_at;
    }

    bool literal(const char* word) {
        const std::string expected(word);
        if (m_text.compare(m_at, expected.size(), expected) != 0) return fail("Unknown word");
        m_at += expected.size();
        return true;
    }

    bool element(Value& value, int depth) {
        if (depth > kDeepest) return fail("JSON nested too deeply");
        if (m_at >= m_text.size()) return fail("JSON ends early");
        const char c = m_text[m_at];
        if (c == '{') return object(value, depth);
        if (c == '[') return array(value, depth);
        if (c == '"') {
            value.type = Value::Type::String;
            return string(value.text);
        }
        if (c == 't') {
            value.type = Value::Type::Bool;
            value.boolean = true;
            return literal("true");
        }
        if (c == 'f') {
            value.type = Value::Type::Bool;
            return literal("false");
        }
        if (c == 'n') return literal("null");
        return number(value);
    }

    bool number(Value& value) {
        const size_t start = m_at;
        if (m_at < m_text.size() && m_text[m_at] == '-') ++m_at;
        while (m_at < m_text.size()) {
            const char c = m_text[m_at];
            const bool part = (c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-';
            if (!part) break;
            ++m_at;
        }
        if (m_at == start) return fail("Expected a JSON value");
        value.type = Value::Type::Number;
        value.text = m_text.substr(start, m_at - start);
        return true;
    }

    bool hex(uint32_t& unit) {
        if (m_at + 4 > m_text.size()) return fail("Short \\u escape");
        unit = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = m_text[m_at++];
            unit <<= 4;
            if (c >= '0' && c <= '9') unit |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') unit |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') unit |= static_cast<uint32_t>(c - 'A' + 10);
            else return fail("Invalid \\u escape");
        }
        return true;
    }

    static void append(std::string& out, uint32_t point) {
        if (point < 0x80) {
            out += static_cast<char>(point);
        } else if (point < 0x800) {
            out += static_cast<char>(0xC0 | (point >> 6));
            out += static_cast<char>(0x80 | (point & 0x3F));
        } else if (point < 0x10000) {
            out += static_cast<char>(0xE0 | (point >> 12));
            out += static_cast<char>(0x80 | ((point >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (point & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (point >> 18));
            out += static_cast<char>(0x80 | ((point >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((point >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (point & 0x3F));
        }
    }

    bool string(std::string& out) {
        ++m_at;  // the opening quote
        out.clear();
        while (m_at < m_text.size()) {
            const char c = m_text[m_at++];
            if (c == '"') return true;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (m_at >= m_text.size()) break;
            const char escape = m_text[m_at++];
            switch (escape) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    uint32_t unit = 0;
                    if (!hex(unit)) return false;
                    if (unit >= 0xD800 && unit <= 0xDBFF && m_text.compare(m_at, 2, "\\u") == 0) {
                        m_at += 2;
                        uint32_t low = 0;
                        if (!hex(low)) return false;
                        if (low < 0xDC00 || low > 0xDFFF) return fail("Unpaired surrogate");
                        unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
                    }
                    append(out, unit);
                    break;
                }
                default: return fail("Unknown escape");
            }
        }
        return fail("Unterminated string");
    }

    bool array(Value& value, int depth) {
        value.type = Value::Type::Array;
        ++m_at;
        skipSpace();
        if (m_at < m_text.size() && m_text[m_at] == ']') {
            ++m_at;
            return true;
        }
        while (true) {
            Value item;
            skipSpace();
            if (!element(item, depth + 1)) return false;
            value.items.push_back(std::move(item));
            skipSpace();
            if (m_at >= m_text.size()) return fail("Unterminated array");
            const char c = m_text[m_at++];
            if (c == ']') return true;
            if (c != ',') return fail("Expected , or ]");
        }
    }

    bool object(Value& value, int depth) {
        value.type = Value::Type::Object;
        ++m_at;
        skipSpace();
        if (m_at < m_text.size() && m_text[m_at] == '}') {
            ++m_at;
            return true;
        }
        while (true) {
            skipSpace();
            if (m_at >= m_text.size() || m_text[m_at] != '"') return fail("Expected a member name");
            std::string key;
            if (!string(key)) return false;
            skipSpace();
            if (m_at >= m_text.size() || m_text[m_at] != ':') return fail("Expected :");
            ++m_at;
            skipSpace();
            Value member;
            if (!element(member, depth + 1)) return false;
            value.members.emplace_back(std::move(key), std::move(member));
            skipSpace();
            if (m_at >= m_text.size()) return fail("Unterminated object");
            const char c = m_text[m_at++];
            if (c == '}') return true;
            if (c != ',') return fail("Expected , or }");
        }
    }

    const std::string& m_text;
    size_t m_at = 0;
    std::string m_problem;
};
}

const Value* Value::find(const std::string& key) const {
    for (const auto& member : members) {
        if (member.first == key) return &member.second;
    }
    return nullptr;
}

std::string Value::string(const std::string& key) const {
    const Value* member = find(key);
    const bool text = member && member->type == Type::String;
    return text ? member->text : std::string();
}

std::string quote(const std::string& text) {
    static const char* const kDigits = "0123456789abcdef";
    std::string out = "\"";
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (byte < 0x20) {
                    out += "\\u00";
                    out += kDigits[byte >> 4];
                    out += kDigits[byte & 0x0F];
                } else {
                    out += c;
                }
        }
    }
    out += "\"";
    return out;
}

std::string parse(const std::string& text, Value& value) {
    Reader reader(text);
    const std::string problem = reader.read(value);
    return problem;
}

}
