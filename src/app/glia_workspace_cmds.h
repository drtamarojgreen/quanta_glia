#ifndef GLIA_APP_GLIA_WORKSPACE_CMDS_H
#define GLIA_APP_GLIA_WORKSPACE_CMDS_H
#include "command.h"
#include "tui/tui_panels.h"
namespace glia::app {
class WorkspaceStatusCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
    // What execute prints, for the dashboard.
    panels::Workspace inspect() const;
};
class WorkspaceSyncCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};
class WorkspaceMeshCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};
}
#endif
