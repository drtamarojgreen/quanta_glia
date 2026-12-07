#ifndef GLIA_APP_GLIA_WASTE_CMDS_H
#define GLIA_APP_GLIA_WASTE_CMDS_H

#include "command.h"

namespace glia::app {

class WasteScanCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

class VerifyStructureCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

class AuditRepetitionCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

class AuditCommitsCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

}

#endif
