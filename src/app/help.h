#ifndef GLIA_APP_HELP_H
#define GLIA_APP_HELP_H

#include "command.h"
#include "../cli/cli.h"
#include "../core/result.h"
#include <optional>
#include <string>

namespace glia::app {

// What "help", --help or -h was asked about: a command's name, or "" for everything.
// Checked before a command runs, so that asking for help never performs it.
std::optional<std::string> helpTopic(const glia::cli::ArgumentParser& parser);

glia::core::CommandResult showHelp(CommandRegistry& registry, const std::string& program, const std::string& topic);

}

#endif
