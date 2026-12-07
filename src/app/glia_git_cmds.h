#ifndef GLIA_APP_GLIA_GIT_CMDS_H
#define GLIA_APP_GLIA_GIT_CMDS_H

#include "command.h"

namespace glia::app {

class CheckoutLatestCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

class CommitChangesCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

class UpdateRepoCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

class QuickCommitCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

class GliaAddCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

class GliaAddAllCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

}

#endif
