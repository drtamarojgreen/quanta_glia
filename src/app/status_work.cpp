// The Sips and VisionLint pages of the dashboard, and the Workspace's Update Local button.
#include "status_cmd.h"
#include "glia_update_cmd.h"
#include "../core/state.h"
#include "../util/fs_utils.h"
#include "../util/i18n.h"
#include "../util/string_utils.h"
#include <algorithm>
#include <iostream>
#include <system_error>

namespace glia::app {

namespace update = glia::util::update;
using glia::util::printable;
using glia::util::startsWith;
using glia::util::trim;
using glia::util::i18n::mark;
using glia::util::i18n::tr;
using glia::util::i18n::trText;

namespace {
const std::string kNav = "nav:";
constexpr size_t kMostListed = 500;

// A number from 1, as an index from 0, or -1.
int indexAfter(const std::string& text, const std::string& prefix) {
    const std::string digits = text.substr(prefix.size());
    if (digits.empty() || digits.size() > 7 || digits.find_first_not_of("0123456789") != std::string::npos) return -1;
    const int index = std::stoi(digits) - 1;
    return index;
}

std::string wrapLines(const std::string& text, int width) {
    std::string wrapped;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        for (const auto& row : wrapWords(trText(printable(text.substr(start, end - start))), width)) {
            wrapped += (wrapped.empty() ? "" : "\n") + row;
        }
        start = end + 1;
    }
    return wrapped;
}

// What the update would do, for the dialog that asks.
std::string previewText(const update::Plan& plan, int width) {
    const auto row = [&](const std::string& text) {
        const std::string fitted = fitText(printable(text), width) + "\n";
        return fitted;
    };
    const auto wrapped = [&](const std::string& text) {
        std::string rows;
        for (const auto& line : wrapWords(text, width)) rows += line + "\n";
        return rows;
    };
    std::string text = tr("From") + "\n";
    text += "  " + fitStart(printable(plan.source.string()), width - 2) + "\n";
    text += row(plan.upstream.empty() ? tr("Into, on {0}", {plan.branch})
                                      : tr("Into, on {0}, which follows {1}", {plan.branch, plan.upstream}));
    text += "  " + fitStart(printable(plan.local.string()), width - 2) + "\n";
    if (plan.behind > 0) {
        text += "\n" + wrapped(tr("{0} is ahead by {1} as of the last fetch. Pull first, or the push will be refused.",
                                  {printable(plan.upstream), std::to_string(plan.behind)}));
    }
    if (!plan.changes.empty()) {
        text += "\n" + wrapped(tr("Added: {0}, replaced: {1}, removed: {2}",
                                  {std::to_string(plan.count(update::Action::Add)), std::to_string(plan.count(update::Action::Replace)),
                                   std::to_string(plan.count(update::Action::Remove))}));
        for (size_t i = 0; i < std::min(plan.changes.size(), kMostListed); ++i) {
            const auto& change = plan.changes[i];
            text += row(std::string("  ") + update::letter(change.action) + " " + change.path + "  " + tr(update::describe(change.action)));
        }
        if (plan.changes.size() > kMostListed) text += row("  " + tr("and {0} more", {std::to_string(plan.changes.size() - kMostListed)}));
    }
    const auto listLeft = [&](const std::string& title, const std::vector<update::Left>& list, const std::string& sign) {
        if (list.empty()) return;
        text += "\n" + row(title);
        for (size_t i = 0; i < std::min(list.size(), kMostListed); ++i) {
            // The reason is on a row of its own, as it is what to act on.
            text += row("  " + sign + " " + list[i].path);
            text += row("      " + tr(update::describe(list[i].reason)));
        }
        if (list.size() > kMostListed) text += row("  " + tr("and {0} more", {std::to_string(list.size() - kMostListed)}));
    };
    listLeft(tr("Left as they are: {0}", {std::to_string(plan.skipped.size())}), plan.skipped, "!");
    listLeft(tr("Left out: {0}", {std::to_string(plan.excluded.size())}), plan.excluded, "-");
    if (!plan.ignoredInSource.empty()) {
        text += "\n" + row(tr("Ignored in the source, not copied: {0}", {std::to_string(plan.ignoredInSource.size())}));
        for (size_t i = 0; i < std::min(plan.ignoredInSource.size(), kMostListed); ++i) text += row("  - " + plan.ignoredInSource[i]);
    }
    return text;
}
}

