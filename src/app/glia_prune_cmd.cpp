#include "glia_prune_cmd.h"
#include "../cli/cli.h"
#include <iostream>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <array>
#include <sstream>
#include <filesystem>

namespace glia::app {

namespace {
struct ClosePipe {
    void operator()(FILE* pipe) const { pclose(pipe); }
};

std::string exec(const char* cmd) {
    std::array<char, 128> buffer;
    std::string result;
    std::unique_ptr<FILE, ClosePipe> pipe(popen(cmd, "r"));
    if (!pipe) throw std::runtime_error("popen");
    while (fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr) result += buffer.data();
    return result;
}
}

glia::core::CommandResult PruneCurrentCommand::execute(const std::vector<std::string>& args) {
    std::string untracked = exec("git ls-files --others --exclude-standard");
    std::stringstream ss(untracked);
    std::string item;
    int count = 0;
    while (std::getline(ss, item)) {
        if (item.empty()) continue;
        if (glia::cli::Prompter::confirm(item)) {
            if (std::filesystem::is_directory(item)) std::filesystem::remove_all(item);
            else std::filesystem::remove(item);
            count++;
        }
    }
    return {glia::core::ExitCode::Success, std::to_string(count)};
}

}
