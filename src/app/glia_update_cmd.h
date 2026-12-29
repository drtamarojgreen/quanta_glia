#ifndef GLIA_APP_GLIA_UPDATE_CMD_H
#define GLIA_APP_GLIA_UPDATE_CMD_H

#include "command.h"
#include "../util/local_update.h"

namespace glia::app {

// glia update-local SOURCE LOCAL. The Workspace's Update Local button uses the same steps.
class UpdateLocalCommand : public Command {
public:
    static const char* const kName;
    std::string name() const override;
    std::string description() const override;
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;

    glia::util::update::Plan preview(const std::string& source, const std::string& local) const;
    std::string apply(const glia::util::update::Plan& plan) const;
    std::string commit(const glia::util::update::Plan& plan, const std::string& message) const;
};

}

#endif
