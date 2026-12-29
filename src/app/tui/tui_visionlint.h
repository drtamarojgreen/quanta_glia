#ifndef GLIA_APP_TUI_VISIONLINT_H
#define GLIA_APP_TUI_VISIONLINT_H

#include "tui_screen.h"
#include "tui_widgets.h"
#include <filesystem>
#include <map>
#include <ostream>
#include <string>
#include <vector>

namespace glia::app {

// What visionlint finds in a build or test log, and how its alternatives do when it tries them.
class VisionLintViewer {
public:
    explicit VisionLintViewer(std::filesystem::path directory);

    void setLog(const std::string& typed);
    void setSource(const std::string& typed);
    const std::string& log() const;
    const std::string& source() const;

    // "visionlint --report LOG". It changes nothing and runs nothing of the project's.
    bool lint();
    // "visionlint LOG SOURCE", which runs make in a copy for each alternative, so ask first.
    bool tryFixes();
    const std::string& problem() const;
    bool linted() const;
    int findingCount() const;
    int countOf(const std::string& name) const;
    std::string details(int index, int width) const;

    Panel panel(const PanelSpace& space, const Style& style) const;
    void render(std::ostream& out) const;

private:
    struct Finding {
        std::string type;
        std::string file;
        int line;
        std::string text;
    };
    struct Trial {
        std::string name;
        std::string where;
        bool builds;
    };

    std::filesystem::path m_directory;  // where glia started
    std::string m_log;
    std::string m_source;
    std::string m_problem;
    bool m_linted = false;
    bool m_tried = false;
    std::map<std::string, int> m_counts;
    std::vector<Finding> m_findings;
    std::vector<Trial> m_trials;
};

namespace visionview {
inline const std::string kFinding = "finding:";  // and its number from 1
}

}

#endif
