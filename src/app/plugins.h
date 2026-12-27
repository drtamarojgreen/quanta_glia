#ifndef GLIA_APP_PLUGINS_H
#define GLIA_APP_PLUGINS_H

#include "command_loader.h"
#include <set>
#include <string>
#include <vector>

// Plugins are the XML files in ~/.glia/plugins, each with commands. All are on, besides
// those named in ~/.glia/plugins.disabled, which a cloned repository can't change.
namespace glia::app::plugins {

struct Plugin {
    std::string name;  // the file's, without .xml
    std::vector<CommandMetadata> commands;
};

std::vector<Plugin> installed();
std::set<std::string> turnedOff();
// Returns what went wrong, or "".
std::string saveTurnedOff(const std::set<std::string>& names);

}

#endif
