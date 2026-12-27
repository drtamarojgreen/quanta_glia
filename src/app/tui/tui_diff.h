#ifndef GLIA_APP_TUI_DIFF_H
#define GLIA_APP_TUI_DIFF_H

#include "tui_container.h"
#include "tui_screen.h"
#include "tui_widgets.h"
#include <ostream>
#include <string>
#include <vector>

namespace glia::app {

// Shows two files (from the host or a container) side by side with their differences, or one file.
class DiffViewer {
public:
    enum class Source { Container, Host };

    struct Side {
        std::string key;    // on the page
        std::string label;
        std::string help;
        std::string path;   // host path or container path (optional host:/container: prefix)
        Source source = Source::Container;
        std::vector<std::string> lines;
        std::string problem;  // why the file can't be shown
    };
    Side original{"<", "Original", "File in the container for the left side (or prefix host:). Relative paths start at home.", "", Source::Container, {}, ""};
    Side modified{">", "Modified", "File in the container for the right side (or prefix host:). Relative paths start at home.", "", Source::Container, {}, ""};
    bool onlyChanges = false;

    void toggleSource(Side& side);
    static std::string readHostFile(const std::string& path, std::string& content);

    // Reads the files that have a path again, and compares them if both do. Returns whether
    // everything could be read.
    bool load(const ContainerWorkspace& container);

    struct Editing {
        std::string key;
        std::string text;  // with the cursor's mark in it
    };
    void render(std::ostream& out, int width, const Style& style, bool links, const std::string& containerId,
                const Editing* editing = nullptr) const;
    // The same for a terminal, with the fields and buttons kept in view.
    Panel panel(const PanelSpace& space, const Style& style, const std::string& containerId,
                const Editing* editing = nullptr) const;

private:
    std::vector<std::string> fields(int width, const Style& style, bool links, const Editing* editing) const;
    void renderRows(std::ostream& out, int width, const Style& style) const;
    // A row of the page: line numbers counted from 1, or 0 where a side has no line.
    struct Row {
        size_t left = 0;
        size_t right = 0;
        bool changed = false;
    };

    bool compare();
    std::string summary() const;
    void renderRow(std::ostream& out, const Row& row, int width, const Style& style) const;

    std::vector<Row> m_rows;
    std::string m_problem;
};

}

#endif
