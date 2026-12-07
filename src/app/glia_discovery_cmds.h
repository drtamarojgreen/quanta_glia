#ifndef GLIA_APP_GLIA_DISCOVERY_CMDS_H
#define GLIA_APP_GLIA_DISCOVERY_CMDS_H
#include "command.h"
namespace glia::app {
class DiscoverCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};
class GateCheckCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};
}
#endif
