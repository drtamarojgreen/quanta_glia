#include "tui_configuration.h"
#include "tui_container.h"
#include "../../util/string_utils.h"
#include "../../util/unicode.h"
#include <algorithm>
#include <sstream>

namespace glia::app::configuration {

namespace {
const std::string kHeading = "# Glia configuration";
// One line for each plugin, as a plugin's name can have almost anything in it.
const std::string kPluginOn = "plugin_on";
const std::string kPluginOff = "plugin_off";
constexpr size_t kLongestValue = 4096;

// The keys in the order of the file, with what each can be where that is fixed.
const std::vector<std::pair<std::string, std::vector<std::string>>>& settings() {
    static const std::vector<std::pair<std::string, std::vector<std::string>>> list = {
        {kTheme, {}}, {kTimeFormat, {"absolute", "relative"}}, {kTimeZone, {"local", "utc"}}, {kDense, {"on", "off"}},
    };
    return list;
}

bool isField(const std::string& key) {
    for (const auto& field : ContainerWorkspace::fieldInfo()) {
        if (field.configKey == key) return true;
    }
    return false;
}

bool safe(const std::string& text) {
    if (text.size() > kLongestValue) return false;
    for (size_t at = 0; at < text.size();) {
        const auto point = glia::util::codePointAt(text, at);
        if (!point.valid || point.value == '\t' || glia::util::unsafeToShow(point.value)) return false;
        at += point.size;
    }
    return true;
}
}

std::string write(const Values& values, const Selection& plugins) {
    std::string out = kHeading + "\n";
    const auto add = [&](const std::string& key) {
        const auto found = values.find(key);
        if (found != values.end()) out += key + ": " + yamlString(found->second) + "\n";
    };
    for (const auto& field : ContainerWorkspace::fieldInfo()) add(field.configKey);
    for (const auto& setting : settings()) add(setting.first);
    for (const auto& [name, on] : plugins) out += (on ? kPluginOn : kPluginOff) + ": " + yamlString(name) + "\n";
    return out;
}

bool owns(const std::filesystem::path& path, const std::string& content) {
    const bool named = path.filename().string() == ContainerWorkspace::kConfigName;
    return glia::util::startsWith(content, kHeading) || (named && recognizes(content));
}

bool recognizes(const std::string& content) {
    if (glia::util::startsWith(content, kHeading)) return true;
    std::istringstream in(content);
    for (std::string line; std::getline(in, line);) {
        if (glia::util::startsWith(glia::util::trim(line), "container_id:")) return true;
    }
    return false;
}

std::string read(const std::string& content, const std::vector<std::string>& themes, Values& values, Selection& plugins) {
    if (!recognizes(content)) return "The file isn't a Glia configuration";
    Values found;
    Selection selected;
    std::istringstream in(content);
    int number = 0;
    for (std::string line; std::getline(in, line);) {
        ++number;
        line = glia::util::trim(line);
        if (line.empty() || line[0] == '#' || line == "---") continue;
        const size_t colon = line.find(':');
        std::string value;
        const bool setting = colon != std::string::npos && yamlUnquote(glia::util::trim(line.substr(colon + 1)), value);
        if (!setting || !safe(value)) return "Line " + std::to_string(number) + " isn't a valid setting";
        const std::string key = glia::util::trim(line.substr(0, colon));
        if (key == kPluginOn || key == kPluginOff) {
            const bool on = key == kPluginOn;
            const bool repeated = selected.count(value) > 0 && selected[value] != on;
            if (value.empty() || repeated) return "Line " + std::to_string(number) + " isn't a valid setting";
            selected[value] = on;
            continue;
        }
        bool known = isField(key);
        for (const auto& [name, choices] : settings()) {
            if (name != key) continue;
            const auto& allowed = key == kTheme ? themes : choices;
            const bool valid = std::find(allowed.begin(), allowed.end(), value) != allowed.end();
            if (!valid) return "Line " + std::to_string(number) + " isn't a valid setting";
            known = true;
        }
        if (known) found[key] = value;
    }
    if (found.empty() && selected.empty()) return "The file has no settings";
    values = std::move(found);
    plugins = std::move(selected);
    return "";
}

}
