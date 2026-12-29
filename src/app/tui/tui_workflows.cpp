#include "tui_workflows.h"
#include "tui_planning.h"
#include "../../util/app_files.h"
#include "../../util/i18n.h"
#include "../../util/string_utils.h"
#include <algorithm>
#include <filesystem>
#include <system_error>

namespace glia::app {

using glia::util::i18n::tr;
using glia::util::i18n::trCount;
using glia::util::printable;
using glia::util::trim;

namespace fs = std::filesystem;

const std::string WorkflowTemplates::kMain = "workflow";

namespace {
const std::vector<std::string> kNoTasks;
}

WorkflowTemplates::WorkflowTemplates(const CommandMetadata* meta) : m_meta(meta) {
    refresh();
}

void WorkflowTemplates::refresh() {
    m_names = {kMain};
    for (const auto& name : RepoTemplates::names()) {
        if (name != kMain) m_names.push_back(name);
    }
    const std::string wanted = m_current.empty() ? kMain : m_current;
    if (!load(wanted)) load(kMain);
}

bool WorkflowTemplates::load(const std::string& name) {
    WorkflowConfig loaded;
    if (name == kMain) {
        loaded = WorkflowConfig::resolve(m_meta);
    } else {
        std::string error;
        if (std::find(m_names.begin(), m_names.end(), name) == m_names.end() || !RepoTemplates::load(name, loaded, error)) {
            m_status = error.empty() ? "No template named " + name : error;
            return false;
        }
    }
    if (name != m_current) {
        m_stage = 0;
        m_task = -1;
    }
    m_current = name;
    m_config = loaded;
    m_stage = std::max(0, std::min(m_stage, static_cast<int>(m_config.stages.size()) - 1));
    m_task = std::min(m_task, static_cast<int>(tasksOf(m_stage).size()) - 1);
    return true;
}

const std::vector<std::string>& WorkflowTemplates::names() const {
    const std::vector<std::string>& names = m_names;
    return names;
}

bool WorkflowTemplates::open(const std::string& name) {
    const bool opened = load(name);
    if (opened) m_status = "Opened " + name;
    return opened;
}

const std::string& WorkflowTemplates::current() const {
    const std::string& name = m_current;
    return name;
}

const WorkflowConfig& WorkflowTemplates::config() const {
    const WorkflowConfig& config = m_config;
    return config;
}

const std::string& WorkflowTemplates::statusMessage() const {
    const std::string& status = m_status;
    return status;
}

std::string WorkflowTemplates::origin(const std::string& name) const {
    std::error_code ec;
    if (name == kMain) return glia::util::appfiles::exists(GliaPaths::configFile()) ? tr("main workflow, changed") : tr("main workflow");
    if (!RepoTemplates::isBuiltin(name)) return tr("custom");
    return RepoTemplates::hasFile(name) ? tr("built-in, changed") : tr("built-in");
}

std::string WorkflowTemplates::filePath() const {
    const std::string path = m_current == kMain ? GliaPaths::configFile() : RepoTemplates::filePath(m_current);
    return path;
}

bool WorkflowTemplates::canRestore() const {
    std::error_code ec;
    const bool restorable = m_current == kMain ? glia::util::appfiles::exists(GliaPaths::configFile()) : RepoTemplates::hasFile(m_current);
    return restorable;
}

bool WorkflowTemplates::isCustom() const {
    const bool custom = m_current != kMain && !RepoTemplates::isBuiltin(m_current);
    return custom;
}

// ------------------------------------------------------------- selection ---

int WorkflowTemplates::stage() const {
    const int stage = m_stage;
    return stage;
}

int WorkflowTemplates::task() const {
    const int task = m_task;
    return task;
}

const std::vector<std::string>& WorkflowTemplates::tasksOf(int stage) const {
    if (stage < 0 || stage >= static_cast<int>(m_config.stages.size())) return kNoTasks;
    const auto it = m_config.templateTasks.find(m_config.stages[static_cast<size_t>(stage)].name);
    return it == m_config.templateTasks.end() ? kNoTasks : it->second;
}

void WorkflowTemplates::select(int stage, int task) {
    if (stage < 0 || stage >= static_cast<int>(m_config.stages.size())) return;
    m_stage = stage;
    m_task = std::max(-1, std::min(task, static_cast<int>(tasksOf(stage).size()) - 1));
}

void WorkflowTemplates::selectNext(int step) {
    // Stages and their tasks, in the order they are shown.
    std::vector<std::pair<int, int>> items;
    for (int s = 0; s < static_cast<int>(m_config.stages.size()); ++s) {
        items.push_back({s, -1});
        for (int t = 0; t < static_cast<int>(tasksOf(s).size()); ++t) items.push_back({s, t});
    }
    if (items.empty()) return;
    int at = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].first == m_stage && items[i].second == m_task) at = static_cast<int>(i);
    }
    at = std::max(0, std::min(static_cast<int>(items.size()) - 1, at + step));
    m_stage = items[static_cast<size_t>(at)].first;
    m_task = items[static_cast<size_t>(at)].second;
}

