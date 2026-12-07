#include "capabilities.h"
#include "../util/translator.h"
#include <algorithm>
#include <iomanip>
#include <iostream>
namespace glia::app {
glia::core::CommandResult CapabilitiesCommand::execute(const std::vector<std::string>& args) {
    if (!m_registry) return {glia::core::ExitCode::InternalFailure, "No command registry available"};
    auto names = m_registry->listCommands();
    std::sort(names.begin(), names.end());
    for (const auto& name : names) {
        std::cout << std::left << std::setw(20) << name << m_registry->getCommand(name)->description() << "\n";
    }
    return {glia::core::ExitCode::Success, std::to_string(names.size()) + " capabilities available"};
}
}
