#include "state.h"
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <system_error>

namespace glia::core {

namespace {
constexpr size_t kMaxStateBytes = 1024 * 1024;

std::string escapeJson(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    return out;
}

bool readJsonString(const std::string& content, size_t& pos, std::string& out) {
    if (pos >= content.size() || content[pos] != '"') return false;
    ++pos;
    out.clear();
    while (pos < content.size()) {
        const char c = content[pos++];
        if (c == '"') return true;
        if (c == '\\') {
            if (pos >= content.size()) return false;
            const char esc = content[pos++];
            if (esc == 'n') out += '\n';
            else if (esc == 'r') out += '\r';
            else if (esc == 't') out += '\t';
            else out += esc;
        } else {
            out += c;
        }
    }
    return false;
}
}

std::map<std::string, std::string>& State::data() {
    static std::map<std::string, std::string> instance;
    return instance;
}

void State::set(const std::string& key, const std::string& val) {
    data()[key] = val;
}

std::string State::get(const std::string& key, const std::string& defaultVal) {
    if (data().count(key)) return data().at(key);
    return defaultVal;
}

void State::save(const std::string& path) {
    std::ofstream out(path);
    if (!out.is_open()) return;
    out << "{\n";
    for (auto it = data().begin(); it != data().end(); ++it) {
        out << "  \"" << escapeJson(it->first) << "\": \"" << escapeJson(it->second) << "\"";
        if (std::next(it) != data().end()) out << ",";
        out << "\n";
    }
    out << "}\n";
}

void State::load(const std::string& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > kMaxStateBytes) return;

    std::ifstream file(path);
    if (!file.is_open()) return;
    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    size_t pos = 0;
    while (pos < content.size()) {
        while (pos < content.size() && content[pos] != '"') ++pos;
        if (pos >= content.size()) break;
        std::string key;
        if (!readJsonString(content, pos, key)) break;
        while (pos < content.size() && std::isspace(static_cast<unsigned char>(content[pos]))) ++pos;
        if (pos >= content.size() || content[pos] != ':') continue;
        ++pos;
        while (pos < content.size() && std::isspace(static_cast<unsigned char>(content[pos]))) ++pos;
        std::string val;
        if (readJsonString(content, pos, val)) {
            data()[key] = val;
        }
    }
}
}