int WorkflowTemplates::findStage(const std::string& ref) const {
    const std::string wanted = glia::util::toLower(trim(ref));
    if (!wanted.empty() && wanted.find_first_not_of("0123456789") == std::string::npos && wanted.size() < 6) {
        const int number = std::stoi(wanted);
        return number >= 1 && number <= static_cast<int>(m_config.stages.size()) ? number - 1 : -1;
    }
    for (size_t i = 0; i < m_config.stages.size(); ++i) {
        if (m_config.stages[i].name == wanted || m_config.stages[i].alias == wanted) return static_cast<int>(i);
    }
    return -1;
}

// --------------------------------------------------------------- changes ---

bool WorkflowTemplates::commit(WorkflowConfig changed, const std::string& what) {
    std::string error = changed.problem();
    bool saved = error.empty();
    if (saved && m_current == kMain) {
        std::error_code ec;
        fs::create_directories(fs::path(GliaPaths::configFile()).parent_path(), ec);
        saved = PlanningEditor::atomicWriteFile(GliaPaths::configFile(), changed.serialize());
        if (!saved) error = "Unable to save " + GliaPaths::configFile();
    } else if (saved) {
        saved = RepoTemplates::save(m_current, changed, error);
    }
    if (!saved) {
        m_status = error;
        return false;
    }
    m_config = changed;
    m_status = what + ", saved to " + filePath();
    return true;
}

bool WorkflowTemplates::addStage(const std::string& name, const std::string& alias) {
    WorkflowConfig changed = m_config;
    const std::string stageName = glia::util::toLower(trim(name));
    const std::string stageAlias = alias.empty() ? stageName : glia::util::toLower(trim(alias));
    const int at = changed.stages.empty() ? 0 : m_stage + 1;
    changed.stages.insert(changed.stages.begin() + at, {stageName, stageAlias});
    if (!commit(changed, "Added the stage " + stageName)) return false;
    select(at, -1);
    return true;
}

bool WorkflowTemplates::renameStage(int stage, const std::string& name, const std::string& alias) {
    if (stage < 0 || stage >= static_cast<int>(m_config.stages.size())) return false;
    WorkflowConfig changed = m_config;
    WorkflowStage& target = changed.stages[static_cast<size_t>(stage)];
    const std::string before = target.name;
    target.name = glia::util::toLower(trim(name));
    target.alias = alias.empty() ? target.name : glia::util::toLower(trim(alias));
    if (target.name != before) {
        auto it = changed.templateTasks.find(before);
        if (it != changed.templateTasks.end()) {
            std::vector<std::string> tasks = it->second;
            changed.templateTasks.erase(it);
            changed.templateTasks[target.name] = tasks;
        }
    }
    return commit(changed, "Renamed the stage " + before);
}

bool WorkflowTemplates::removeStage(int stage) {
    if (stage < 0 || stage >= static_cast<int>(m_config.stages.size())) return false;
    WorkflowConfig changed = m_config;
    const std::string name = changed.stages[static_cast<size_t>(stage)].name;
    changed.stages.erase(changed.stages.begin() + stage);
    changed.templateTasks.erase(name);
    if (!commit(changed, "Removed the stage " + name)) return false;
    select(std::max(0, std::min(stage, static_cast<int>(m_config.stages.size()) - 1)), -1);
    return true;
}

bool WorkflowTemplates::moveStage(int stage, int by) {
    const int to = stage + by;
    const int count = static_cast<int>(m_config.stages.size());
    if (stage < 0 || stage >= count || to < 0 || to >= count) return false;
    WorkflowConfig changed = m_config;
    std::swap(changed.stages[static_cast<size_t>(stage)], changed.stages[static_cast<size_t>(to)]);
    if (!commit(changed, "Moved the stage " + changed.stages[static_cast<size_t>(to)].name)) return false;
    select(to, -1);
    return true;
}

