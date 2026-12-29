#ifndef GLIA_APP_TUI_WIDGETS_H
#define GLIA_APP_TUI_WIDGETS_H

#include <string>
#include <vector>
#include <memory>
#include <map>

namespace glia::app {

// Each color is the parameters of an SGR escape sequence. Nothing is told by color alone:
// severities and tabs have text too.
struct Theme {
    std::string name;
    std::string description;
    std::string base;       // text and background of the page
    std::string surface;    // the same for a dialog over it
    std::string border;
    std::string header;     // titles, and the keys of fields
    std::string dim;
    std::string help;
    std::string bar;        // status bar
    std::string navActive;  // the open tab, and the main button of a card or dialog
    std::string navIdle;
    std::string highlight;  // what Enter selects, and the field being edited
    std::string button;
    std::string field;      // where text can be typed
    std::string gutter;     // line numbers
    std::string success;
    std::string warning;
    std::string error;
    std::string overdue;    // a task past its time frame: red, or reversed without colors
};

// How cards are drawn: as plain text without a theme, and with + - | without lines.
struct Style {
    const Theme* theme = nullptr;
    bool lines = false;

    std::string paint(const std::string Theme::*color, const std::string& text) const;
    std::string bold(const std::string& text) const;
};

// A titled box of the given width, with at least minRows rows in it. Lines have to fit in
// width - 4 columns.
std::vector<std::string> card(const Style& style, const std::string& title, const std::vector<std::string>& lines, int width,
                              size_t minRows = 0);

// Puts columns of lines next to each other, where left is leftWidth columns wide.
std::vector<std::string> beside(const std::vector<std::string>& left, int leftWidth, const std::vector<std::string>& right);

// Puts the items, such as buttons, on as many rows as they need.
std::vector<std::string> flow(const std::vector<std::string>& items, int width);

// Names and values in two columns. A value that doesn't fit beside its name goes below it.
std::vector<std::string> factRows(const Style& style, const std::vector<std::pair<std::string, std::string>>& facts, int width);

// Shortens plain text from the start, for a path, whose end matters most.
std::string fitStart(const std::string& text, int width);

class ThemeManager {
public:
    ThemeManager();
    // Returns false, and changes nothing, if there is no such theme.
    bool setTheme(const std::string& name);
    void next();
    const Theme& current() const;
    std::string currentName() const;
    std::vector<Theme> themes;
private:
    size_t m_current = 0;
};

}

#endif
