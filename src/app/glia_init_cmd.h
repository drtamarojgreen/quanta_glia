#ifndef GLIA_APP_GLIA_INIT_CMD_H
#define GLIA_APP_GLIA_INIT_CMD_H

#include "command.h"

namespace glia::app {

class GliaInitCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

}

#endif
