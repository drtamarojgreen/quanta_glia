#ifndef GLIA_APP_TUI_SCREEN_H
#define GLIA_APP_TUI_SCREEN_H

#include "tui_widgets.h"
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace glia::app {

// Marks label as selectable with the mouse or keyboard. Selecting it enters input, and
// help is shown at the bottom of the screen while it is highlighted.
std::string link(const std::string& input, const std::string& help, const std::string& label);

// Put inside text being edited, to show the terminal's cursor there.
extern const std::string kCursorMark;

// Columns the text takes up, without link marks and colors.
int displayWidth(const std::string& text);

// Splits plain text into rows of at most width columns, and fills a row up to width.
std::vector<std::string> wrapText(const std::string& text, int width);
// Wraps at spaces instead, except in words that are too long for a row.
std::vector<std::string> wrapWords(const std::string& text, int width);
std::string padText(const std::string& text, int width);
// Shortens plain text that doesn't fit.
std::string fitText(const std::string& text, int width);

struct NavItem {
    std::string input;
    std::string key;
    std::string label;
    std::string help;
    bool active = false;
};

struct PopupButton {
    std::string key;  // pressing it selects the button at once, and it is the button's input
    std::string label;
    std::string help;
    bool main = false;
};

// A dialog over the page, which can't be used until the dialog is answered.
struct Popup {
    std::string title;  // scrolling and the highlight start over when this changes
    std::string body;
    std::vector<PopupButton> buttons;
    std::string focus;  // highlighted at first
};

struct Frame {
    int id = 0;           // scrolling and the highlight start over when this changes
    std::string title;    // one line, for a terminal
    std::string banner;   // the same for plain output
    std::vector<NavItem> nav;
    std::string breadcrumbs;
    std::string body;     // scrolls when it doesn't fit
    std::string summary;  // the status bar of a terminal
    std::string status;   // the same for plain output
    std::string help;     // shown when nothing is highlighted
    std::vector<std::string> fields;  // inputs of links that text can be typed into
    std::optional<Popup> popup;       // only in a terminal
    bool spacious = true;
};

// Draws frames and reads input. In a terminal the navigation bar stays at the top, the help
// at the bottom, and the mouse works. Otherwise frames are printed whole and input is read
// line by line.
class Screen {
public:
    Screen();
    const bool interactive;
    // Columns a page can fill, and the text of a dialog.
    int columns() const;
    int popupColumns() const;
    // Rows of the page that were visible when it was last drawn, or 0.
    int visibleRows = 0;
    void setTheme(const Theme& theme);
    // Whether output goes to a terminal that can show line-drawing characters.
    static bool hasLines();
    Style style() const;

    void show(const Frame& frame);
    // Returns what was typed, or the input of the selected link. At the end of input
    // std::cin is no longer good, as with Prompter. A frame that depends on the width of
    // the terminal is made again by resized.
    std::string ask(const Frame& frame, const std::string& prompt, const std::function<Frame()>& resized = nullptr,
                    const std::function<bool()>& onIdle = nullptr, int idleTimeoutMs = 250);

    // How the last input was given. Text means that something was typed while a field was
    // highlighted, and edit starts with it.
    // In a dialog, a key that isn't typed into a field is returned at once, as Key.
    enum class Selection { Entered, Clicked, Text, Key, Cancelled };
    Selection selection = Selection::Entered;
    int clickedOffset = -1;  // column offset inside the last clicked link, or -1

    struct Edit {
        bool accepted = false;
        bool advance = false;  // ended with Enter
        std::string text;
        std::string next;      // the link that was clicked to end it, if any
    };
    // Edits text in place. render draws the frame with the text and its cursor position.
    Edit edit(std::string text, const std::string& help, const std::function<Frame(const std::string*, size_t)>& render);

    enum class DocKeyKind {
        Text, Enter, Backspace, Delete, Left, Right, Up, Down,
        Home, EndOfLine, PageUp, PageDown, Save, Undo, Redo, Click
    };
    struct DocKey {
        DocKeyKind kind = DocKeyKind::Text;
        char text = 0;
        std::string clickedInput;
        int clickedOffset = -1;
    };
    // Multi-line live document editing loop. Returns the clicked nav input that exited, if any.
    std::string editDocument(const std::string& help,
                             const std::function<Frame()>& render,
                             const std::function<bool(const DocKey&)>& onKey,
                             const std::function<bool()>& onIdle = nullptr,
                             int idleTimeoutMs = 80);

    // The input of the highlighted link.
    std::string focus;

    // Keeps reading keys directly between calls, so none typed in between are lost or echoed.
    std::shared_ptr<void> hold() const;

    // These keep the last frame on the screen.
    // Nothing is returned if the prompt was cancelled. It can be left through the navigation
    // bar as well, and then next is set to the feature's input.
    std::optional<std::string> askField(const std::string& label, const std::string& help, std::string& next);
    // Returns the key of the button that was picked. Esc and the end of input pick the first
    // one, which is highlighted at first and has to be the one that does nothing. Only for
    // a terminal.
    std::string choose(const std::string& title, const std::string& text, const std::vector<PopupButton>& buttons);
    bool confirm(const std::string& question, const std::string& title = "Are you sure?", const std::string& yes = "Yes",
                 const std::string& no = "No");

    // Clears the screen for a command that prints its own output, then waits to come back.
    void leave();
    void pause(const std::string& prompt);
    void scrollBy(int delta);
    void scrollToTop();
    void scrollToBottom();

private:
    enum class Modal { None, Field };
    enum class Group { Nav, Page, PopupBody, PopupButtons };
    struct Item {
        std::string input;
        std::string help;
        int line;  // in what scrolls, or -1 outside it
        Group group;
    };
    struct Hit {
        int row, first, last;
        std::string input;
        std::string help;
    };

    void setFrame(const Frame& frame);
    void print() const;
    std::string layoutLine(const std::string& line, int columns, int row, std::vector<Hit>& hits, const std::string& base);
    void remember(const std::vector<Hit>& found, Group group);
    void drawPopup(std::vector<std::string>& rows, int columns);
    void draw(const std::string& prompt, const std::string& typed);
    std::string read(const std::string& prompt, const std::function<void()>& resized = nullptr,
                     const std::function<bool()>& onIdle = nullptr, int idleTimeoutMs = 250);
    const Hit* hitAt(int row, int column) const;
    bool onField() const;
    void moveFocus(const std::vector<Group>& groups, int direction);
    int& scroll();
    const Item* focused() const;

    Theme m_theme;
    Frame m_frame;
    Modal m_modal = Modal::None;
    bool m_editing = false;
    int m_cursorRow = -1;  // of kCursorMark: in the body while it is laid out
    int m_cursorColumn = 0;
    std::string m_typeAhead;
    std::string m_fieldHelp;
    std::string m_pageFocus;  // while a dialog is open
    int m_scroll = 0;
    int m_popupScroll = 0;
    int m_bodyHeight = 1;     // rows of what scrolls now
    std::vector<Hit> m_hits;    // on the screen now
    std::vector<Item> m_items;  // everything that can be highlighted, in order
};

}

#endif
