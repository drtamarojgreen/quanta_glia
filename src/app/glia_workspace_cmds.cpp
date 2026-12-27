#include "glia_workspace_cmds.h"
#include "../cli/cli.h"
#include "../util/translator.h"
#include "../util/shell_utils.h"
#include "../util/string_utils.h"
#include "command_loader.h"
#include <iostream>
#include <filesystem>
#include <vector>
#include <string>
#include <algorithm>
#include <fstream>

namespace fs = std::filesystem;
using glia::util::Translator;
using glia::util::exec;
using glia::util::trim;

namespace glia::app {

panels::Workspace WorkspaceStatusCommand::inspect() const {
    using panels::Upstream;
    const std::string wsName = m_meta.params.count("workspace_dir") ? m_meta.params.at("workspace_dir") : "workspace";
    const fs::path workspacePath = fs::current_path() / wsName;
    panels::Workspace result;
    result.registered = true;
    result.path = workspacePath.string();
    result.found = fs::exists(workspacePath) && fs::is_directory(workspacePath);
    if (!result.found) return result;
    for (const auto& entry : fs::directory_iterator(workspacePath)) {
        if (!entry.is_directory() || !fs::exists(entry.path() / ".git")) continue;
        const std::string repoPath = entry.path().string();
        const std::string branch = trim(exec("git rev-parse --abbrev-ref HEAD", repoPath).output);
        const std::string local = trim(exec("git rev-parse @", repoPath).output);
        const auto remoteRes = exec("git rev-parse @{u}", repoPath);
        Upstream upstream = Upstream::None;
        if (remoteRes.exitCode == 0) {
            const std::string remote = trim(remoteRes.output);
            const std::string base = trim(exec("git merge-base @ @{u}", repoPath).output);
            if (local == remote) upstream = Upstream::Current;
            else if (local == base) upstream = Upstream::Behind;
            else if (remote == base) upstream = Upstream::Ahead;
            else upstream = Upstream::Diverged;
        }
        const bool modified = !trim(exec("git status --porcelain", repoPath).output).empty();
        result.repositories.push_back({entry.path().filename().string(), branch, upstream, modified});
    }
    return result;
}

glia::core::CommandResult WorkspaceStatusCommand::execute(const std::vector<std::string>& args) {
    using panels::Upstream;
    const auto workspace = inspect();
    if (!workspace.found) return {glia::core::ExitCode::FilesystemError, Translator::t("msg_error")};
    std::vector<std::string> headers = {Translator::t("col_repo"), Translator::t("col_branch"), Translator::t("col_sync"), Translator::t("col_diff")};
    std::vector<std::vector<std::string>> rows;
    for (const auto& repository : workspace.repositories) {
        std::string status;
        switch (repository.upstream) {
            case Upstream::None: status = Translator::t("msg_none"); break;
            case Upstream::Current: status = Translator::t("msg_ok"); break;
            case Upstream::Ahead: status = Translator::t("msg_ahead"); break;
            case Upstream::Behind: status = Translator::t("msg_behind"); break;
            case Upstream::Diverged: status = Translator::t("msg_div"); break;
        }
        const std::string changes = repository.modified ? Translator::t("msg_yes") : Translator::t("msg_no");
        rows.push_back({repository.name, repository.branch, status, changes});
    }
    if (rows.empty()) return {glia::core::ExitCode::Success, Translator::t("msg_none")};
    glia::cli::Terminal::printTable(headers, rows);
    return {glia::core::ExitCode::Success, Translator::t("msg_done")};
}

glia::core::CommandResult WorkspaceSyncCommand::execute(const std::vector<std::string>& args) {
    std::string wsName = m_meta.params.count("workspace_dir") ? m_meta.params.at("workspace_dir") : "workspace";
    fs::path workspacePath = fs::current_path() / wsName;
    if (!fs::exists(workspacePath) || !fs::is_directory(workspacePath)) return {glia::core::ExitCode::FilesystemError, Translator::t("msg_error")};
    int ok = 0, err = 0;
    std::vector<std::string> failures;
    for (const auto& entry : fs::directory_iterator(workspacePath)) {
        if (entry.is_directory() && fs::exists(entry.path() / ".git")) {
            exec("git fetch --all", entry.path().string());
            if (exec("git pull --rebase", entry.path().string()).exitCode == 0) ok++;
            else { err++; failures.push_back(entry.path().filename().string()); }
        }
    }
    if (err == 0) return {glia::core::ExitCode::Success, Translator::t("msg_synced")};
    auto res = glia::core::CommandResult{glia::core::ExitCode::PartialSuccess, Translator::t("msg_partial"), "", {}};
    for (const auto& f : failures) res.hints.push_back(f);
    return res;
}

glia::core::CommandResult WorkspaceMeshCommand::execute(const std::vector<std::string>& args) {
    std::cout << Translator::t("mesh_start") << "\n";
    std::string filename = m_meta.params.count("graph_file") ? m_meta.params.at("graph_file") : "graph.csv";
    std::string header = m_meta.params.count("graph_header") ? m_meta.params.at("graph_header") : "source,target,weight";
    std::string entry = m_meta.params.count("graph_entry") ? m_meta.params.at("graph_entry") : "multiple_viewer,greenhouse_org,1.0";
    std::ofstream out(filename);
    out << header << "\n" << entry << "\n";
    out.close();
    return {glia::core::ExitCode::Success, Translator::t("msg_done")};
}

}
