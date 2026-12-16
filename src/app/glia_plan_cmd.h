#ifndef GLIA_APP_PLAN_CMD_H
#define GLIA_APP_PLAN_CMD_H

#include "command.h"
#include <string>
#include <vector>

namespace glia::app {

class PlanCommand : public Command {
public:
    std::string name() const override;
    std::string description() const override;
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

} // namespace glia::app

#endif
