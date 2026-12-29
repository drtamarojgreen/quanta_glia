#include "xml_parser.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <system_error>

namespace glia::util {

namespace {
constexpr size_t kMaxXmlBytes = 4 * 1024 * 1024;
}

std::shared_ptr<XmlNode> XmlParser::parse(const std::string& path) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::string target = path;
    if (target.empty()) return nullptr;
    if (!fs::is_regular_file(target, ec)) {
        if (fs::path(target).is_absolute()) return nullptr;
        target = "../" + target;
        ec.clear();
        if (!fs::is_regular_file(target, ec)) return nullptr;
    }
    const auto size = fs::file_size(target, ec);
    if (ec || size > kMaxXmlBytes) return nullptr;

    std::ifstream file(target);
    if (!file.is_open()) return nullptr;

    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return parseText(content);
}

std::shared_ptr<XmlNode> XmlParser::parseText(const std::string& content) {
    size_t pos = 0;
    skipWhitespace(content, pos);
    while (pos + 2 <= content.length() && content.substr(pos, 2) == "<?") {
        size_t endDecl = content.find("?>", pos + 2);
        if (endDecl == std::string::npos) return nullptr;
        pos = endDecl + 2;
        skipWhitespace(content, pos);
    }
    if (pos + 2 <= content.length() && content.substr(pos, 2) == "<!") {
        size_t endDoc = content.find(">", pos + 2);
        if (endDoc == std::string::npos) return nullptr;
        pos = endDoc + 1;
        skipWhitespace(content, pos);
    }

    return parseElement(content, pos);
}

void XmlParser::skipWhitespace(const std::string& xml, size_t& pos) {
    while (pos < xml.length()) {
        while (pos < xml.length() && std::isspace(static_cast<unsigned char>(xml[pos]))) pos++;
        if (pos + 4 <= xml.length() && xml.substr(pos, 4) == "<!--") {
            size_t end = xml.find("-->", pos + 4);
            if (end == std::string::npos) {
                pos = xml.length();
                return;
            }
            pos = end + 3;
            continue;
        }
        break;
    }
}

std::shared_ptr<XmlNode> XmlParser::parseElement(const std::string& xml, size_t& pos) {
    if (pos >= xml.length() || xml[pos] != '<') return nullptr;
    pos++;

    auto node = std::make_shared<XmlNode>();
    size_t nameStart = pos;
    while (pos < xml.length() && !std::isspace(static_cast<unsigned char>(xml[pos])) && xml[pos] != '>' && xml[pos] != '/') pos++;
    node->name = xml.substr(nameStart, pos - nameStart);
    if (node->name.empty()) {
        pos = xml.length();
        return nullptr;
    }

    while (pos < xml.length() && xml[pos] != '>' && xml[pos] != '/') {
        skipWhitespace(xml, pos);
        if (pos >= xml.length()) return nullptr;
        if (xml[pos] == '>' || xml[pos] == '/') break;

        size_t attrStart = pos;
        while (pos < xml.length() && xml[pos] != '=' && xml[pos] != '>' && !std::isspace(static_cast<unsigned char>(xml[pos]))) pos++;
        std::string attrName = xml.substr(attrStart, pos - attrStart);
        skipWhitespace(xml, pos);
        if (attrName.empty() || pos >= xml.length() || xml[pos] != '=') {
            pos = xml.length();
            return nullptr;
        }
        pos++;
        skipWhitespace(xml, pos);
        if (pos >= xml.length() || (xml[pos] != '"' && xml[pos] != '\'')) {
            pos = xml.length();
            return nullptr;
        }

        char quote = xml[pos++];
        size_t valStart = pos;
        while (pos < xml.length() && xml[pos] != quote) pos++;
        if (pos >= xml.length()) return nullptr;
        node->attributes[attrName] = decodeEntities(xml.substr(valStart, pos - valStart));
        pos++;
        skipWhitespace(xml, pos);
    }

    if (pos >= xml.length()) return nullptr;
    if (xml[pos] == '/') {
        if (pos + 1 >= xml.length() || xml[pos + 1] != '>') {
            pos = xml.length();
            return nullptr;
        }
        pos += 2;
        return node;
    }
    if (xml[pos] != '>') {
        pos = xml.length();
        return nullptr;
    }
    pos++;

    bool closed = false;
    while (pos < xml.length()) {
        skipWhitespace(xml, pos);
        if (pos >= xml.length()) break;
        if (pos + 2 <= xml.length() && xml.substr(pos, 2) == "</") {
            size_t closeEnd = xml.find(">", pos + 2);
            if (closeEnd == std::string::npos) {
                pos = xml.length();
                return nullptr;
            }
            pos = closeEnd + 1;
            closed = true;
            break;
        }
        if (pos + 2 <= xml.length() && (xml.substr(pos, 2) == "<?" || xml.substr(pos, 2) == "<!")) {
            size_t endMark = xml.find(">", pos + 2);
            if (endMark == std::string::npos) {
                pos = xml.length();
                return nullptr;
            }
            pos = endMark + 1;
            continue;
        }
        if (xml[pos] == '<') {
            size_t before = pos;
            auto child = parseElement(xml, pos);
            if (!child || pos <= before) {
                pos = xml.length();
                return nullptr;
            }
            node->children.push_back(child);
        } else {
            size_t contStart = pos;
            while (pos < xml.length() && xml[pos] != '<') pos++;
            node->content += decodeEntities(xml.substr(contStart, pos - contStart));
        }
    }
    if (!closed) return nullptr;
    return node;
}

std::string XmlParser::decodeEntities(std::string s) {
    // &amp; goes last so that "&amp;lt;" decodes to the literal text "&lt;".
    const std::pair<const char*, const char*> entities[] = {
        {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}};
    for (const auto& [entity, text] : entities) {
        const std::string from = entity;
        for (size_t pos = s.find(from); pos != std::string::npos; pos = s.find(from, pos + 1))
            s.replace(pos, from.size(), text);
    }
    return s;
}

}
