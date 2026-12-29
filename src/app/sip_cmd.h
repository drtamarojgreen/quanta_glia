#ifndef GLIA_APP_SIP_CMD_H
#define GLIA_APP_SIP_CMD_H

#include "command.h"

namespace glia::app {

// sorrel sip: one small increment at a time, with its time in the checkins and checkouts.
class SipCommand : public Command {
public:
    static const char* const kName;
    std::string name() const override;
    std::string description() const override;
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};

}

#endif
