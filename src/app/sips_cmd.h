#ifndef GLIA_APP_SIPS_CMD_H
#define GLIA_APP_SIPS_CMD_H

#include "command.h"

namespace glia::app {

// sorrel sips [FILE|DIRECTORY] [--porcelain]: the completed sips of sorrel_checkouts.md.
class SipsCommand : public Command {
public:
    static const char* const kName;
    std::string name() const override;
    std::string description() const override;
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

}

#endif