// ----------------------------------------------------------------- the Sips ---

std::string StatusCommand::runSipsPanel(double health, long long latency_ms) {
    if (!m_sips) {
        std::error_code error;
        m_sips = std::make_unique<SipsViewer>(std::filesystem::current_path(error));
    }
    SipsViewer& sips = *m_sips;
    sips.load();

    const auto buildFrame = [&] {
        Frame f;
        if (m_screen->interactive) {
            f = terminalFrame(TuiView::Sips, TuiMode::Normal, health);
            const Style style = m_screen->style();
            f.panel = m_screen->arrange(true, [&](const PanelSpace& space) {
                Panel panel = sips.panel(space, style);
                return panel;
            });
        } else {
            f = makeFrame(TuiView::Sips, TuiMode::Normal, health, latency_ms, [&] { sips.render(std::cout); });
        }
        const std::string message = m_notifications->history().empty() ? "" : m_notifications->history().back().message;
        f.summary = statusLine(m_screen->style(), tr("SIPS"), tr("{0} completed", {std::to_string(sips.count())}), message,
                               m_screen->interactive, m_screen->terminalColumns());
        f.status = "\n" + f.summary + "\n";
        f.help = tr("The completed sips, as sorrel lists them. Select one for its details, r reloads, f picks a file, q returns.");
        return f;
    };
    const auto idle = [&] {
        const bool late = notifyOverdue();
        return late;
    };
    const auto showDetails = [&] {
        if (m_screen->interactive && sips.count() > 0) {
            m_screen->choose(tr("Sip {0}", {std::to_string(sips.selected() + 1)}), sips.details(m_screen->popupColumns()),
                             {{"n", tr("Close"), tr("Go back."), true}});
        }
    };
    const auto reload = [&] {
        if (sips.load()) m_notifications->add("Completed sips: " + std::to_string(sips.count()), "INFO");
        else m_notifications->add(sips.problem(), "WARNING");
    };

    std::string leaveFor;
    std::string next;
    while (true) {
        auto raw = m_screen->hold();
        const std::string key = next.empty() ? m_screen->ask(buildFrame(), "Sips", buildFrame, idle, 500) : next;
        next.clear();
        {
            std::string input = key;
            if (std::cin && menuAction(input, "Sips", "$")) continue;
            if (input != key) {
                next = input;
                continue;
            }
        }
        if (!std::cin || key == "q" || key == "Q") break;
        if (key == kNav + "T") {
            nextTheme();
            continue;
        }
        if (key == kNav + "I") {
            raw.reset();
            chooseLanguage(buildFrame);
            continue;
        }
        if (key == kNav + "Q" && !confirmQuit()) continue;
        if (startsWith(key, kNav) && key != kNav + "$") {
            m_quitting = key == kNav + "Q";
            leaveFor = key;
            break;
        }
        if (key == kNav + "$" || key == "r" || key == "R") {
            reload();
        } else if (key == "f" || key == "F") {
            const auto typed = m_screen->askField("Sorrel checkouts file",
                                                  "A sorrel_checkouts.md, or a directory that has one. Blank is this repository's.",
                                                  next, false, true);
            if (!typed) continue;
            sips.choose(*typed);
            reload();
        } else if (startsWith(key, "file:")) {
            sips.choose(key.substr(5));
            reload();
        } else if (key == "j" || key == "J") {
            sips.selectNext(1);
        } else if (key == "k" || key == "K") {
            sips.selectNext(-1);
        } else if (key == "v" || key == "V") {
            showDetails();
        } else if (startsWith(key, sipsview::kSip)) {
            const int index = indexAfter(key, sipsview::kSip);
            const bool again = index == sips.selected();
            if (!sips.select(index)) m_notifications->add("No sip " + printable(key.substr(sipsview::kSip.size())), "WARNING");
            else if (again) showDetails();
        } else if (!key.empty()) {
            m_notifications->add("Unknown Sips command: " + printable(key), "WARNING");
        }
    }
    return leaveFor;
}

