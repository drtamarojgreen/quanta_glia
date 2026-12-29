#include "glia_update_cmd.h"
#include "glia_remove_binaries_cmd.h"
#include "../cli/cli.h"
#include "../util/string_utils.h"
#include <iostream>

namespace glia::app {

namespace update = glia::util::update;
using glia::core::ExitCode;
using glia::util::printable;
using glia::util::trim;

namespace {
constexpr size_t kMostIgnoredListed = 10;

// What remove-binaries would remove.
bool isArtifact(const std::filesystem::path& file) {
    const bool artifact = !BinaryDetector::classifyFile(file, BinaryDetector::standardExtensions()).empty();
    return artifact;
}

void printPlan(const update::Plan& plan) {
    std::cout << "Source: " << printable(plan.source.string()) << "\n";
    std::cout << "Local:  " << printable(plan.local.string()) << " (" << printable(plan.branch);
    if (!plan.upstream.empty()) std::cout << " -> " << printable(plan.upstream);
    std::cout << ")\n";
    if (plan.behind > 0) {
        std::cout << "Warning: the local branch is " << plan.behind << " behind " << printable(plan.upstream)
                  << " as of the last fetch. Pull first, or the push will be refused.\n";
    }
    for (const auto& change : plan.changes) {
        std::cout << "  " << update::letter(change.action) << " " << printable(change.path) << "  (" << update::describe(change.action) << ")\n";
    }
    for (const auto& left : plan.skipped) {
        std::cout << "  ! " << printable(left.path) << "  (left as it is: " << update::describe(left.reason) << ")\n";
    }
    for (const auto& left : plan.excluded) {
        std::cout << "  - " << printable(left.path) << "  (left out: " << update::describe(left.reason) << ")\n";
    }
    if (!plan.ignoredInSource.empty()) {
        std::cout << "Ignored in the source, not copied:";
        for (size_t i = 0; i < plan.ignoredInSource.size() && i < kMostIgnoredListed; ++i) {
            std::cout << " " << printable(plan.ignoredInSource[i]);
        }
        if (plan.ignoredInSource.size() > kMostIgnoredListed) {
            std::cout << " and " << plan.ignoredInSource.size() - kMostIgnoredListed << " more";
        }
        std::cout << "\n";
    }
    std::cout << "update_changes_count = " << plan.changes.size() << "\n";
    std::cout << "update_added_count = " << plan.count(update::Action::Add) << "\n";
    std::cout << "update_replaced_count = " << plan.count(update::Action::Replace) << "\n";
    std::cout << "update_removed_count = " << plan.count(update::Action::Remove) << "\n";
    std::cout << "update_skipped_count = " << plan.skipped.size() << "\n";
}
}

const char* const UpdateLocalCommand::kName = "update-local";

std::string UpdateLocalCommand::name() const {
    const std::string name = kName;
    return name;
}

std::string UpdateLocalCommand::description() const {
    const std::string text = "Mirror a source directory into a local repository and commit it locally";
    return text;
}

update::Plan UpdateLocalCommand::preview(const std::string& source, const std::string& local) const {
    const update::Plan plan = update::prepare(source, local, isArtifact);
    return plan;
}

std::string UpdateLocalCommand::apply(const update::Plan& plan) const {
    const std::string problem = update::apply(plan, isArtifact);
    return problem;
}

std::string UpdateLocalCommand::commit(const update::Plan& plan, const std::string& message) const {
    const std::string problem = update::commit(plan, message, isArtifact);
    return problem;
}

glia::core::CommandResult UpdateLocalCommand::execute(const std::vector<std::string>& args) {
    const std::string usage = "Usage: update-local [SOURCE LOCAL] [--dry-run] [--yes|-y] [--remove-many] [--message TEXT]. Options go after the directories";
    bool dryRun = false;
    bool yes = false;
    bool removeMany = false;
    std::string message;
    for (const auto& [option, value] : m_options) {
        if ((option == "--message" || option == "-m") && !trim(value).empty()) {
            message = value;
            continue;
        }
        // A value after a switch would be one of the directories, with no telling which.
        if (!value.empty()) return {ExitCode::UsageError, usage};
        if (option == "--dry-run") dryRun = true;
        else if (option == "--yes" || option == "-y") yes = true;
        else if (option == "--remove-many") removeMany = true;
        else return {ExitCode::UsageError, usage};
    }
    std::string source, local;
    if (args.size() == 3) {
        source = args[1];
        local = args[2];
    } else if (args.size() <= 1 && !yes) {
        source = glia::cli::Prompter::ask("Source directory");
        if (trim(source).empty()) return {ExitCode::UsageError, usage};
        local = glia::cli::Prompter::ask("Local directory");
    } else {
        const glia::core::CommandResult misused{ExitCode::UsageError, usage, "", {}};
        return misused;
    }

    const auto plan = preview(source, local);
    if (!plan.problem.empty()) return {ExitCode::UsageError, plan.problem};
    printPlan(plan);
    const ExitCode done = plan.skipped.empty() ? ExitCode::Success : ExitCode::PartialSuccess;
    if (plan.changes.empty()) return {done, "Nothing to update"};
    if (dryRun) return {done, "Dry run: nothing was written"};

    if (!yes && !glia::cli::Prompter::confirm("Write these changes to " + printable(plan.local.string()) + "?")) return {ExitCode::Success, "Cancelled: nothing was written"};
    if (plan.removesMost() && !removeMany) {
        const std::string most = std::to_string(plan.count(update::Action::Remove)) + " of the " + std::to_string(plan.tracked) + " tracked files";
        const std::string refused = "Nothing was written: it would remove " + most + ". Check the source, or add --remove-many";
        if (yes) return {ExitCode::UsageError, refused};
        if (!glia::cli::Prompter::confirm("This removes " + most + ". Is the source directory right?")) return {ExitCode::Success, refused};
    }
    const std::string failure = apply(plan);
    if (!failure.empty()) return {ExitCode::InternalFailure, failure};
    std::cout << "Updated. Nothing is committed yet.\n";

    if (!yes && !glia::cli::Prompter::confirm("Commit them locally on " + printable(plan.branch) + "?")) return {done, "Updated, not committed"};
    if (message.empty()) {
        const std::string suggested = update::suggestedMessage(plan);
        if (!yes) message = trim(glia::cli::Prompter::ask("Commit message [" + printable(suggested) + "]"));
        if (message.empty()) message = suggested;
    }
    const std::string problem = commit(plan, message);
    if (!problem.empty()) return {ExitCode::InternalFailure, problem};
    return {done, "Updated and committed locally. Nothing was pushed"};
}

}
