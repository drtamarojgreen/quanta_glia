#include "plugins.h"
#include "../util/fs_utils.h"
#include "../util/string_utils.h"
#include "../util/unicode.h"
#include "../util/user_files.h"
#include "../util/xml_parser.h"
#include <algorithm>
#include <filesystem>
#include <sstream>
#include <system_error>

namespace glia::app::plugins {

namespace fs = std::filesystem;

namespace {
constexpr size_t kLargestList = 64 * 1024;

fs::path offFile() {
    const fs::path home(glia::util::gliaHome());
    return home / "plugins.disabled";
}

// A name has to fit on a line of the files that the selection is saved in.
bool storable(const std::string& name) {
    if (name.empty() || glia::util::trim(name) != name) return false;
    for (size_t at = 0; at < name.size();) {
        const auto point = glia::util::codePointAt(name, at);
        if (!point.valid || point.value == '\t' || glia::util::unsafeToShow(point.value)) return false;
        at += point.size;
    }
    return true;
}
}

std::vector<Plugin> installed() {
    std::vector<Plugin> list;
    const fs::path directory = fs::path(glia::util::gliaHome()) / "plugins";
    std::error_code error;
    if (!fs::is_directory(directory, error)) return list;
    for (fs::directory_iterator it(directory, fs::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error)) {
        if (it->path().extension() != ".xml") continue;
        Plugin plugin;
        plugin.name = it->path().stem().string();
        if (!storable(plugin.name)) continue;
        const auto root = glia::util::XmlParser::parse(it->path().string());
        if (!root || (root->name != "plugin" && root->name != "glia_rules")) continue;
        for (const auto& child : root->children) {
            if (child->name != "command") continue;
            CommandMetadata meta;
            meta.name = child->getAttribute("name");
            meta.description = child->getAttribute("description");
            meta.type = child->getAttribute("type");
            meta.target = child->getAttribute("target");
            meta.plugin = plugin.name;
            plugin.commands.push_back(meta);
        }
        list.push_back(std::move(plugin));
    }
    std::sort(list.begin(), list.end(), [](const Plugin& a, const Plugin& b) {
        const bool before = a.name < b.name;
        return before;
    });
    return list;
}

std::set<std::string> turnedOff() {
    std::set<std::string> names;
    std::string content;
    if (!glia::util::readUserFile(offFile(), content, kLargestList).empty()) return names;
    std::istringstream in(content);
    for (std::string line; std::getline(in, line);) {
        line = glia::util::trim(line);
        if (!line.empty()) names.insert(line);
    }
    return names;
}

std::string saveTurnedOff(const std::set<std::string>& names) {
    std::string text;
    for (const auto& name : names) text += name + "\n";
    std::error_code error;
    fs::create_directories(glia::util::gliaHome(), error);
    return glia::util::writePrivately(offFile(), text);
}

}
