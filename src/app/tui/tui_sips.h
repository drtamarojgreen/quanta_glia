#ifndef GLIA_APP_TUI_SIPS_H
#define GLIA_APP_TUI_SIPS_H

#include "tui_screen.h"
#include "tui_widgets.h"
#include "../../util/sip_ledger.h"
#include <filesystem>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace glia::app {

// The completed sips of a sorrel_checkouts.md, as "sorrel sips" lists them.
class SipsViewer {
public:
    explicit SipsViewer(std::filesystem::path directory);

    // Runs sorrel. False, with problem(), if it didn't list them.
    bool load();
    // A ledger, or a directory that has one. Blank is this repository's.
    void choose(const std::string& typed);
    const std::string& problem() const;
    int count() const;

    bool select(int index);
    void selectNext(int step);
    int selected() const;
    // All of the selected sip, for a dialog.
    std::string details(int width) const;

    Panel panel(const PanelSpace& space, const Style& style) const;
    void render(std::ostream& out) const;

private:
    std::vector<std::pair<std::string, std::string>> fieldsOf(const glia::util::sips::Sip& sip) const;

    std::filesystem::path m_directory;  // where glia started
    std::string m_wanted;
    std::string m_file;
    std::string m_problem;
    std::vector<glia::util::sips::Sip> m_sips;
    int m_failed = 0;
    int m_selected = 0;
};

namespace sipsview {
inline const std::string kSip = "sip:";  // and its number from 1
}

}

#endif