bool WorkflowTemplates::addTask(int stage, const std::string& text) {
    if (stage < 0 || stage >= static_cast<int>(m_config.stages.size())) return false;
    WorkflowConfig changed = m_config;
    auto& tasks = changed.templateTasks[changed.stages[static_cast<size_t>(stage)].name];
    const int at = stage == m_stage && m_task >= 0 ? m_task + 1 : static_cast<int>(tasks.size());
    tasks.insert(tasks.begin() + at, trim(text));
    if (!commit(changed, "Added a task to " + changed.stages[static_cast<size_t>(stage)].name)) return false;
    select(stage, at);
    return true;
}

bool WorkflowTemplates::setTask(int stage, int task, const std::string& text) {
    if (task < 0 || task >= static_cast<int>(tasksOf(stage).size())) return false;
    WorkflowConfig changed = m_config;
    changed.templateTasks[changed.stages[static_cast<size_t>(stage)].name][static_cast<size_t>(task)] = trim(text);
    return commit(changed, "Changed task " + std::to_string(task + 1) + " of " + changed.stages[static_cast<size_t>(stage)].name);
}

bool WorkflowTemplates::removeTask(int stage, int task) {
    if (task < 0 || task >= static_cast<int>(tasksOf(stage).size())) return false;
    WorkflowConfig changed = m_config;
    auto& tasks = changed.templateTasks[changed.stages[static_cast<size_t>(stage)].name];
    tasks.erase(tasks.begin() + task);
    if (!commit(changed, "Removed task " + std::to_string(task + 1) + " of " + changed.stages[static_cast<size_t>(stage)].name)) return false;
    select(stage, std::min(task, static_cast<int>(tasksOf(stage).size()) - 1));
    return true;
}

bool WorkflowTemplates::moveTask(int stage, int task, int by) {
    const int count = static_cast<int>(tasksOf(stage).size());
    const int to = task + by;
    if (task < 0 || task >= count || to < 0 || to >= count) return false;
    WorkflowConfig changed = m_config;
    auto& tasks = changed.templateTasks[changed.stages[static_cast<size_t>(stage)].name];
    std::swap(tasks[static_cast<size_t>(task)], tasks[static_cast<size_t>(to)]);
    if (!commit(changed, "Moved a task of " + changed.stages[static_cast<size_t>(stage)].name)) return false;
    select(stage, to);
    return true;
}

bool WorkflowTemplates::moveSelected(int by) {
    const bool moved = m_task >= 0 ? moveTask(m_stage, m_task, by) : moveStage(m_stage, by);
    return moved;
}

bool WorkflowTemplates::create(const std::string& name, bool copy) {
    const std::string wanted = trim(name);
    if (!RepoTemplates::validName(wanted) || wanted == kMain) {
        m_status = "A template name is letters, digits, - and _, and not " + kMain;
        return false;
    }
    if (std::find(m_names.begin(), m_names.end(), wanted) != m_names.end()) {
        m_status = "There is a template named " + wanted + " already";
        return false;
    }
    WorkflowConfig made;
    if (copy) made = m_config;
    else made.stages.push_back({"tasks", "tasks"});
    std::string error;
    if (!RepoTemplates::save(wanted, made, error)) {
        m_status = error;
        return false;
    }
    m_current = wanted;
    refresh();
    m_status = (copy ? "Copied to " : "Made ") + wanted + ", saved to " + filePath();
    return true;
}

bool WorkflowTemplates::restore() {
    if (!canRestore()) {
        m_status = "Nothing to restore: " + m_current + " has no file of its own";
        return false;
    }
    std::string error;
    std::error_code ec;
    const bool removed = m_current == kMain ? (error = glia::util::appfiles::remove(GliaPaths::configFile())).empty()
                                            : RepoTemplates::removeFile(m_current, error);
    if (!removed || ec) {
        m_status = error.empty() ? "Unable to remove " + filePath() + ": " + ec.message() : error;
        return false;
    }
    const std::string name = m_current;
    const bool gone = isCustom();
    if (gone) m_current = kMain;
    refresh();
    m_status = gone ? "Removed the template " + name : "Restored " + name + " to how it was";
    return true;
}

// ------------------------------------------------------------------ draw ---

