#ifndef GLIA_APP_STATUS_CMD_H
#define GLIA_APP_STATUS_CMD_H

#include "command.h"
#include "tui/tui_core.h"
#include "tui/tui_container.h"
#include "tui/tui_diff.h"
#include "plugins.h"
#include "tui/tui_panels.h"
#include "tui/tui_planning.h"
#include "tui/tui_screen.h"
#include "tui/tui_sips.h"
#include "tui/tui_taskbox.h"
#include "tui/tui_visionlint.h"
#include "tui/tui_widgets.h"
#include "tui/tui_workflows.h"
#include "tui/tui_input.h"
#include <filesystem>
#include <functional>
#include <memory>
#include <set>

namespace glia::app {

// A line of the status bar: the mode, the facts of the page, and its latest message.
std::string statusLine(const Style& style, const std::string& mode, const std::string& facts, const std::string& message,
                       bool interactive, int columns);

class StatusCommand : public Command {
public:
    std::string name() const override { return "status"; }
    std::string description() const override { return "Show system status dashboard"; }
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;

    // The dashboard's part of glia --help, from the tables the dashboard itself uses.
    static void printHelp(std::ostream& out);

private:
    void renderHeader();
    void renderDashboard();
    void renderStatusBar(TuiMode mode, double health, long long latency_ms, double render_ms);
    void renderPalette(const std::string& query);
    void renderNotifications();
    std::vector<NavItem> renderTabBar(TuiView activeView) const;
    void renderWorkspaceView();
    void renderBreadcrumbs(TuiView view, TuiMode mode);
    void renderHelpPane(TuiView view);
    void renderTreeExplorer();
    void renderPluginManager();
    void renderAnalytics();
    void renderBenchmarks();
    void renderDiff(const DiffViewer::Editing* editing = nullptr);
    std::string summary(TuiMode mode, double health) const;
    // The dialogs. Without a terminal they are questions, or aren't asked at all.
    bool confirmQuit();
    void pushChanges(const std::function<Frame()>& page);
    bool agreeToPush(const std::function<Frame()>& page);
    bool agreeToPushPlain();
    void renderSettings();
    void useTheme(const std::string& name);
    void nextTheme();
    // The width a page can fill: the terminal's, or the one set with + and -.
    int pageWidth() const;
    Frame makeFrame(TuiView view, TuiMode mode, double health, long long latency_ms,
                    const std::function<void()>& renderBody);
    // What a terminal shows instead: the menu bar, the status bar and the page's own content.
    Frame terminalFrame(TuiView view, TuiMode mode, double health) const;
    Panel viewPanel(TuiView view, double health, const DiffViewer::Editing* editing = nullptr) const;
    Panel palettePanel(const std::string& query) const;
    std::vector<panels::CommandInfo> commandList() const;
    std::vector<panels::Alert> collectAlerts(double health) const;
    void inspectWorkspace();
    void chooseLanguage(const std::function<Frame()>& page);
    void useLanguage(const std::string& code);
    void setThemeQuietly(const std::string& name);
    static std::string macroPanelKeys();

    // The File and Macro menus, in status_actions.cpp.
    void addFileMenu(Frame& frame) const;
    void addMacroMenu(Frame& frame) const;
    void connectMenus();
    // False if the input isn't theirs, or the page has to be left first.
    bool menuAction(std::string& input, const std::string& place, const std::string& startKey);
    void loadConfiguration();
    bool openConfiguration(const std::filesystem::path& path);
    bool openMacro(const std::filesystem::path& path);
    // False if it is to be shown in Diff, which the page has to be left for.
    bool browseAnyFile();
    std::optional<std::string> browseFor(const std::string& id, const std::string& text);
    void selectPlugins();
    void switchTissdb(bool on, const std::function<Frame()>& page);
    bool setPluginsOff(const std::set<std::string>& off, const std::string& title);
    void saveConfiguration(bool asNew);
    void clearConfiguration();
    bool mayReplaceMacro();
    void loadMacro();
    void recordMacro(const std::string& place, const std::string& startKey);
    void playMacro();
    void saveMacro();
    bool allowStep(const MacroStep& step);
    // Returns the navigation bar input that closed the page, if any.
    std::string runContainerWorkspace(double health, long long latency_ms);
    std::string runPlanningPanel(double health, long long latency_ms);
    std::string runTaskboxPanel(double health, long long latency_ms);
    std::string runSipsPanel(double health, long long latency_ms);
    std::string runVisionLintPanel(double health, long long latency_ms);
    // Asks for the two directories, updates, and asks to commit. True if files were changed.
    bool updateLocal(const std::function<Frame()>& page, std::string& next);
    std::string runWorkflowsPanel(double health, long long latency_ms);
    // Reads the Taskbox, or reads it again if something else changed it. False if it can't be read.
    bool readTaskbox();
    // Adds a task for each text, and saves. Returns how many were added.
    int addToTaskbox(const std::vector<std::string>& texts, const std::string& source);
    // Asks whether to add the lines of the plan to the Taskbox as one task, or one for each line.
    void offerToTaskbox(const std::vector<std::string>& lines, const std::string& source);
    // Notifies once for each open task that has run past its time frame. True if it did.
    bool notifyOverdue();

    std::unique_ptr<NotificationCenter> m_notifications;
    std::unique_ptr<ThemeManager> m_themes;
    std::unique_ptr<KeyMapper> m_keyMapper;
    std::unique_ptr<UndoRedoManager> m_undoRedo;
    std::unique_ptr<MacroRecorder> m_macro;
    std::unique_ptr<ContainerWorkspace> m_container;
    std::unique_ptr<PlanningEditor> m_planning;
    std::unique_ptr<Taskbox> m_taskbox;
    std::unique_ptr<WorkflowTemplates> m_workflows;
    std::unique_ptr<SipsViewer> m_sips;
    std::unique_ptr<VisionLintViewer> m_visionLint;
    std::set<std::string> m_overdueNotified;  // the id and end of each task that was notified about
    DiffViewer m_diff;
    panels::Workspace m_workspace;  // as last inspected, as that runs git in each repository
    Macro m_menuMacro;  // in a terminal. Screen records and plays it, so it has to outlast Screen
    std::filesystem::path m_macroFile;
    std::filesystem::path m_configurationFile;  // what Save writes
    std::string m_fileToShow;                    // what File > Browse picked for Diff
    const std::string kOpenPrefix = "open:";     // before that file's path, in a macro too
    std::vector<plugins::Plugin> m_plugins;  // those that were there at the start
    std::set<std::string> m_pluginsOff;
    std::string m_startDirectory;
    std::set<std::string> m_allowedPlans;       // in the playback of a loaded macro
    std::unique_ptr<Screen> m_screen;
    TuiContext m_context;
    bool m_quitting = false;
};

}

#endif
