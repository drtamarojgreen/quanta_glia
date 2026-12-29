#ifndef GLIA_APP_GLIA_TISSDB_CMD_H
#define GLIA_APP_GLIA_TISSDB_CMD_H

#include "command.h"

namespace glia::app {

// glia tissdb [status|on|off]: the TissDB plugin, as File > Plugins turns it on and off.
class TissdbCommand : public Command {
public:
    static const char* const kName;
    std::string name() const override;
    std::string description() const override;
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

}

#endif
