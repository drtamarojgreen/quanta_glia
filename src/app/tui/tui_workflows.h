#ifndef GLIA_APP_TUI_WORKFLOWS_H
#define GLIA_APP_TUI_WORKFLOWS_H

#include "tui_screen.h"
#include "tui_widgets.h"
#include "../glia_workflow_cmds.h"
#include <ostream>
#include <set>
#include <string>
#include <vector>

namespace glia::app {

// The workflow templates, to pick one and change its stages and tasks. The main workflow's
// stages are kept in workflow.conf, and a repository template in templates/NAME.conf, which
// replaces a built-in template of the same name. Each change is saved at once.
class WorkflowTemplates {
public:
    static const std::string kMain;  // the name the main workflow has in the list

    // meta is the workflow command's, whose rules.xml lists come before workflow.conf.
    explicit WorkflowTemplates(const CommandMetadata* meta = nullptr);

    // Reads the names again, and the open template.
    void refresh();
    const std::vector<std::string>& names() const;
    bool open(const std::string& name);
    const std::string& current() const;
    const WorkflowConfig& config() const;
    const std::string& statusMessage() const;
    // "main workflow", "built-in", "built-in, changed" or "custom".
    std::string origin(const std::string& name) const;
    // Where the open template is saved.
    std::string filePath() const;
    // Whether removing its file changes anything: a built-in one or the main one goes back to
    // how it was, and a custom one is gone.
    bool canRestore() const;
    bool isCustom() const;

    // What is selected in the open template: a stage, or one of its tasks.
    int stage() const;
    int task() const;  // -1 for the stage itself
    void select(int stage, int task);
    void selectNext(int step);
    const std::vector<std::string>& tasksOf(int stage) const;

    bool addStage(const std::string& name, const std::string& alias);  // after the selected one
    bool renameStage(int stage, const std::string& name, const std::string& alias);
    bool removeStage(int stage);
    bool moveStage(int stage, int by);
    bool addTask(int stage, const std::string& text);  // after the selected task, or at the end
    bool setTask(int stage, int task, const std::string& text);
    bool removeTask(int stage, int task);
    bool moveTask(int stage, int task, int by);
    // Moves what is selected.
    bool moveSelected(int by);
    // A template of its own, as a copy of the open one or with one empty stage.
    bool create(const std::string& name, bool copy);
    bool restore();
    // A stage by its number from 1, its name or its alias, or -1.
    int findStage(const std::string& ref) const;

    // Where a task of the stage says it came from in the Taskbox: "workflow NAME/STAGE".
    std::string sourceOf(int stage) const;
    // inTaskbox has the tasks of this template that are in the Taskbox already, as sourceOf()
    // and the text with a newline between, and they are marked.
    static std::string taskboxKey(const std::string& source, const std::string& text);
    Panel panel(const PanelSpace& space, const Style& style, const std::set<std::string>& inTaskbox = {}) const;
    void render(std::ostream& out, int width, const Style& style) const;

private:
    bool load(const std::string& name);
    bool commit(WorkflowConfig changed, const std::string& what);
    std::vector<std::string> treeRows(const Style& style, int width, const std::set<std::string>& inTaskbox) const;

    const CommandMetadata* m_meta = nullptr;
    std::vector<std::string> m_names;
    std::string m_current;
    WorkflowConfig m_config;
    int m_stage = 0;
    int m_task = -1;
    std::string m_status;
};

// The inputs of the links on the Workflows page.
namespace workflows {
inline const std::string kTemplate = "tpl:";  // and the name
inline const std::string kStage = "stg:";     // and the number of the stage from 0
inline const std::string kTask = "tsk:";      // and the numbers of the stage and the task, such as 0:2
inline const std::string kToTaskbox = "tbx:"; // and the number of a stage, or of a stage and a task
}

}

#endif
