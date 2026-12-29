// The Taskbox and Workflows pages of the dashboard, and what the Plan adds to the Taskbox.
#include "status_cmd.h"
#include "../core/state.h"
#include "../util/i18n.h"
#include "../util/string_utils.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <set>
#include <sstream>

namespace glia::app {

using glia::util::printable;
using glia::util::startsWith;
using glia::util::trim;
using glia::util::i18n::mark;
using glia::util::i18n::tr;
using glia::util::i18n::trCount;
using glia::util::i18n::trText;

namespace {

const std::string kNav = "nav:";

// ID:REST, where ID is a task's number.
bool splitId(const std::string& text, int& id, std::string& rest) {
    const size_t colon = text.find(':');
    const std::string digits = text.substr(0, colon);
    if (digits.empty() || digits.size() > 9 || digits.find_first_not_of("0123456789") != std::string::npos) return false;
    id = std::stoi(digits);
    rest = colon == std::string::npos ? "" : text.substr(colon + 1);
    return true;
}

// +N, -N or N whole units.
bool parseUnits(const std::string& text, long long& units) {
    const std::string value = trim(text);
    const size_t first = !value.empty() && (value[0] == '+' || value[0] == '-') ? 1 : 0;
    if (first == value.size() || value.size() > 10 || value.find_first_not_of("0123456789", first) != std::string::npos) return false;
    units = std::stoll(value.substr(first)) * (value[0] == '-' ? -1 : 1);
    return true;
}

}  // namespace

std::string statusLine(const Style& style, const std::string& mode, const std::string& facts, const std::string& message,
                       bool interactive, int columns) {
    std::string text = style.paint(&Theme::navActive, " " + mode + " ") + "  " + facts;
    if (message.empty()) return text;
    const int room = columns - displayWidth(text) - 5;
    if (!interactive) text += "  |  " + trText(message);
    else if (room >= 12) text += "  |  " + fitText(printable(trText(message)), room);
    return text;
}

// ------------------------------------------------------------ the Taskbox ---

bool StatusCommand::readTaskbox() {
    if (!m_taskbox) m_taskbox = std::make_unique<Taskbox>();
    m_taskbox->setUtc(m_context.useUtc);
    if (!m_taskbox->filePath().empty()) {
        m_taskbox->reloadIfChanged();
        return true;
    }
    if (m_taskbox->load()) return true;
    m_notifications->add(m_taskbox->statusMessage(), "ERROR");
    return false;
}

bool StatusCommand::notifyOverdue() {
    if (!m_taskbox) m_taskbox = std::make_unique<Taskbox>();
    if (m_taskbox->filePath().empty()) {
        if (!m_taskbox->load()) return false;
    } else {
        m_taskbox->reloadIfChanged();
    }
    const long long now = Taskbox::nowMinutes();
    bool added = false;
    for (const auto& task : m_taskbox->tasks()) {
        if (!Taskbox::overdue(task, now)) continue;
        // A task that is given more time, and runs over that too, is notified about again.
        if (!m_overdueNotified.insert(std::to_string(task.id) + "@" + std::to_string(task.end)).second) continue;
        m_notifications->add("Task " + std::to_string(task.id) + " is over its time: \"" + printable(task.text) + "\" was to end at " +
                                 Taskbox::formatTime(task.end, TimeUnit::Minutes, m_context.useUtc) + " (" +
                                 Taskbox::formatDuration(task.end - task.start) + " allotted)",
                             "WARNING");
        added = true;
    }
    return added;
}

int StatusCommand::addToTaskbox(const std::vector<std::string>& texts, const std::string& source) {
    if (texts.empty()) {
        m_notifications->add("Nothing to add to the Taskbox: the text is empty", "WARNING");
        return 0;
    }
    if (!readTaskbox()) return 0;
    int added = 0;
    for (const auto& text : texts) added += m_taskbox->add(text, source) > 0 ? 1 : 0;
    if (!m_taskbox->save()) {
        m_notifications->add(m_taskbox->statusMessage(), "ERROR");
        m_taskbox->load(m_taskbox->filePath().string());  // what is on disk, rather than what wasn't saved
        return 0;
    }
    const std::string what = added == 1 ? "\"" + printable(texts.front()) + "\"" : std::to_string(added) + " tasks";
    m_notifications->add("Added " + what + " to the Taskbox (J opens it)", "SUCCESS");
    return added;
}

void StatusCommand::offerToTaskbox(const std::vector<std::string>& lines, const std::string& source) {
    std::vector<std::string> texts;
    for (const auto& line : lines) {
        const std::string text = Taskbox::taskText(line);
        if (!text.empty()) texts.push_back(text);
    }
    if (texts.empty()) {
        m_notifications->add("Nothing to add to the Taskbox: the selection has no text", "WARNING");
        return;
    }
    std::string joined;
    for (const auto& text : texts) joined += (joined.empty() ? "" : " ") + text;
    const int width = m_screen->popupColumns();
    std::string body = tr("From {0}:", {printable(source)});
    const size_t shown = std::min<size_t>(texts.size(), 5);
    for (size_t i = 0; i < shown; ++i) body += "\n  " + fitText(printable(texts[i]), width - 2);
    if (texts.size() > shown) body += "\n  " + tr("and {0} more", {std::to_string(texts.size() - shown)});
    std::vector<PopupButton> buttons = {{"n", tr("Cancel"), tr("Go back. Nothing is added."), false}};
    if (texts.size() > 1) {
        buttons.push_back({"e", tr("Add Each Line"), trCount("Add {0} task, one for each line.", "Add {0} tasks, one for each line.",
                                                             static_cast<long long>(texts.size())), false});
    }
    buttons.push_back({"t", tr("Add to Taskbox"), tr("Add one task with this text, after the last task."), true});
    const std::string answer = m_screen->choose(tr("Selection"), body, buttons);
    if (answer == "t") addToTaskbox({joined}, source);
    else if (answer == "e") addToTaskbox(texts, source);
}

std::string StatusCommand::runTaskboxPanel(double health, long long latency_ms) {
    readTaskbox();
    Taskbox& box = *m_taskbox;
    int panelText = 0;  // the width of the page, to turn a drag into units of the timeline
    // The status bar has whichever is newer, the Taskbox's status or a notification.
    std::string boxStatus = box.statusMessage();
    auto boxStatusSince = std::chrono::system_clock::now();

    const auto preview = [&]() -> std::optional<BarPreview> {
        const auto& drag = m_screen->dragging();
        BarPreview shown;
        if (!drag || !Taskbox::parseHandle(drag->from, shown.id, shown.handle)) return std::nullopt;
        shown.columns = drag->columns;
        return shown;
    };

    const auto buildFrame = [&] {
        Frame f;
        const long long now = Taskbox::nowMinutes();
        const bool utc = m_context.useUtc;
        if (m_screen->interactive) {
            f = terminalFrame(TuiView::Taskbox, TuiMode::Normal, health);
            const Style style = m_screen->style();
            const auto dragged = preview();
            f.panel = m_screen->arrange(true, [&](const PanelSpace& space) {
                panelText = space.text;
                Panel panel = box.panel(space, style, utc, now, dragged);
                return panel;
            });
        } else {
            f = makeFrame(TuiView::Taskbox, TuiMode::Normal, health, latency_ms, [&] {
                box.render(std::cout, pageWidth(), m_screen->style(), utc, now);
            });
        }
        int done = 0;
        for (const auto& task : box.tasks()) done += task.done ? 1 : 0;
        const std::string facts = tr("{0} of {1} done", {std::to_string(done), std::to_string(box.tasks().size())}) + "  |  " +
                                  tr("Unit: {0}", {tr(Taskbox::unitName(box.unit()))});
        std::string message = box.statusMessage();
        if (message != boxStatus) {
            boxStatus = message;
            boxStatusSince = std::chrono::system_clock::now();
        }
        const auto& toasts = m_notifications->history();
        if (const auto dragged = preview()) {
            if (const TimedTask* task = box.find(dragged->id)) {
                Taskbox moved = box;
                moved.moveHandle(dragged->id, dragged->handle,
                                 box.panelScale(panelText, utc).minutesFor(dragged->columns, Taskbox::stepMinutes(box.unit())));
                message = tr("Let go to set task {0} to {1}", {std::to_string(task->id),
                                                                Taskbox::frameText(*moved.find(task->id), box.unit(), utc)});
            }
        } else if (!toasts.empty() && (message.empty() || toasts.back().created >= boxStatusSince)) {
            message = toasts.back().message;
        }
        f.summary = statusLine(m_screen->style(), tr("TASKBOX"), facts, message, m_screen->interactive, m_screen->terminalColumns());
        f.status = "\n" + f.summary + "\n";
        f.help = tr("Drag the ends of a bar to change a time frame. a adds, e edits, x marks done, r removes, u changes the unit, + and - zoom, q returns.");
        f.draggable = {taskbox::kStart, taskbox::kEnd, taskbox::kBar};
        f.contextual = {taskbox::kSelect, taskbox::kDone, taskbox::kStart, taskbox::kEnd, taskbox::kBar};
        return f;
    };

    const auto onIdle = [&] {
        const bool changed = box.reloadIfChanged();
        if (changed && box.statusMessage().rfind("Skipped", 0) == 0) m_notifications->add(box.statusMessage(), "WARNING");
        const bool late = notifyOverdue();
        // The bars of open tasks grow as time passes, so the page is drawn again each minute.
        static long long drawnMinute = 0;
        const long long minute = Taskbox::nowMinutes();
        const bool ticked = minute != drawnMinute;
        drawnMinute = minute;
        return changed || late || ticked;
    };

    // Saves a change, or says why it wasn't made.
    const auto changed = [&](bool made, const std::string& failure = "") {
        if (!made) {
            if (!failure.empty()) m_notifications->add(failure, "WARNING");
            return;
        }
        if (!box.save()) m_notifications->add(box.statusMessage(), "ERROR");
    };

    std::string next;
    const auto editTask = [&](int id) {
        const TimedTask* task = box.find(id);
        if (!task) {
            m_notifications->add("No task is selected", "INFO");
            return;
        }
        const TimedTask before = *task;
        const bool utc = m_context.useUtc;
        const auto text = m_screen->askField("Task text", tr("Blank keeps \"{0}\".", {printable(before.text)}), next);
        if (!text) return;
        const auto start = m_screen->askField(
            "Start", tr("Blank keeps {0}. Such as 09:30, 12-28 14:00, 2026-12-28, now, or +2 units from now.",
                        {Taskbox::formatTime(before.start, TimeUnit::Minutes, utc)}), next);
        if (!start) return;
        const auto length = m_screen->askField(
            "Length", tr("Blank keeps {0}. A number of {1}, or such as 90m, 2h, 1d or 1h30m.",
                         {Taskbox::formatDuration(before.end - before.start), tr(Taskbox::unitName(box.unit()))}), next);
        if (!length) return;
        long long from = before.start;
        long long minutes = before.end - before.start;
        if (!trim(*start).empty() && !Taskbox::parseStart(*start, box.unit(), utc, Taskbox::nowMinutes(), from)) {
            m_notifications->add("Not a time: " + printable(*start), "WARNING");
            return;
        }
        if (!trim(*length).empty() && !Taskbox::parseDuration(*length, box.unit(), minutes)) {
            m_notifications->add("Not a length: " + printable(*length), "WARNING");
            return;
        }
        bool made = box.setFrame(id, from, from + minutes);
        if (!trim(*text).empty()) made = box.rename(id, *text) || made;
        changed(made);
    };
    const auto removeTask = [&](int id, bool ask) {
        const TimedTask* task = box.find(id);
        if (!task) return;
        const bool agreed = !ask || m_screen->confirm("Remove task " + std::to_string(id) + "?\n" + printable(task->text),
                                                      mark("Remove Task"), mark("Remove"), mark("Keep"));
        if (agreed) changed(box.remove(id));
    };
    const auto taskMenu = [&](int id) {
        const TimedTask* task = box.find(id);
        if (!task) return;
        box.select(id);
        const std::string body = printable(task->text) + "\n" + Taskbox::frameText(*task, box.unit(), m_context.useUtc) + "  " +
                                 Taskbox::formatDuration(task->end - task->start);
        const std::string answer = m_screen->choose(
            tr("Task {0}", {std::to_string(id)}), body,
            {{"n", tr("Cancel"), tr("Go back. Nothing is changed."), false},
             {"x", task->done ? tr("Not Done") : tr("Done"), tr("Mark the task done, or not done."), false},
             {"r", tr("Remove"), tr("Remove the task. Asks first."), false},
             {"e", tr("Edit"), tr("Change the text, start and length of the task."), true}});
        if (answer == "x") changed(box.toggle(id));
        else if (answer == "r") removeTask(id, true);
        else if (answer == "e") editTask(id);
    };

    std::string leaveFor;
    while (true) {
        auto raw = m_screen->hold();
        const std::string key = next.empty() ? m_screen->ask(buildFrame(), "Taskbox", buildFrame, onIdle, 500) : next;
        next.clear();
        {
            std::string input = key;
            if (std::cin && menuAction(input, "Taskbox", "J")) continue;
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
        if (startsWith(key, kNav) && key != kNav + "J") {
            m_quitting = key == kNav + "Q";
            leaveFor = key;
            break;
        }
        box.reloadIfChanged();
        const int selected = box.selected();
        int id = 0;
        std::string rest;
        long long units = 0;
        Handle handle = Handle::Both;
        if (key == "f" || key == "F") {
            leaveFor = kNav + "Z";
            break;
        }
        if (key == "a" || key == "A") {
            const auto text = m_screen->askField("Task", "What to do. It starts after the last task, and lasts one unit.", next);
            if (text && !trim(*text).empty()) changed(box.add(*text) > 0);
        } else if (startsWith(key, "add:")) {
            changed(box.add(key.substr(4)) > 0, box.statusMessage());
        } else if (key == "e" || key == "E" || key == "\n") {
            editTask(selected);
        } else if (key == "x" || key == "X" || key == " ") {
            changed(box.toggle(selected), "No task is selected");
        } else if (key == "r" || key == "R") {
            removeTask(selected, true);
        } else if (key == "j" || key == "J") {
            box.selectNext(1);
        } else if (key == "k" || key == "K") {
            box.selectNext(-1);
        } else if (key == "u" || key == "U") {
            box.nextUnit();
            changed(true);
        } else if (key == "+" || key == "=") {
            box.zoomBy(1);
        } else if (key == "-") {
            box.zoomBy(-1);
        } else if (key == "0") {
            box.zoomFit();
        } else if (key == "[" || key == "]") {
            changed(box.adjust(selected, Handle::Start, key == "[" ? -1 : 1));
        } else if (key == "<" || key == ">") {
            changed(box.adjust(selected, Handle::End, key == "<" ? -1 : 1));
        } else if (key == "{" || key == "}") {
            changed(box.adjust(selected, Handle::Both, key == "{" ? -1 : 1));
        } else if (startsWith(key, taskbox::kUnit)) {
            TimeUnit unit = box.unit();
            if (Taskbox::parseUnit(key.substr(taskbox::kUnit.size()), unit)) {
                box.setUnit(unit);
                changed(true);
            } else {
                m_notifications->add("Unknown unit: " + printable(key.substr(taskbox::kUnit.size())), "WARNING");
            }
        } else if (startsWith(key, taskbox::kDone) && splitId(key.substr(taskbox::kDone.size()), id, rest)) {
            box.select(id);
            changed(box.toggle(id), "No task " + std::to_string(id));
        } else if (startsWith(key, taskbox::kSelect) && splitId(key.substr(taskbox::kSelect.size()), id, rest)) {
            // Selecting the selected task again edits it, as a second click does.
            const bool again = id == selected && m_screen->interactive;
            if (!box.select(id)) m_notifications->add("No task " + std::to_string(id), "WARNING");
            else if (again) editTask(id);
        } else if (const auto drag = parseDrag(key)) {
            if (Taskbox::parseHandle(drag->from, id, handle) && panelText > 0) {
                box.select(id);
                const auto fit = box.panelScale(panelText, m_context.useUtc);
                changed(box.moveHandle(id, handle, fit.minutesFor(drag->columns, Taskbox::stepMinutes(box.unit()))));
            }
        } else if (const auto context = parseContext(key)) {
            const std::string& on = context->input;
            bool found = Taskbox::parseHandle(on, id, handle);
            if (!found && startsWith(on, taskbox::kSelect)) found = splitId(on.substr(taskbox::kSelect.size()), id, rest);
            if (!found && startsWith(on, taskbox::kDone)) found = splitId(on.substr(taskbox::kDone.size()), id, rest);
            if (found) taskMenu(id);
        } else if (Taskbox::parseHandle(key, id, handle)) {
            box.select(id);  // a click on a bar without a drag
        } else if (startsWith(key, "del:") && splitId(key.substr(4), id, rest)) {
            removeTask(id, false);
        } else if (startsWith(key, "text:") && splitId(key.substr(5), id, rest)) {
            changed(box.rename(id, rest), "Unable to rename task " + std::to_string(id));
        } else if (startsWith(key, "at:") && splitId(key.substr(3), id, rest)) {
            long long start = 0;
            const TimedTask* task = box.find(id);
            if (task && Taskbox::parseStart(rest, box.unit(), m_context.useUtc, Taskbox::nowMinutes(), start)) {
                changed(box.setFrame(id, start, start + (task->end - task->start)));
            } else {
                m_notifications->add("Unable to start task " + std::to_string(id) + " at " + printable(rest), "WARNING");
            }
        } else if (startsWith(key, "len:") && splitId(key.substr(4), id, rest)) {
            long long minutes = 0;
            const TimedTask* task = box.find(id);
            if (!task) m_notifications->add("No task " + std::to_string(id), "WARNING");
            else if (Taskbox::parseDuration(rest, box.unit(), minutes)) changed(box.setFrame(id, task->start, task->start + minutes));
            else m_notifications->add("Not a length: " + printable(rest), "WARNING");
        } else if ((startsWith(key, "start:") || startsWith(key, "end:") || startsWith(key, "move:")) &&
                   splitId(key.substr(key.find(':') + 1), id, rest) && parseUnits(rest, units)) {
            const Handle moved = startsWith(key, "start:") ? Handle::Start : startsWith(key, "end:") ? Handle::End : Handle::Both;
            const bool known = box.select(id);
            changed(box.adjust(id, moved, units), known ? "Task " + std::to_string(id) + " is as it was" : "No task " + std::to_string(id));
        } else if (key == "ctrl:s" || key == "w" || key == "W") {
            changed(true);
        } else if (!key.empty()) {
            m_notifications->add("Unknown Taskbox command: " + printable(key), "WARNING");
        }
    }
    return leaveFor;
}

// ---------------------------------------------------------- the Workflows ---

std::string StatusCommand::runWorkflowsPanel(double health, long long latency_ms) {
    if (!m_workflows) {
        Command* workflow = m_registry ? m_registry->getCommand("workflow") : nullptr;
        m_workflows = std::make_unique<WorkflowTemplates>(workflow ? &workflow->metadata() : nullptr);
    } else {
        m_workflows->refresh();
    }
    WorkflowTemplates& templates = *m_workflows;
    // The tasks in the Taskbox that came from a workflow template, as WorkflowTemplates::taskboxKey.
    const auto taskboxKeys = [&] {
        std::set<std::string> keys;
        if (!m_taskbox) readTaskbox();
        else m_taskbox->reloadIfChanged();
        for (const auto& task : m_taskbox->tasks()) keys.insert(WorkflowTemplates::taskboxKey(task.source, task.text));
        return keys;
    };

    const auto buildFrame = [&] {
        Frame f;
        const auto inTaskbox = taskboxKeys();
        if (m_screen->interactive) {
            f = terminalFrame(TuiView::Workflows, TuiMode::Normal, health);
            const Style style = m_screen->style();
            f.panel = m_screen->arrange(true, [&](const PanelSpace& space) {
                Panel panel = templates.panel(space, style, inTaskbox);
                return panel;
            });
        } else {
            f = makeFrame(TuiView::Workflows, TuiMode::Normal, health, latency_ms, [&] {
                templates.render(std::cout, pageWidth(), m_screen->style());
            });
        }
        const std::string facts = tr("Template {0}", {templates.current()}) + "  |  " + templates.origin(templates.current());
        const std::string message = m_notifications->history().empty() ? "" : m_notifications->history().back().message;
        f.summary = statusLine(m_screen->style(), tr("WORKFLOWS"), facts, message, m_screen->interactive, m_screen->terminalColumns());
        f.status = "\n" + f.summary + "\n";
        f.help = tr("Pick a template on the right. Select a stage or task, then e edits it. + or t adds it to the Taskbox, r removes, [ and ] move, q returns.");
        f.contextual = {workflows::kStage, workflows::kTask};
        return f;
    };

    // Says what a change did, or why it wasn't made.
    const auto report = [&](bool made) {
        m_notifications->add(templates.statusMessage(), made ? "SUCCESS" : "WARNING");
    };
    std::string next;
    // NAME [ALIAS]
    const auto stageWords = [](const std::string& text, std::string& name, std::string& alias) {
        std::istringstream words(trim(text));
        words >> name >> alias;
        std::string more;
        const bool two = !(words >> more);
        return two && !name.empty();
    };
    const auto editSelected = [&] {
        const int stage = templates.stage();
        const int task = templates.task();
        if (templates.config().stages.empty()) return;
        if (task >= 0) {
            const std::string before = templates.tasksOf(stage)[static_cast<size_t>(task)];
            const auto text = m_screen->askField("Task text", tr("Blank keeps \"{0}\".", {printable(before)}), next);
            if (text && !trim(*text).empty()) report(templates.setTask(stage, task, *text));
            return;
        }
        const WorkflowStage st = templates.config().stages[static_cast<size_t>(stage)];
        const auto words = m_screen->askField("Stage name and alias",
                                              tr("One or two words, such as \"design des\". Blank keeps \"{0} {1}\".", {st.name, st.alias}), next);
        std::string name, alias;
        if (!words || trim(*words).empty()) return;
        if (!stageWords(*words, name, alias)) m_notifications->add("A stage is a name and an alias, each one word", "WARNING");
        else report(templates.renameStage(stage, name, alias));
    };
    const auto removeSelected = [&] {
        const int stage = templates.stage();
        const int task = templates.task();
        if (templates.config().stages.empty()) return;
        const std::string stageName = templates.config().stages[static_cast<size_t>(stage)].name;
        if (task >= 0) {
            if (m_screen->confirm("Remove task " + std::to_string(task + 1) + " of " + stageName + "?\n" +
                                      printable(templates.tasksOf(stage)[static_cast<size_t>(task)]),
                                  mark("Remove Task"), mark("Remove"), mark("Keep"))) {
                report(templates.removeTask(stage, task));
            }
            return;
        }
        const size_t count = templates.tasksOf(stage).size();
        if (m_screen->confirm("Remove the stage " + stageName + " and its " + std::to_string(count) + " tasks?", mark("Remove Stage"),
                              mark("Remove"), mark("Keep"))) {
            report(templates.removeStage(stage));
        }
    };
    // Adds tasks of the open template: a task, the tasks of a stage that aren't there yet, or
    // all of them. Each says which template and stage it came from.
    const auto addToTaskboxFrom = [&](int stage, int task, bool whole) {
        if (!readTaskbox()) return;
        const auto there = taskboxKeys();
        std::vector<std::pair<std::string, std::string>> chosen;  // text and where it came from
        for (int s = 0; s < static_cast<int>(templates.config().stages.size()); ++s) {
            if (!whole && s != stage) continue;
            const auto& tasks = templates.tasksOf(s);
            for (int t = 0; t < static_cast<int>(tasks.size()); ++t) {
                const std::string source = templates.sourceOf(s);
                const bool one = !whole && task >= 0;
                if (one && t != task) continue;
                // A stage adds what isn't there yet; a task that was chosen is added again if asked.
                if (!one && there.count(WorkflowTemplates::taskboxKey(source, tasks[static_cast<size_t>(t)]))) continue;
                chosen.push_back({tasks[static_cast<size_t>(t)], source});
            }
        }
        if (chosen.empty()) {
            m_notifications->add(whole || task < 0 ? "Those tasks are in the Taskbox already" : "No task is selected", "INFO");
            return;
        }
        const bool agreed = !whole || m_screen->confirm("Add the " + std::to_string(chosen.size()) + " tasks of " + templates.current() +
                                                            " that aren't in the Taskbox to it, one after another?",
                                                        mark("To Taskbox"), mark("Add"), mark("Cancel"));
        if (!agreed) return;
        int added = 0;
        for (const auto& [text, source] : chosen) added += m_taskbox->add(text, source) > 0 ? 1 : 0;
        if (!m_taskbox->save()) {
            m_notifications->add(m_taskbox->statusMessage(), "ERROR");
            m_taskbox->load(m_taskbox->filePath().string());
            return;
        }
        const std::string what = added == 1 ? "\"" + printable(chosen.front().first) + "\"" : std::to_string(added) + " tasks";
        m_notifications->add("Added " + what + " of " + (whole ? templates.current() : chosen.front().second.substr(9)) +
                                 " to the Taskbox (J opens it)",
                             "SUCCESS");
    };
    // A stage, or a stage and a task, as numbers from 0: "2" or "2:1".
    const auto parseItem = [](const std::string& text, int& stage, int& task) {
        const size_t colon = text.find(':');
        const std::string first = text.substr(0, colon);
        const std::string second = colon == std::string::npos ? "" : text.substr(colon + 1);
        const auto digits = [](const std::string& value) {
            const bool all = !value.empty() && value.size() < 6 && value.find_first_not_of("0123456789") == std::string::npos;
            return all;
        };
        if (!digits(first) || (colon != std::string::npos && !digits(second))) return false;
        stage = std::stoi(first);
        task = colon == std::string::npos ? -1 : std::stoi(second);
        return true;
    };
    // STAGE:REST, where STAGE is a number from 1, a name or an alias.
    const auto stageAnd = [&](const std::string& text, int& stage, std::string& rest) {
        const size_t colon = text.find(':');
        stage = templates.findStage(text.substr(0, colon));
        rest = colon == std::string::npos ? "" : text.substr(colon + 1);
        if (stage < 0) m_notifications->add("No stage " + printable(text.substr(0, colon)) + " in " + templates.current(), "WARNING");
        return stage >= 0;
    };
    const auto taskNumber = [&](int stage, const std::string& text, int& task, std::string& rest) {
        const size_t colon = text.find(':');
        const std::string digits = text.substr(0, colon);
        const bool number = !digits.empty() && digits.size() < 6 && digits.find_first_not_of("0123456789") == std::string::npos;
        task = number ? std::stoi(digits) - 1 : -1;
        rest = colon == std::string::npos ? "" : text.substr(colon + 1);
        const bool found = task >= 0 && task < static_cast<int>(templates.tasksOf(stage).size());
        if (!found) m_notifications->add("No task " + printable(digits) + " in that stage", "WARNING");
        return found;
    };

    std::string leaveFor;
    while (true) {
        auto raw = m_screen->hold();
        const auto idle = [&] {
            const bool late = notifyOverdue();
            return late;
        };
        const std::string key = next.empty() ? m_screen->ask(buildFrame(), "Workflows", buildFrame, idle, 500) : next;
        next.clear();
        {
            std::string input = key;
            if (std::cin && menuAction(input, "Workflows", "Z")) continue;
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
        if (startsWith(key, kNav) && key != kNav + "Z") {
            m_quitting = key == kNav + "Q";
            leaveFor = key;
            break;
        }
        int stage = 0;
        int task = 0;
        std::string rest;
        std::string name, alias;
        const bool clickedAgain = m_screen->interactive && m_screen->selection == Screen::Selection::Clicked;
        if (startsWith(key, workflows::kTemplate)) {
            if (!templates.open(key.substr(workflows::kTemplate.size()))) report(false);
        } else if (startsWith(key, workflows::kStage)) {
            const std::string digits = key.substr(workflows::kStage.size());
            stage = digits.empty() || digits.size() > 5 || digits.find_first_not_of("0123456789") != std::string::npos ? -1 : std::stoi(digits);
            const bool again = stage == templates.stage() && templates.task() < 0;
            templates.select(stage, -1);
            if (again && clickedAgain) editSelected();
        } else if (startsWith(key, workflows::kTask)) {
            const std::string where = key.substr(workflows::kTask.size());
            const size_t colon = where.find(':');
            const std::string first = where.substr(0, colon);
            const std::string second = colon == std::string::npos ? "" : where.substr(colon + 1);
            const auto digits = [](const std::string& text) {
                const bool all = !text.empty() && text.size() < 6 && text.find_first_not_of("0123456789") == std::string::npos;
                return all;
            };
            if (digits(first) && digits(second)) {
                stage = std::stoi(first);
                task = std::stoi(second);
                const bool again = stage == templates.stage() && task == templates.task();
                templates.select(stage, task);
                if (again && clickedAgain) editSelected();
            }
        } else if (key == "j" || key == "J") {
            templates.selectNext(1);
        } else if (key == "k" || key == "K") {
            templates.selectNext(-1);
        } else if (key == "e" || key == "E") {
            editSelected();
        } else if (key == "r" || key == "R") {
            removeSelected();
        } else if (key == "[" || key == "]") {
            report(templates.moveSelected(key == "[" ? -1 : 1));
        } else if (key == "s" || key == "S") {
            const auto words = m_screen->askField("Stage name and alias", "One or two words, such as \"review rev\". The alias is for task references like rev2.", next);
            if (words && !trim(*words).empty()) {
                if (stageWords(*words, name, alias)) report(templates.addStage(name, alias));
                else m_notifications->add("A stage is a name and an alias, each one word", "WARNING");
            }
        } else if (key == "a") {  // A is all to the Taskbox
            if (templates.config().stages.empty()) {
                m_notifications->add("Add a stage first: s", "INFO");
            } else {
                const auto text = m_screen->askField("Task", "What to do in the stage " + templates.config().stages[static_cast<size_t>(templates.stage())].name +
                                                                 ". {repo}, {commit}, {branch} and {path} are filled in.", next);
                if (text && !trim(*text).empty()) report(templates.addTask(templates.stage(), *text));
            }
        } else if (key == "c" || key == "C" || key == "b" || key == "B") {
            const bool copy = key == "c" || key == "C";
            const auto chosen = m_screen->askField("Template name", copy ? "The name of the copy: letters, digits, - and _." :
                                                                           "The name of the template: letters, digits, - and _.", next);
            if (chosen && !trim(*chosen).empty()) report(templates.create(*chosen, copy));
        } else if (key == "x" || key == "X" || key == "restore") {
            const bool custom = templates.isCustom();
            const std::string question = custom ? "Remove the template " + templates.current() + " and its file?\n" + templates.filePath()
                                                : "Remove the changes to " + templates.current() + "?\n" + templates.filePath();
            if (!templates.canRestore()) {
                report(templates.restore());
            } else if (key == "restore" || m_screen->confirm(question, custom ? mark("Remove Template") : mark("Restore Built-in"),
                                                             mark("Remove"), mark("Keep"))) {
                report(templates.restore());
            }
        } else if (key == "t" || key == "T") {
            addToTaskboxFrom(templates.stage(), templates.task(), false);
        } else if (key == "A") {
            addToTaskboxFrom(-1, -1, true);
        } else if (startsWith(key, workflows::kToTaskbox)) {
            if (parseItem(key.substr(workflows::kToTaskbox.size()), stage, task)) {
                templates.select(stage, task);
                addToTaskboxFrom(stage, task, false);
            }
        } else if (startsWith(key, "totaskbox:")) {
            std::string rest;
            int number = -1;
            if (stageAnd(key.substr(10), stage, rest)) {
                std::string text;
                if (rest.empty() || taskNumber(stage, rest, number, text)) addToTaskboxFrom(stage, rest.empty() ? -1 : number, false);
            }
        } else if (const auto context = parseContext(key)) {
            // A right-click on a stage or task.
            const std::string& on = context->input;
            const std::string item = startsWith(on, workflows::kStage) ? on.substr(workflows::kStage.size())
                                     : startsWith(on, workflows::kTask) ? on.substr(workflows::kTask.size())
                                                                        : "";
            if (parseItem(item, stage, task) && stage < static_cast<int>(templates.config().stages.size())) {
                templates.select(stage, task);
                const bool isTask = templates.task() >= 0;
                const std::string name = templates.config().stages[static_cast<size_t>(stage)].name;
                const std::string body = isTask ? printable(templates.tasksOf(stage)[static_cast<size_t>(templates.task())]) + "\n" + tr("Stage {0}", {name})
                                                : tr("Stage {0}", {name}) + "\n" + trCount("{0} task", "{0} tasks", static_cast<long long>(templates.tasksOf(stage).size()));
                const std::string answer = m_screen->choose(
                    isTask ? tr("Task {0}", {std::to_string(templates.task() + 1)}) : tr("Stage {0}", {name}), body,
                    {{"n", tr("Cancel"), tr("Go back. Nothing is changed."), false},
                     {"r", tr("Remove"), tr("Remove it. Asks first."), false},
                     {"e", tr("Edit"), isTask ? tr("Change the text of the task.") : tr("Rename the stage."), false},
                     {"t", tr("Add to Taskbox"), isTask ? tr("Add this task to the Taskbox.") : tr("Add the tasks of this stage that aren't in the Taskbox yet."), true}});
                if (answer == "t") addToTaskboxFrom(stage, templates.task(), false);
                else if (answer == "e") editSelected();
                else if (answer == "r") removeSelected();
            }
        } else if (startsWith(key, "addstage:")) {
            if (stageWords(key.substr(9), name, alias)) report(templates.addStage(name, alias));
            else m_notifications->add("A stage is a name and an alias, each one word", "WARNING");
        } else if (startsWith(key, "addtask:")) {
            if (stageAnd(key.substr(8), stage, rest)) {
                templates.select(stage, static_cast<int>(templates.tasksOf(stage).size()) - 1);
                report(templates.addTask(stage, rest));
            }
        } else if (startsWith(key, "settask:")) {
            std::string text;
            if (stageAnd(key.substr(8), stage, rest) && taskNumber(stage, rest, task, text)) report(templates.setTask(stage, task, text));
        } else if (startsWith(key, "deltask:")) {
            std::string text;
            if (stageAnd(key.substr(8), stage, rest) && taskNumber(stage, rest, task, text)) report(templates.removeTask(stage, task));
        } else if (startsWith(key, "delstage:")) {
            if (stageAnd(key.substr(9), stage, rest)) report(templates.removeStage(stage));
        } else if (startsWith(key, "copy:")) {
            report(templates.create(key.substr(5), true));
        } else if (startsWith(key, "blank:")) {
            report(templates.create(key.substr(6), false));
        } else if (!key.empty()) {
            m_notifications->add("Unknown Workflows command: " + printable(key), "WARNING");
        }
    }
    return leaveFor;
}

}  // namespace glia::app
