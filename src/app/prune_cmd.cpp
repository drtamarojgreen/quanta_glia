#include "prune_cmd.h"
#include "../prune/pruner.h"
#include "../config/config.h"
#include "../audit/audit.h"
#include "../safety/safety.h"
#include "../util/string_utils.h"
#include "../util/translator.h"
#include <algorithm>
#include <iostream>
#include <filesystem>
#include <vector>

namespace glia::app {
glia::core::CommandResult PruneCommand::execute(const std::vector<std::string>& args) {
    using glia::util::Translator;
    // Anything else is a dry run that was mistyped as often as not, and mustn't prune.
    std::string stray;
    for (const auto& [option, value] : m_options) {
        if (option != "--dry-run") stray = option;
        else if (!value.empty()) stray = option + " " + value;
    }
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] != "--dry-run") stray = "\"" + args[i] + "\"";
    }
    if (!stray.empty()) {
        const std::string why = "Nothing was pruned: prune doesn't take " + glia::util::printable(stray) + ". Its only option is --dry-run";
        glia::core::CommandResult refused{glia::core::ExitCode::UsageError, why, "", {}};
        return refused;
    }

    glia::config::Config config;
    config.load("config.yaml");
    if (!config.ageThresholdValid) {
        const std::string why = "Nothing was pruned: age_threshold_days in config.yaml can't be read, and has to be a whole number of days, 1 or more";
        glia::core::CommandResult refused{glia::core::ExitCode::UsageError, why, "", {}};
        return refused;
    }

    bool dryRun = m_options.count("--dry-run") > 0;
    for (const auto& arg : args) if (arg == "--dry-run") dryRun = true;

    std::string archiveDir = m_meta.params.count("archive_dir") ? m_meta.params.at("archive_dir") : "repo_archive";

    auto deps = glia::prune::Pruner::buildDependencyMap(config.knowledgeBase);
    std::vector<std::string> failures;
    if (std::filesystem::exists(config.knowledgeBase)) {
        // Listed first, as pruning changes the directory, and sorted, so that each run goes the same way.
        std::vector<std::filesystem::directory_entry> entries;
        for (auto const& listed : std::filesystem::directory_iterator(config.knowledgeBase)) entries.push_back(listed);
        std::sort(entries.begin(), entries.end());
        for (auto const& dir_entry : entries) {
            if (!dir_entry.is_directory()) continue;
            std::string name = dir_entry.path().filename().string();
            if (deps.count(name)) continue;

            glia::prune::RepoPruneRecord rec;
            rec.name = name;
            rec.path = dir_entry.path().string();
            try {
                rec.lastActivity = glia::prune::Pruner::lastChange(rec.path);
            } catch (const std::exception& error) {
                failures.push_back(glia::util::printable(name + " was left, as its file dates can't be read: " + error.what()));
                continue;
            }
            rec.usageScore = 0.0f; rec.redundancyScore = 0.0f; rec.ethicsRiskScore = 0.0f;

            float score = glia::prune::Pruner::calculateScore(rec, {{"usage", 0.5f}, {"age", 0.2f}}, config.ageThresholdDays);
            std::string decision = glia::prune::Pruner::makeDecision(score, {{"delete", 0.9f}, {"archive", 0.7f}});

            // Whatever it scores, nothing younger than the limit goes.
            const bool tooYoung = config.ageThresholdSet && glia::prune::Pruner::ageInDays(rec) < config.ageThresholdDays;
            if (tooYoung && (decision == "ARCHIVE" || decision == "DELETE")) decision = "REVIEW";
            if (!glia::safety::PolicyGate::allowAction(decision, name)) {
                std::cout << "BLOCKED " << decision << " on " << glia::util::printable(name) << ": it is critical or protected.\n";
                if (!dryRun) glia::audit::Audit::log("PRUNE", name, "BLOCKED " + decision);
                continue;
            }
            std::string problem;
            try {
                glia::prune::Pruner::execute(rec.path, decision, archiveDir, dryRun);
            } catch (const std::exception& error) {
                problem = error.what();
            }
            if (!problem.empty()) {
                const std::string done = decision == "ARCHIVE" ? "archived" : "removed";
                failures.push_back(glia::util::printable(name + " wasn't " + done + ": " + problem));
            }
            if (!dryRun) glia::audit::Audit::log("PRUNE", name, problem.empty() ? decision : "FAILED " + decision);
        }
    }
    if (!failures.empty()) {
        const std::string summary = "Left as they are: " + std::to_string(failures.size());
        glia::core::CommandResult partial{glia::core::ExitCode::PartialSuccess, summary, "", failures};
        return partial;
    }
    return {glia::core::ExitCode::Success, Translator::t("msg_done")};
}
}
