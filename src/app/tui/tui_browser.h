#ifndef GLIA_APP_TUI_BROWSER_H
#define GLIA_APP_TUI_BROWSER_H

#include "tui_screen.h"
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace glia::app {

class ContainerWorkspace;

namespace browser {

constexpr size_t kMostEntries = 10000;

struct Entry {
    std::string name;  // as it is, which needn't be safe to show
    bool folder = false;
    bool regular = true;   // otherwise it can't be taken, as with a pipe
    bool hidden = false;
    bool known = false;    // whether the size and time are
    std::uintmax_t size = 0;
    long long modified = 0;  // seconds since 1970
};

struct Listing {
    std::string folder;  // absolute
    std::vector<Entry> entries;
    std::string problem;  // in English
    bool more = false;
};

enum class Kind { None, File, Folder, Other };

// Where files are browsed.
class Source {
public:
    virtual ~Source() = default;
    virtual Listing list(const std::string& folder) = 0;
    virtual Kind kind(const std::string& path) = 0;
    // The absolute path of what is typed while the folder is shown.
    virtual std::string resolve(const std::string& folder, const std::string& typed) = 0;
    // Whether the text is a path, rather than a name in the folder.
    virtual bool isPath(const std::string& typed) const = 0;
    virtual std::string parent(const std::string& path) const = 0;
};

class HostFiles : public Source {
public:
    Listing list(const std::string& folder) override;
    Kind kind(const std::string& path) override;
    std::string resolve(const std::string& folder, const std::string& typed) override;
    bool isPath(const std::string& typed) const override;
    std::string parent(const std::string& path) const override;
    // The root, or the drives on Windows.
    static std::vector<std::string> roots();
};

// Inside the running container of a workspace, through docker.
class ContainerFiles : public Source {
public:
    explicit ContainerFiles(const ContainerWorkspace& workspace);
    Listing list(const std::string& folder) override;
    Kind kind(const std::string& path) override;
    std::string resolve(const std::string& folder, const std::string& typed) override;
    bool isPath(const std::string& typed) const override;
    std::string parent(const std::string& path) const override;

private:
    const ContainerWorkspace& m_workspace;
    std::string m_home;
};

struct Place {
    std::string label;
    std::string path;
    bool file = false;  // taken at once, rather than shown
};

enum class Mode {
    Open,    // what is typed narrows the list
    Save,    // what is typed is the name
    Create,  // the name of a file to open, or of one to create
};

struct Request {
    std::string title;
    std::string action;
    Mode mode = Mode::Open;
    std::string folder;
    std::string otherwise;                // the folder to start in if that one can't be listed
    std::string name;                     // to start with
    std::vector<std::string> extensions;  // what is listed until all are shown. A saved name gets the first
    std::vector<Place> places;
    std::set<std::string> creatable;      // folders that are made when they are saved in
    bool takesFolders = false;
    bool confirmsReplace = false;
};

// The state of the pop-up, apart from the terminal.
class Browser {
public:
    Browser(Source& source, Request request);
    // False once it is done.
    bool handle(const Screen::ModalKey& key);
    const std::optional<std::string>& chosen() const;
    Popup popup(const Style& style, int columns, int rows);
    std::string help() const;

private:
    struct Shown {
        int entry;  // or one of those below
        bool folder;
    };
    static constexpr int kUp = -1;
    static constexpr int kHere = -2;

    bool go(const std::string& folder, const std::string& select = "");
    void refilter(const std::string& select = "");
    void move(int rows);
    void selectedChanged();
    void edited();
    bool activate();
    bool acceptText();
    bool take(const std::string& path, Kind kind);
    bool showsPlace() const;
    std::string saveTarget(std::string& problem);
    const Entry* entryAt(int shown) const;
    std::string pathOf(const Entry& entry);

    Source& m_source;
    Request m_request;
    Listing m_listing;
    std::vector<Shown> m_shown;
    std::optional<std::string> m_chosen;
    std::string m_text;
    size_t m_cursor = 0;
    std::string m_note;        // a problem, in English
    std::string m_replacing;   // what Enter again replaces
    bool m_typed = false;      // Enter takes the text, rather than what is highlighted
    bool m_inPlaces = false;
    bool m_all = false;
    int m_selected = -1;
    int m_clicked = -1;
    int m_first = 0;
    int m_place = 0;
    int m_placeFirst = 0;
    int m_listRows = 1;
};

std::optional<std::string> browse(Screen& screen, Source& source, Request request);

}

}

#endif
