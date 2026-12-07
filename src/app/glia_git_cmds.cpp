#include "glia_git_cmds.h"
#include "../cli/cli.h"
#include "../util/shell_utils.h"
#include <iostream>
#include <sstream>
#include <vector>

using glia::util::exec;
using glia::util::shellQuote;

namespace glia::app {

namespace {
int run(const std::string& cmd) {
    return std::system(cmd.c_str());
}

std::vector<std::string> splitNul(const std::string& text) {
    std::vector<std::string> parts;
    size_t start = 0, end;
    while ((end = text.find('\0', start)) != std::string::npos) {
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

// -z gives each name exactly as it is on disk: without it git quotes unusual names.
std::vector<std::string> modifiedFiles() {
    return splitNul(exec("git diff --name-only -z").output);
}

std::vector<std::string> changedAndUntrackedFiles() {
    std::vector<std::string> files;
    auto entries = splitNul(exec("git status --porcelain -z").output);
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].length() < 4) continue;
        files.push_back(entries[i].substr(3));
        // A rename or copy is followed by an extra entry holding the old name.
        if (entries[i][0] == 'R' || entries[i][0] == 'C') ++i;
    }
    return files;
}

void stageFile(const std::string& file) {
    run("git add -- " + shellQuote(file));
}

int commitWithMessage(const std::string& message) {
    return run("git commit -m " + shellQuote(message));
}
}

glia::core::CommandResult CheckoutLatestCommand::execute(const std::vector<std::string>& args) {
    if (run("git fetch --all") != 0) return {glia::core::ExitCode::InternalFailure, ""};
    std::string branches = exec("git branch -a --sort=-committerdate --format='%(refname:short)'").output;
    std::stringstream ss(branches);
    std::string latest;
    if (std::getline(ss, latest)) {
        if (latest.find("origin/") == 0) latest = latest.substr(7);
        if (run("git checkout " + shellQuote(latest)) == 0) return {glia::core::ExitCode::Success, ""};
    }
    return {glia::core::ExitCode::InternalFailure, ""};
}

glia::core::CommandResult CommitChangesCommand::execute(const std::vector<std::string>& args) {
    for (const auto& file : modifiedFiles()) {
        if (glia::cli::Prompter::confirm(file)) stageFile(file);
    }
    std::string msg = args.size() > 1 ? args[1] : "";
    if (!msg.empty() && commitWithMessage(msg) == 0) return {glia::core::ExitCode::Success, ""};
    return {glia::core::ExitCode::Success, ""};
}

glia::core::CommandResult UpdateRepoCommand::execute(const std::vector<std::string>& args) {
    if (run("git fetch") == 0 && run("git pull --rebase") == 0 && run("git push") == 0)
        return {glia::core::ExitCode::Success, ""};
    return {glia::core::ExitCode::InternalFailure, ""};
}

glia::core::CommandResult QuickCommitCommand::execute(const std::vector<std::string>& args) {
    run("git add .");
    std::string msg = args.size() > 1 ? args[1] : "";
    if (msg.empty() && m_meta.params.count("default_message")) msg = m_meta.params.at("default_message");
    if (msg.empty()) msg = glia::cli::Prompter::ask("Msg");
    if (commitWithMessage(msg) == 0) return {glia::core::ExitCode::Success, ""};
    return {glia::core::ExitCode::InternalFailure, ""};
}

glia::core::CommandResult GliaAddCommand::execute(const std::vector<std::string>& args) {
    for (const auto& file : modifiedFiles()) {
        if (glia::cli::Prompter::confirm("Stage " + file + "?")) stageFile(file);
    }
    return {glia::core::ExitCode::Success, "Modified files added"};
}

glia::core::CommandResult GliaAddAllCommand::execute(const std::vector<std::string>& args) {
    for (const auto& file : changedAndUntrackedFiles()) {
        if (glia::cli::Prompter::confirm("Stage " + file + "?")) stageFile(file);
    }
    return {glia::core::ExitCode::Success, "Modified and untracked files added"};
}

}
