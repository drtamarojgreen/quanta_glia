#ifndef GLIA_APP_TUI_CORE_H
#define GLIA_APP_TUI_CORE_H

#include <vector>
#include <string>
#include <map>
#include <deque>
#include <set>
#include <chrono>

namespace glia::app {

enum class TuiMode { Normal, Palette, Vim };
enum class TuiView {
    Dashboard, Workspace, Notifications, AuditTrail, Explorer,
    Plugins, Changelog, History, Diff,
    Settings, Analytics, Alerts, Benchmarks,
    Container, Planning, Taskbox, Workflows,
    Sips, VisionLint  // at the end, as bookmarks are saved by number
};

struct Toast {
    std::string message;
    std::string severity;
    std::chrono::system_clock::time_point created = std::chrono::system_clock::now();
};

struct AuditEntry {
    std::string action;
    std::string timestamp;
    std::chrono::system_clock::time_point created = std::chrono::system_clock::now();
};

std::string formatTimestamp(std::chrono::system_clock::time_point when, bool absolute, bool useUtc);
std::string timezoneLabel(bool useUtc);
std::vector<double> parseHealthHistory(const std::string& serialized);
std::string serializeHealthHistory(const std::vector<double>& history);
std::vector<std::string> parseListState(const std::string& serialized);
std::string serializeListState(const std::vector<std::string>& items);
std::string builtInChangelog();

struct TuiContext {
    std::vector<std::string> bookmarks;
    std::vector<std::string> clipboardRing;
    std::vector<std::string> commandHistory;
    std::vector<TuiView> viewHistory;
    std::vector<AuditEntry> auditTrail;
    int paneWidth = 80;
    bool denseMode = false;
    int selectionIndex = 0;
    int tutorialStep = 0;
    std::vector<double> healthHistory;
    std::set<std::string> acknowledgedAlerts;
    std::string auditFilter;
    std::string historyFilter;
    std::string pin;
    bool absoluteTime = true;
    bool useUtc = false;
};

class UndoRedoManager {
public:
    void push(const std::string& state);
    std::string undo();
    std::string redo();
private:
    std::vector<std::string> m_stack;
    int m_ptr = -1;
};

class NotificationCenter {
public:
    void add(const std::string& msg, const std::string& sev = "INFO");
    const std::deque<Toast>& history() const { return m_history; }
private:
    std::deque<Toast> m_history;
};

class MacroRecorder {
public:
    void start();
    void stop();
    bool isActive() const;
    void record(const std::string& cmd);
    const std::vector<std::string>& getMacro() const { return m_macro; }
private:
    bool m_active = false;
    std::vector<std::string> m_macro;
};

}

#endif
