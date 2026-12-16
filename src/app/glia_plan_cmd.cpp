#include "glia_plan_cmd.h"
#include "glia_workflow_cmds.h"
#include "tui/tui_planning.h"
#include "../util/string_utils.h"
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace glia::app {

namespace {

bool parseLineNumber(const std::string& raw, int& out) {
    if (raw.empty()) return false;
    bool ok = false;
    try {
        size_t parsed = 0;
        const int num = std::stoi(raw, &parsed);
        if (parsed == raw.size() && num >= 1) {
            out = num;
            ok = true;
        }
    } catch (const std::exception&) {
        ok = false;
    }
    return ok;
}

} // namespace

std::string PlanCommand::name() const {
    const std::string cmdName = "plan";
    return cmdName;
}

std::string PlanCommand::description() const {
    const std::string desc = "Collaborate concurrently with the TUI planning editor";
    return desc;
}

glia::core::CommandResult PlanCommand::execute(const std::vector<std::string>& args) {
    const std::string sub = args.size() > 1 ? glia::util::toLower(args[1]) : "status";
    std::string targetPath;
    if (m_options.count("--file") && !m_options.at("--file").empty()) {
        targetPath = GliaPaths::expandUser(m_options.at("--file"));
    } else if (args.size() > 2) {
        targetPath = GliaPaths::expandUser(args[2]);
    } else {
        targetPath = PlanningEditor::defaultFilePath();
    }

    const std::string actor = (m_options.count("--actor") && !m_options.at("--actor").empty())
                                  ? m_options.at("--actor")
                                  : "agent";
    const std::string note = m_options.count("--note") ? m_options.at("--note") : "";

    PlanningEditor editor;
    if (!editor.open(targetPath, false)) return {glia::core::ExitCode::InternalFailure, editor.statusMessage()};

    if (sub == "status") {
        std::cout << "FILE=" << editor.filePath().string() << "\n";
        std::cout << "REV=" << editor.revision() << "\n";
        std::cout << "LINES=" << editor.lines().size() << "\n";
        std::cout << "CONFLICTS=" << editor.conflicts().size() << "\n";
        for (const auto& p : editor.presences()) {
            std::cout << "PRESENCE " << p.actor << " line=" << p.line << " mode=" << p.mode
                      << " rev=" << p.rev;
            if (!p.note.empty()) std::cout << " note=" << p.note;
            std::cout << "\n";
        }
        return {glia::core::ExitCode::Success, ""};
    }

    if (sub == "read") {
        std::cout << "REV=" << editor.revision() << "\n";
        const auto& lines = editor.lines();
        for (size_t i = 0; i < lines.size(); ++i) {
            std::cout << (i + 1) << ": " << lines[i] << "\n";
        }
        return {glia::core::ExitCode::Success, ""};
    }

    if (sub == "cursor") {
        int lineNum = 1;
        if (m_options.count("--line") && !parseLineNumber(m_options.at("--line"), lineNum))
            return {glia::core::ExitCode::UsageError, "Invalid --line number"};
        ActorPresence presence;
        presence.actor = actor;
        presence.mode = "editing";
        presence.line = lineNum;
        presence.rev = editor.revision();
        presence.note = note;
        presence.updatedEpochMs = PlanningEditor::nowEpochMs();
        PlanningEditor::writePresence(editor.filePath(), presence);
        return {glia::core::ExitCode::Success, "Updated cursor presence for " + actor + " at line " + std::to_string(lineNum)};
    }

    if (sub == "append") {
        if (!m_options.count("--text")) return {glia::core::ExitCode::UsageError, "plan append requires --text=<line>"};
        const std::string text = m_options.at("--text");
        editor.appendLine(text);
        if (!editor.flushToDisk(actor, "append line " + std::to_string(editor.lines().size())))
            return {glia::core::ExitCode::InternalFailure, editor.statusMessage()};
        ActorPresence p{actor, "editing", static_cast<int>(editor.lines().size()), editor.revision(), note, PlanningEditor::nowEpochMs()};
        PlanningEditor::writePresence(editor.filePath(), p);
        std::cout << "REV=" << editor.revision() << "\n";
        return {glia::core::ExitCode::Success, "Appended line " + std::to_string(editor.lines().size())};
    }

    if (sub == "edit" || sub == "set") {
        int lineNum = 0;
        if (!m_options.count("--line") || !parseLineNumber(m_options.at("--line"), lineNum))
            return {glia::core::ExitCode::UsageError, "plan edit requires --line=<N>"};
        if (!m_options.count("--text")) return {glia::core::ExitCode::UsageError, "plan edit requires --text=<line>"};
        if (!editor.setLine(lineNum, m_options.at("--text"))) return {glia::core::ExitCode::UsageError, editor.statusMessage()};
        if (!editor.flushToDisk(actor, "edit line " + std::to_string(lineNum)))
            return {glia::core::ExitCode::InternalFailure, editor.statusMessage()};
        ActorPresence p{actor, "editing", lineNum, editor.revision(), note, PlanningEditor::nowEpochMs()};
        PlanningEditor::writePresence(editor.filePath(), p);
        std::cout << "REV=" << editor.revision() << "\n";
        return {glia::core::ExitCode::Success, "Updated line " + std::to_string(lineNum)};
    }

    if (sub == "insert") {
        int lineNum = 0;
        if (!m_options.count("--line") || !parseLineNumber(m_options.at("--line"), lineNum))
            return {glia::core::ExitCode::UsageError, "plan insert requires --line=<N>"};
        if (!m_options.count("--text")) return {glia::core::ExitCode::UsageError, "plan insert requires --text=<line>"};
        if (!editor.insertLine(lineNum, m_options.at("--text"))) return {glia::core::ExitCode::UsageError, editor.statusMessage()};
        if (!editor.flushToDisk(actor, "insert line " + std::to_string(lineNum)))
            return {glia::core::ExitCode::InternalFailure, editor.statusMessage()};
        ActorPresence p{actor, "editing", lineNum, editor.revision(), note, PlanningEditor::nowEpochMs()};
        PlanningEditor::writePresence(editor.filePath(), p);
        std::cout << "REV=" << editor.revision() << "\n";
        return {glia::core::ExitCode::Success, "Inserted line " + std::to_string(lineNum)};
    }

    if (sub == "remove" || sub == "rm") {
        int lineNum = 0;
        if (!m_options.count("--line") || !parseLineNumber(m_options.at("--line"), lineNum))
            return {glia::core::ExitCode::UsageError, "plan remove requires --line=<N>"};
        if (!editor.removeLine(lineNum)) return {glia::core::ExitCode::UsageError, editor.statusMessage()};
        if (!editor.flushToDisk(actor, "remove line " + std::to_string(lineNum)))
            return {glia::core::ExitCode::InternalFailure, editor.statusMessage()};
        ActorPresence p{actor, "editing", lineNum, editor.revision(), note, PlanningEditor::nowEpochMs()};
        PlanningEditor::writePresence(editor.filePath(), p);
        std::cout << "REV=" << editor.revision() << "\n";
        return {glia::core::ExitCode::Success, "Removed line " + std::to_string(lineNum)};
    }

    if (sub == "patch") {
        if (!m_options.count("--base") || !m_options.count("--to"))
            return {glia::core::ExitCode::UsageError, "plan patch requires --base=<file> and --to=<file>"};
        std::vector<std::string> baseLines;
        std::vector<std::string> revisedLines;
        if (!PlanningEditor::readLinesFromFile(GliaPaths::expandUser(m_options.at("--base")), baseLines))
            return {glia::core::ExitCode::UsageError, "Unable to read --base file"};
        if (!PlanningEditor::readLinesFromFile(GliaPaths::expandUser(m_options.at("--to")), revisedLines))
            return {glia::core::ExitCode::UsageError, "Unable to read --to file"};
        const MergeOutcome merged = threeWayMerge(baseLines, editor.lines(), revisedLines, 0);
        if (!PlanningEditor::atomicWriteFile(editor.filePath(), PlanningEditor::joinLines(merged.lines)))
            return {glia::core::ExitCode::InternalFailure, "Unable to save merged plan"};
        PlanningEditor::writeOrigins(editor.filePath(), merged.origins);
        const int rev = editor.revision() + 1;
        const std::string msg = merged.conflicts.empty()
                                    ? "merged patch (+" + std::to_string(merged.addedLines) + "/-" + std::to_string(merged.removedLines) + ")"
                                    : "merged patch with " + std::to_string(merged.conflicts.size()) + " overlapping edit(s)";
        PlanningEditor::appendOp(editor.filePath(), {rev, actor, PlanningEditor::nowEpochMs(), msg});
        ActorPresence p{actor, "editing", 1, rev, note, PlanningEditor::nowEpochMs()};
        PlanningEditor::writePresence(editor.filePath(), p);
        std::cout << "REV=" << rev << "\nCONFLICTS=" << merged.conflicts.size() << "\n";
        const auto exitCode = merged.conflicts.empty() ? glia::core::ExitCode::Success
                                                       : glia::core::ExitCode::PartialSuccess;
        return {exitCode, msg};
    }

    return {
        glia::core::ExitCode::UsageError,
        "Unknown plan action '" + sub + "'. Use: status, read, edit, insert, append, remove, patch, cursor"
    };
}

} // namespace glia::app