std::string WorkflowTemplates::sourceOf(int stage) const {
    const bool known = stage >= 0 && stage < static_cast<int>(m_config.stages.size());
    const std::string source = "workflow " + m_current + "/" + (known ? m_config.stages[static_cast<size_t>(stage)].name : "");
    return source;
}

std::string WorkflowTemplates::taskboxKey(const std::string& source, const std::string& text) {
    const std::string key = source + "\n" + trim(text);
    return key;
}

std::vector<std::string> WorkflowTemplates::treeRows(const Style& style, int width, const std::set<std::string>& inTaskbox) const {
    std::vector<std::string> rows;
    if (m_config.stages.empty()) {
        rows.push_back(style.paint(&Theme::dim, fitText(tr("No stages. Press s to add one."), width)));
        return rows;
    }
    const std::string marker = style.lines ? "\u203a" : ">";
    // At the end of each row: + adds it to the Taskbox, and a check mark says that it is there.
    const int mark = 4;
    const std::string inside = style.paint(&Theme::success, style.lines ? " \u2713 " : " ok");
    for (int s = 0; s < static_cast<int>(m_config.stages.size()); ++s) {
        const WorkflowStage& st = m_config.stages[static_cast<size_t>(s)];
        const auto& tasks = tasksOf(s);
        const std::string source = sourceOf(s);
        int added = 0;
        for (const auto& text : tasks) added += inTaskbox.count(taskboxKey(source, text)) ? 1 : 0;
        const bool chosen = s == m_stage && m_task < 0;
        std::string heading = st.name + (st.alias != st.name ? " (" + st.alias + ")" : "") + "  " +
                              trCount("{0} task", "{0} tasks", static_cast<long long>(tasks.size()));
        if (added > 0) heading += "  " + tr("{0} in the Taskbox", {std::to_string(added)});
        heading = padText(fitText(printable(heading), width - 2 - mark), width - 2 - mark);
        heading = chosen ? style.paint(&Theme::navActive, heading) : style.paint(&Theme::header, heading);
        const bool allAdded = !tasks.empty() && added == static_cast<int>(tasks.size());
        const std::string stageMark = tasks.empty() ? std::string(static_cast<size_t>(mark), ' ')
                                      : allAdded  ? " " + inside
                                                  : " " + link(workflows::kToTaskbox + std::to_string(s),
                                                               tr("Add the tasks of {0} that aren't in the Taskbox yet.", {st.name}),
                                                               style.paint(&Theme::button, " + "));
        rows.push_back((chosen ? style.paint(&Theme::header, marker) : " ") + " " +
                       link(workflows::kStage + std::to_string(s),
                            tr("Stage {0}. Select it again to rename it.", {std::to_string(s + 1)}), heading) + stageMark);
        for (int t = 0; t < static_cast<int>(tasks.size()); ++t) {
            const bool on = s == m_stage && t == m_task;
            const std::string number = std::to_string(t + 1) + ". ";
            const std::string& task = tasks[static_cast<size_t>(t)];
            std::string text = padText(fitText(number + printable(task), width - 5 - mark), width - 5 - mark);
            if (on) text = style.paint(&Theme::navActive, text);
            const std::string id = std::to_string(s) + ":" + std::to_string(t);
            const std::string taskMark = inTaskbox.count(taskboxKey(source, task))
                                             ? " " + inside
                                             : " " + link(workflows::kToTaskbox + id, tr("Add this task to the Taskbox."),
                                                          style.paint(&Theme::button, " + "));
            rows.push_back("   " + (on ? style.paint(&Theme::header, marker) : std::string(" ")) + " " +
                           link(workflows::kTask + id,
                                tr("Task {0} of {1}. Select it again to change it, or right-click it.", {std::to_string(t + 1), st.name}), text) +
                           taskMark);
        }
        if (tasks.empty()) rows.push_back("     " + style.paint(&Theme::dim, fitText(tr("No tasks. Press a to add one."), width - 5)));
    }
    return rows;
}