// ----------------------------------------------------------- the VisionLint ---

std::string StatusCommand::runVisionLintPanel(double health, long long latency_ms) {
    if (!m_visionLint) {
        std::error_code error;
        m_visionLint = std::make_unique<VisionLintViewer>(std::filesystem::current_path(error));
    }
    VisionLintViewer& lint = *m_visionLint;

    const auto buildFrame = [&] {
        Frame f;
        if (m_screen->interactive) {
            f = terminalFrame(TuiView::VisionLint, TuiMode::Normal, health);
            const Style style = m_screen->style();
            f.panel = m_screen->arrange(true, [&](const PanelSpace& space) {
                Panel panel = lint.panel(space, style);
                return panel;
            });
        } else {
            f = makeFrame(TuiView::VisionLint, TuiMode::Normal, health, latency_ms, [&] { lint.render(std::cout); });
        }
        const std::string facts = lint.linted() ? tr("Errors: {0}, warnings: {1}", {std::to_string(lint.countOf("errors")),
                                                                                    std::to_string(lint.countOf("warnings"))})
                                                : tr("Not linted");
        const std::string message = m_notifications->history().empty() ? "" : m_notifications->history().back().message;
        f.summary = statusLine(m_screen->style(), tr("VISIONLINT"), facts, message, m_screen->interactive, m_screen->terminalColumns());
        f.status = "\n" + f.summary + "\n";
        f.help = tr("l picks a log and lints it. Select a finding to see all of it. d picks the source, x tries fixes, q returns.");
        return f;
    };
    const auto idle = [&] {
        const bool late = notifyOverdue();
        return late;
    };
    const auto runLint = [&] {
        if (lint.lint()) {
            m_notifications->add("VisionLint finished. Errors: " + std::to_string(lint.countOf("errors")) + ", warnings: " +
                                     std::to_string(lint.countOf("warnings")),
                                 lint.countOf("errors") > 0 ? "WARNING" : "SUCCESS");
        } else {
            m_notifications->add(lint.problem(), "WARNING");
        }
    };

    std::string leaveFor;
    std::string next;
    while (true) {
        auto raw = m_screen->hold();
        const std::string key = next.empty() ? m_screen->ask(buildFrame(), "VisionLint", buildFrame, idle, 500) : next;
        next.clear();
        {
            std::string input = key;
            if (std::cin && menuAction(input, "VisionLint", "@")) continue;
            if (input != key) {
                next = input;
                continue;
            }
        }
        if (!std::cin || key == "q" || key == "Q") break;
        if (key == kNav + "T") {
            nextTheme();
            continue;
        }
        if (key == kNav + "I") {
            raw.reset();
            chooseLanguage(buildFrame);
            continue;
        }
        if (key == kNav + "Q" && !confirmQuit()) continue;
        if (startsWith(key, kNav) && key != kNav + "@") {
            m_quitting = key == kNav + "Q";
            leaveFor = key;
            break;
        }
        if (key == kNav + "@") continue;
        if (key == "l" || key == "L") {
            const auto typed = m_screen->askField("VisionLint log file",
                                                  "A build or test log for visionlint to lint. Blank keeps the one it has.", next, false, true);
            if (!typed) continue;
            if (!trim(*typed).empty()) lint.setLog(*typed);
            runLint();
        } else if (startsWith(key, "log:")) {
            lint.setLog(key.substr(4));
            runLint();
        } else if (key == "r" || key == "R") {
            runLint();
        } else if (key == "d" || key == "D") {
            const auto typed = m_screen->askField("VisionLint source directory",
                                                  "The project that the log is of. Blank is the directory glia started in.", next, false, true);
            if (typed) lint.setSource(*typed);
        } else if (startsWith(key, "src:")) {
            lint.setSource(key.substr(4));
        } else if (key == "x" || key == "X") {
            if (!lint.linted() || lint.findingCount() == 0) {
                m_notifications->add("Lint a log that has findings first", "INFO");
                continue;
            }
            const std::string question = "Try fixes for findings: " + std::to_string(lint.findingCount()) +
                                         "? Each one copies the source directory and runs make in the copy, which runs the project's own code.\n" +
                                         printable(lint.source());
            const bool agreed = m_screen->interactive
                ? m_screen->choose(tr("Try Fixes"), wrapLines(question, m_screen->popupColumns()),
                                   {{"n", tr("Cancel"), tr("Go back. Nothing is run."), false},
                                    {"y", tr("Try Fixes"), tr("Run make in a copy for each alternative."), true}}) == "y"
                : m_screen->confirm(question);
            if (!agreed) continue;
            raw.reset();  // so that Ctrl-C can stop what make runs
            if (m_screen->interactive) {
                Frame running = buildFrame();
                running.help = tr("visionlint is trying the alternatives. This can take a while.");
                m_screen->show(running);
            }
            if (lint.tryFixes()) m_notifications->add("VisionLint tried the alternatives", "SUCCESS");
            else m_notifications->add(lint.problem(), "ERROR");
        } else if (startsWith(key, visionview::kFinding)) {
            const int index = indexAfter(key, visionview::kFinding);
            if (index < 0 || index >= lint.findingCount()) {
                m_notifications->add("No finding " + printable(key.substr(visionview::kFinding.size())), "WARNING");
            } else if (m_screen->interactive) {
                m_screen->choose(tr("Finding {0}", {std::to_string(index + 1)}), lint.details(index, m_screen->popupColumns()),
                                 {{"n", tr("Close"), tr("Go back."), true}});
            }
        } else if (!key.empty()) {
            m_notifications->add("Unknown VisionLint command: " + printable(key), "WARNING");
        }
    }
    return leaveFor;
}

