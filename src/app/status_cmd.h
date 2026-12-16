#ifndef GLIA_APP_STATUS_CMD_H
#define GLIA_APP_STATUS_CMD_H

#include "command.h"
#include "tui/tui_core.h"
#include "tui/tui_container.h"
#include "tui/tui_diff.h"
#include "tui/tui_planning.h"
#include "tui/tui_screen.h"
#include "tui/tui_widgets.h"
#include "tui/tui_input.h"
#include <functional>
#include <memory>

namespace glia::app {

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
    void renderDashboardCards(double health);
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
    // Returns the navigation bar input that closed the page, if any.
    std::string runContainerWorkspace(double health, long long latency_ms);
    std::string runPlanningPanel(double health, long long latency_ms);

    std::unique_ptr<NotificationCenter> m_notifications;
    std::unique_ptr<ThemeManager> m_themes;
    std::unique_ptr<KeyMapper> m_keyMapper;
    std::unique_ptr<UndoRedoManager> m_undoRedo;
    std::unique_ptr<MacroRecorder> m_macro;
    std::unique_ptr<ContainerWorkspace> m_container;
    std::unique_ptr<PlanningEditor> m_planning;
    DiffViewer m_diff;
    std::unique_ptr<Screen> m_screen;
    TuiContext m_context;
    bool m_quitting = false;
};

}

#endif
