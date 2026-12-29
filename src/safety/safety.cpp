#include "safety.h"
#include "../util/string_utils.h"
#include <filesystem>

namespace glia::safety {
bool PolicyGate::allowAction(const std::string& action, const std::string& target) {
    if (action != "DELETE" && action != "ARCHIVE") return true;
    // As scripts/pruner.py's ethical governor has it.
    const std::string name = glia::util::toLower(target);
    for (const char* guarded : {"critical", "protected"}) {
        if (name.find(guarded) != std::string::npos) return false;
    }
    return true;
}

bool Sandbox::validatePath(const std::string& path) {
    std::filesystem::path p(path);
    return p.is_relative() || p.string().find("knowledge_base") != std::string::npos;
}
}
