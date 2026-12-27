#ifndef GLIA_APP_TUI_CONFIGURATION_H
#define GLIA_APP_TUI_CONFIGURATION_H

#include <cstddef>
#include <map>
#include <filesystem>
#include <string>
#include <vector>

namespace glia::app {

// What the File menu saves and loads: the Container panel's fields and four settings, by
// their keys in the file. The file extends the format of glia_container.yaml.
namespace configuration {

using Values = std::map<std::string, std::string>;
// Plugins by name, and whether each is on.
using Selection = std::map<std::string, bool>;

constexpr size_t kLargestFile = 64 * 1024;

inline const std::string kTheme = "theme";
inline const std::string kTimeFormat = "time_format";
inline const std::string kTimeZone = "time_zone";
inline const std::string kDense = "dense_mode";

std::string write(const Values& values, const Selection& plugins = {});

// Whether it is Glia's own file by its heading or its name, so that it opens as one and can
// be replaced by one. A line such as container_id: can be in anyone's YAML.
bool owns(const std::filesystem::path& path, const std::string& content);
// Whether the content can be loaded as a configuration.
bool recognizes(const std::string& content);

// Checks every value before it returns any. Returns what is wrong, or "".
std::string read(const std::string& content, const std::vector<std::string>& themes, Values& values, Selection& plugins);

}

}

#endif