// --------------------------------------------------------------- Update Local ---

bool StatusCommand::updateLocal(const std::function<Frame()>& page, std::string& next) {
    using glia::core::State;
    auto* command = m_registry ? dynamic_cast<UpdateLocalCommand*>(m_registry->getCommand(UpdateLocalCommand::kName)) : nullptr;
    if (!command) {
        m_notifications->add("The update-local command isn't installed. Build or reinstall glia to update its rules", "WARNING");
        return false;
    }
    const bool terminal = m_screen->interactive;
    const auto raw = m_screen->hold();
    const auto say = [&](const std::string& text) {
        if (terminal) {
            m_screen->choose(tr("Update Local"), wrapLines(text, m_screen->popupColumns()), {{"n", tr("Close"), tr("Go back."), true}});
        } else {
            std::cout << text << "\n";
        }
    };
    const auto working = [&](const std::string& text) {
        if (!terminal) return;
        Frame busy = page();
        busy.help = text;
        m_screen->show(busy);
    };
    const auto cancelled = [&] {
        m_notifications->add("Update Local cancelled", "INFO");
        return false;
    };

    if (terminal) m_screen->show(page());
    const std::string lastSource = State::get("tui_update_source", "");
    const std::string sourceHelp = lastSource.empty() ? tr("The directory to take changes from. It needn't be a repository.")
                                                      : tr("The directory to take changes from. It needn't be a repository. Blank is {0}.", {printable(lastSource)});
    const auto typedSource = m_screen->askField("Update Local: source directory", sourceHelp, next, false, true);
    if (!typedSource) return cancelled();
    const std::string source = trim(*typedSource).empty() ? lastSource : trim(*typedSource);
    if (source.empty()) return cancelled();

    std::error_code error;
    const std::string lastLocal = State::get("tui_update_local", std::filesystem::current_path(error).string());
    const auto typedLocal = m_screen->askField("Update Local: local directory",
                                               tr("The repository to update. Blank is {0}.", {printable(lastLocal)}), next, false, true);
    if (!typedLocal) return cancelled();
    const std::string local = trim(*typedLocal).empty() ? lastLocal : trim(*typedLocal);
    if (local.empty() || !std::cin) return cancelled();

    working(tr("Comparing the two directories..."));
    const update::Plan plan = command->preview(source, local);
    if (!plan.problem.empty()) {
        m_notifications->add("Update Local couldn't start", "ERROR");
        say(plan.problem);
        return false;
    }
    // In full, so that they mean the same wherever glia starts next.
    State::set("tui_update_source", plan.source.string());
    State::set("tui_update_local", plan.local.string());

    if (plan.changes.empty()) {
        m_notifications->add(plan.skipped.empty() ? "Update Local: nothing to update" : "Update Local: everything that changed was left as it is",
                             plan.skipped.empty() ? "INFO" : "WARNING");
        if (terminal) {
            const int width = m_screen->popupColumns();
            m_screen->choose(tr("Update Local"), previewText(plan, width) + "\n" + tr("Nothing to update."),
                             {{"n", tr("Close"), tr("Go back."), true}});
        } else {
            std::cout << previewText(plan, 120) << "Nothing to update.\n";
        }
        return false;
    }

    bool agreed = false;
    if (terminal) {
        const std::string answer = m_screen->choose(tr("Update Local"), previewText(plan, m_screen->popupColumns()),
                                                    {{"n", tr("Cancel"), tr("Go back. Nothing is written."), false},
                                                     {"y", tr("Update"), tr("Write these changes. Committing is asked next."), true}});
        agreed = answer == "y";
    } else {
        std::cout << previewText(plan, 120);
        agreed = m_screen->confirm("Write these changes?");
    }
    if (!agreed) return cancelled();
    if (plan.removesMost()) {
        const std::vector<std::string> numbers = {std::to_string(plan.count(update::Action::Remove)), std::to_string(plan.tracked)};
        const std::string question = "This removes " + numbers[0] + " of the " + numbers[1] + " tracked files. Is the source directory right?";
        bool sure = false;
        if (terminal) {
            const std::string answer = m_screen->choose(
                tr("Many Removals"), wrapLines(question, m_screen->popupColumns()),
                {{"n", tr("Cancel"), tr("Go back. Nothing is written."), false},
                 {"y", tr("Remove Them"), tr("Remove these files from the local repository."), true}});
            sure = answer == "y";
        } else {
            sure = m_screen->confirm(question);
        }
        if (!sure) return cancelled();
    }

    working(tr("Updating..."));
    const std::string failure = command->apply(plan);
    if (!failure.empty()) {
        m_notifications->add("Update Local didn't finish", "ERROR");
        say(failure);
        return false;
    }

    const std::string files = std::to_string(plan.changes.size());
    std::string message = update::suggestedMessage(plan);
    bool commit = false;
    if (terminal) {
        while (std::cin) {
            std::string body = tr("Updated files: {0}", {files}) + "\n" + tr("Commit them locally on {0}?", {printable(plan.branch)}) + "\n";
            for (const auto& row : wrapWords(printable(message), m_screen->popupColumns() - 2)) body += "\n  " + row;
            const std::string answer = m_screen->choose(tr("Commit Locally"), body,
                                                        {{"n", tr("Not Now"), tr("Leave the changes uncommitted."), false},
                                                         {"m", tr("Message"), tr("Change the commit message."), false},
                                                         {"y", tr("Commit"), tr("Commit the updated files. Nothing is pushed."), true}});
            if (answer != "m") {
                commit = answer == "y";
                break;
            }
            const auto typed = m_screen->askField("Commit message", "Blank keeps the message as it is.", next);
            if (!next.empty()) break;
            if (typed && !trim(*typed).empty()) message = trim(*typed);
        }
    } else {
        commit = m_screen->confirm("Updated files: " + files + ". Commit them locally on " + printable(plan.branch) + "?");
        if (commit) {
            const auto typed = m_screen->askField("Commit message", "Blank keeps: " + printable(message), next);
            if (typed && !trim(*typed).empty()) message = trim(*typed);
            commit = static_cast<bool>(std::cin);
        }
    }
    if (!commit) {
        const std::string done = "Updated, not committed. Files: " + files;
        m_notifications->add(done, "WARNING");
        // The status bar hasn't always room for it.
        if (terminal) say(done);
        return true;
    }

    working(tr("Committing..."));
    const std::string problem = command->commit(plan, message);
    if (!problem.empty()) {
        m_notifications->add("Updated, but the commit failed", "ERROR");
        say(problem);
        return true;
    }
    const std::string done = "Updated and committed locally. Files: " + files;
    m_notifications->add(done, "SUCCESS");
    if (terminal) say(done);
    if (!plan.skipped.empty()) m_notifications->add("Update Local left files as they are: " + std::to_string(plan.skipped.size()), "WARNING");
    return true;
}

}  // namespace glia::app
