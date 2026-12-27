#ifndef GLIA_APP_TUI_PANELS_H
#define GLIA_APP_TUI_PANELS_H

#include "tui_core.h"
#include "tui_screen.h"
#include "tui_widgets.h"
#include "../../audit/audit.h"
#include "../../trigger/trigger.h"
#include "../../util/i18n.h"
#include "../../util/xml_parser.h"
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace glia::app {

// Links enter what they select with these prefixes.
inline const std::string kThemePrefix = "theme:";
inline const std::string kRunPrefix = "run:";
inline const std::string kSetPrefix = "set:";
inline const std::string kAckPrefix = "ack:";
inline const std::string kFilterPrefix = "filter:";
inline const std::string kBmkPrefix = "bmk:";
inline const std::string kUnbmkPrefix = "unbmk:";
inline const std::string kLanguagePrefix = "lang:";

struct SystemCheck {
    std::string module;
    bool ok;
    std::string status;
};

// The content of each page of the dashboard in a terminal. A page is written for the space
// it gets, in the current language, and Screen places it.
namespace panels {

struct CommandInfo {
    std::string name;
    std::string description;
    std::string plugin;  // that it comes from, if it does
};

struct Alert {
    std::string id;
    std::string source;
    std::string level;
    bool acknowledged;
};

enum class Upstream { None, Current, Ahead, Behind, Diverged };

struct Repository {
    std::string name;
    std::string branch;
    Upstream upstream;
    bool modified;
};

struct Workspace {
    bool registered = false;
    bool found = false;
    std::string path;
    std::vector<Repository> repositories;
};

struct Bookmark {
    std::string id;
    std::string label;
};

struct Timings {
    double boot;
    double xml;
    double tui;
    long memoryKb;
    double cpuSeconds;
    int rows;
    int columns;
};

Panel dashboard(const PanelSpace& space, const Style& style, const std::vector<CommandInfo>& commands,
                const std::vector<SystemCheck>& checks, double health, const std::deque<Toast>& toasts,
                const TuiContext& context, const std::string& task, size_t taskCount);
Panel workspace(const PanelSpace& space, const Style& style, const Workspace& data);
Panel notifications(const PanelSpace& space, const Style& style, const std::deque<Toast>& toasts, const TuiContext& context);
Panel auditTrail(const PanelSpace& space, const Style& style, const TuiContext& context,
                 const std::vector<glia::audit::AuditEntry>& ledger, const std::function<std::string(const std::string&)>& named);
Panel history(const PanelSpace& space, const Style& style, const TuiContext& context,
              const std::vector<glia::trigger::HistoryEntry>& recorded, const std::vector<CommandInfo>& commands);
Panel analytics(const PanelSpace& space, const Style& style, const TuiContext& context,
                const std::vector<glia::trigger::HistoryEntry>& recorded);
Panel alerts(const PanelSpace& space, const Style& style, const std::vector<Alert>& list, const std::string& opened,
             double healthMin, int failureLimit);
Panel benchmarks(const PanelSpace& space, const Style& style, const Timings& timings);
Panel explorer(const PanelSpace& space, const Style& style, const std::shared_ptr<glia::util::XmlNode>& root, const std::string& path);
Panel commands(const PanelSpace& space, const Style& style, const std::vector<CommandInfo>& list,
               const std::vector<glia::trigger::HistoryEntry>& recorded);
Panel changelog(const PanelSpace& space, const Style& style, const std::string& notes, bool builtIn);
Panel settings(const PanelSpace& space, const Style& style, const ThemeManager& themes, const TuiContext& context,
               const std::vector<glia::util::i18n::Language>& languages, size_t plugins, size_t pluginsOn);
Panel keys(const PanelSpace& space, const Style& style, const std::vector<std::vector<std::string>>& rows);
Panel palette(const PanelSpace& space, const Style& style, const std::string& query, const std::vector<CommandInfo>& found,
              const std::vector<Bookmark>& bookmarks);

}

}

#endif