Panel WorkflowTemplates::panel(const PanelSpace& space, const Style& style, const std::set<std::string>& inTaskbox) const {
    Panel panel;
    panel.title = tr("Workflow Template: {0}", {m_current});
    const auto button = [&](const std::string& key, const std::string& label, const std::string& help) {
        const std::string shown = " " + key + " " + label + " ";
        return link(key, help, style.paint(&Theme::button, fitText(shown, space.text)));
    };
    std::vector<std::string> tools = {
        button("s", tr("Add Stage"), tr("Add a stage after the selected one.")),
        button("a", tr("Add Task"), tr("Add a task to the selected stage, after the selected task.")),
        button("e", tr("Edit"), tr("Change the selected task, or the name of the selected stage.")),
        button("r", tr("Remove"), tr("Remove the selected task or stage. Asks first.")),
        button("[", tr("Up"), tr("Move the selected task or stage up.")),
        button("]", tr("Down"), tr("Move the selected task or stage down.")),
        button("t", tr("Add to Taskbox"), tr("Add the selected task, or the tasks of the selected stage, to the Taskbox. + on a row does it too.")),
        button("A", tr("All to Taskbox"), tr("Add the tasks of this template to the Taskbox, one after another. Asks first.")),
    };
    panel.pinned = flow(tools, space.text);
    panel.pinned.emplace_back();
    panel.lines = treeRows(style, space.text, inTaskbox);

    const int width = space.side;
    std::vector<std::string> list;
    for (const auto& name : m_names) {
        const bool on = name == m_current;
        const std::string label = (on ? (style.lines ? "● " : "(*) ") : (style.lines ? "○ " : "( ) ")) + name;
        const std::string note = origin(name);
        const int room = width - displayWidth(label) - 1;
        std::string row = padText(label, width);
        if (room > displayWidth(note) + 1) row = label + std::string(static_cast<size_t>(room - displayWidth(note)), ' ') + style.paint(&Theme::dim, note) + " ";
        else row = padText(fitText(label, width), width);
        list.push_back(link(workflows::kTemplate + name, tr("Open the template {0}: {1}.", {name, note}), on ? style.bold(row) : row));
    }
    list.emplace_back();
    for (const auto& row : flow({button("c", tr("Copy As"), tr("Make a template of your own that starts as a copy of this one.")),
                                 button("b", tr("Blank"), tr("Make a template of your own with one empty stage."))},
                                width)) {
        list.push_back(row);
    }
    panel.side.push_back({tr("Templates"), list});

    std::vector<std::string> about;
    int tasks = 0;
    for (int s = 0; s < static_cast<int>(m_config.stages.size()); ++s) tasks += static_cast<int>(tasksOf(s).size());
    const std::vector<std::pair<std::string, std::string>> facts = {
        {tr("Kind"), origin(m_current)},
        {tr("Stages"), std::to_string(m_config.stages.size())},
        {tr("Tasks"), std::to_string(tasks)},
        {tr("Saved in"), fitStart(printable(filePath()), width - 2)},
    };
    for (const auto& row : factRows(style, facts, width)) about.push_back(row);
    if (canRestore()) {
        const std::string label = isCustom() ? tr("Remove Template") : tr("Restore Built-in");
        const std::string help = isCustom() ? tr("Remove this template and its file. Asks first.")
                                            : tr("Remove the changes, so that the template is as glia has it. Asks first.");
        about.emplace_back();
        about.push_back(button("x", label, help));
    }
    if (m_current != kMain) {
        about.emplace_back();
        for (const auto& row : wrapWords(tr("{repo}, {commit}, {branch} and {path} are filled in when a repository's task list is made."), width)) {
            about.push_back(style.paint(&Theme::dim, row));
        }
    }
    panel.side.push_back({tr("About"), about, true});
    return panel;
}

void WorkflowTemplates::render(std::ostream& out, int width, const Style& style) const {
    out << "--- Workflow Templates ---\n";
    for (const auto& name : m_names) {
        out << " " << link(workflows::kTemplate + name, "Open " + name, (name == m_current ? "(*) " : "( ) ") + name)
            << "  [" << origin(name) << "]\n";
    }
    out << "\n--- Template: " << m_current << " ---\n";
    out << " Saved in: " << filePath() << "\n";
    if (!m_status.empty()) out << " Status: " << m_status << "\n";
    out << "\n";
    for (const auto& row : treeRows(style, std::max(30, width - 2), {})) out << " " << row << "\n";
    out << "\n Commands: tpl:NAME  addstage:NAME [ALIAS]  addtask:STAGE:TEXT  settask:STAGE:N:TEXT  deltask:STAGE:N\n"
        << "           delstage:STAGE  copy:NAME  blank:NAME  restore  totaskbox:STAGE[:N]  A (all to the Taskbox)  q\n"
        << " STAGE is a number from 1, a name or an alias. N is a task's number from 1.\n";
}

}
