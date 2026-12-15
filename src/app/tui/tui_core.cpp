#include "tui_core.h"
#include <ctime>
#include <iomanip>
#include <sstream>

namespace glia::app {

std::string timezoneLabel(bool useUtc) {
    if (useUtc) return "UTC";
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    const std::tm* local = std::localtime(&now);
    if (local) {
        std::ostringstream tz;
        tz << std::put_time(local, "%Z");
        if (!tz.str().empty()) return tz.str();
    }
    return "Local";
}

std::string formatTimestamp(std::chrono::system_clock::time_point when, bool absolute, bool useUtc) {
    if (!absolute) {
        const auto diff = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now() - when).count();
        if (diff < 5) return "just now";
        if (diff < 60) return std::to_string(diff) + "s ago";
        if (diff < 3600) return std::to_string(diff / 60) + " min ago";
        if (diff < 86400) return std::to_string(diff / 3600) + " hr ago";
        return std::to_string(diff / 86400) + "d ago";
    }
    const std::time_t t = std::chrono::system_clock::to_time_t(when);
    const std::tm* tmVal = useUtc ? std::gmtime(&t) : std::localtime(&t);
    std::ostringstream ss;
    if (tmVal) {
        ss << std::put_time(tmVal, "%Y-%m-%d %H:%M:%S");
        if (useUtc) ss << " UTC";
    }
    return ss.str();
}

std::vector<double> parseHealthHistory(const std::string& serialized) {
    std::vector<double> values;
    std::stringstream ss(serialized);
    std::string token;
    while (std::getline(ss, token, ',')) {
        if (token.empty()) continue;
        try {
            size_t pos = 0;
            const double val = std::stod(token, &pos);
            if (pos == token.size() && val >= 0.0 && val <= 1.0) values.push_back(val);
        } catch (const std::exception&) {
            continue;
        }
    }
    return values;
}

std::string serializeHealthHistory(const std::vector<double>& history) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(4);
    for (size_t i = 0; i < history.size(); ++i) {
        if (i > 0) out << ",";
        out << history[i];
    }
    return out.str();
}

std::vector<std::string> parseListState(const std::string& serialized) {
    std::vector<std::string> items;
    std::stringstream ss(serialized);
    std::string token;
    while (std::getline(ss, token, ',')) {
        if (!token.empty()) items.push_back(token);
    }
    return items;
}

std::string serializeListState(const std::vector<std::string>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += ",";
        out += items[i];
    }
    return out;
}

std::string builtInChangelog() {
    const std::string notes =
        "# QuantaGlia Changelog\n\n"
        "## v1.1.0\n"
        "- Interactive terminal dashboard with mouse, keyboard focus, themes, and popups.\n"
        "- Container Workspace panel with Docker setup, archive, patch, copy, push, and saved YAML config.\n"
        "- Side-by-side Diff viewer supporting both host and container files.\n"
        "- Pruned directory scanning, hardened XML/config/state loaders, and real system checks.\n"
        "- Persisted settings, real command history, analytics, configurable alerts, and bookmarks.\n\n"
        "## v1.0.0\n"
        "- Native C++17 CLI/TUI toolkit with XML-driven commands, SDD scoring, QTL, and workflow tooling.\n";
    return notes;
}

void UndoRedoManager::push(const std::string& state) {
    if (m_ptr < (int)m_stack.size() - 1) {
        m_stack.erase(m_stack.begin() + m_ptr + 1, m_stack.end());
    }
    m_stack.push_back(state);
    m_ptr++;
}

std::string UndoRedoManager::undo() {
    return (m_ptr > 0) ? m_stack[--m_ptr] : "";
}

std::string UndoRedoManager::redo() {
    return (m_ptr < (int)m_stack.size() - 1) ? m_stack[++m_ptr] : "";
}

void NotificationCenter::add(const std::string& msg, const std::string& sev) {
    m_history.push_back({msg, sev, std::chrono::system_clock::now()});
    if (m_history.size() > 50) m_history.pop_front();
}

void MacroRecorder::start() {
    m_active = true;
    m_macro.clear();
}

void MacroRecorder::stop() {
    m_active = false;
}

bool MacroRecorder::isActive() const {
    const bool active = m_active;
    return active;
}

void MacroRecorder::record(const std::string& cmd) {
    if (m_active) m_macro.push_back(cmd);
}

}
