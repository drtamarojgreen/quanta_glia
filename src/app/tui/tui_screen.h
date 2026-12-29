#ifndef GLIA_APP_TUI_SCREEN_H
#define GLIA_APP_TUI_SCREEN_H

#include "tui_macro.h"
#include "tui_menu.h"
#include "tui_widgets.h"
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace glia::app {

// Selecting this, followed by a field's key, opens the file browser for the field.
inline const std::string kBrowsePrefix = "browse:";

// Pressing the mouse on a link that a frame lets be dragged, and letting go elsewhere, enters
// this followed by the drag, as dragInput writes it. It is input like any other, so that a
// macro plays it and it can be typed where there is no mouse.
inline const std::string kDragPrefix = "drag:";
// A right-click, or Shift+F10 or the Menu key, enters this on a frame that asks for it.
inline const std::string kContextPrefix = "context:";

struct DragInput {
    std::string from;     // the link that was pressed
    int fromOffset = -1;  // the column in it
    std::string to;       // the link it was let go over, if any
    int toOffset = -1;
    int columns = 0;      // how far it went, to the right and down
    int rows = 0;
};
std::string dragInput(const DragInput& drag);
std::optional<DragInput> parseDrag(const std::string& input);

struct ContextInput {
    std::string input;  // the link, or nothing outside one
    int offset = -1;    // the column in it, or -1 from the keyboard
};
std::string contextInput(const ContextInput& context);
std::optional<ContextInput> parseContext(const std::string& input);
// The Browse button that fits in the columns, or nothing.
std::string browseButton(const Style& style, const std::string& field, int columns);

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
    std::string group;     // the title of its menu
    std::string groupId;   // the same in English
    bool disabled = false;
};

struct PopupButton {
    std::string key;  // pressing it selects the button at once, and it is the button's input
    std::string label;
    std::string help;
    bool main = false;
};

struct PanelSection {
    std::string title;
    std::vector<std::string> lines;
    bool shrinks = false;  // may show fewer lines where the height is short, as for a list of what is recent
};

// A page in a terminal. It is drawn to fill the space between the menu and the status bar.
struct Panel {
    std::string title;
    std::vector<std::string> pinned;  // above what scrolls
    std::vector<std::string> lines;   // scroll
    std::vector<PanelSection> side;   // stay in place
    bool byColumn = false;            // Tab goes down the columns of links in lines
    bool stacked = false;             // the side didn't fit, so it follows lines
    int sideWidth = 0;
};

// What a panel can be written in.
struct PanelSpace {
    int text = 0;  // columns of the main part
    int side = 0;  // columns of a side section
    int rows = 0;  // of the main part, with what is pinned
    bool split = false;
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
    std::string location;  // in the menu bar of a terminal
    std::optional<Panel> panel;  // drawn instead of the body
    std::string body;     // scrolls when it doesn't fit
    std::string summary;  // the status bar of a terminal
    std::string status;   // the same for plain output
    std::string help;     // shown when nothing is highlighted
    std::vector<std::string> fields;  // inputs of links that text can be typed into
    std::vector<std::string> browsable;  // those of them that take a file
    std::optional<Popup> popup;       // only in a terminal
    bool spacious = true;
    // The starts of the inputs of the links that can be dragged, and of those that a right-click
    // is for. In contextual, "*" means anywhere on the page as well.
    std::vector<std::string> draggable;
    std::vector<std::string> contextual;
};

// Draws frames and reads input. In a terminal the menus drop down from the top row, the
// help is at the bottom, and the mouse works. Otherwise frames are printed whole and input is read
// line by line.
class Screen {
public:
    Screen();
    ~Screen();
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;
    const bool interactive;
    // Columns a page can fill, and the text of a dialog.
    int columns() const;
    int popupColumns() const;
    // Rows between the menu and the status bar.
    int pageRows() const;
    int terminalRows() const;
    int terminalColumns() const;
    // Writes the panel for the space there is, with its side below if it doesn't fit beside.
    Panel arrange(bool hasSide, const std::function<Panel(const PanelSpace&)>& write) const;
    // Rows of the page that were visible when it was last drawn, or 0.
    int visibleRows = 0;
    void setTheme(const Theme& theme);
    // Dense panels have no shadow below them, and so a row more each.
    void setDense(bool dense);
    // Whether output goes to a terminal that can show line-drawing characters.
    static bool hasLines();
    Style style() const;

    struct Hooks {
        // Handles what a menu does in place. place is the prompt of the page it is on. False
        // lets the page handle the input, which can have become another.
        std::function<bool(std::string& input, const std::string& place)> act;
        // Opens the file browser for a field or prompt, by its key or label, which has the text.
        std::function<std::optional<std::string>(const std::string& id, const std::string& text)> browse;
        // Asked before a step of the macro is entered. False stops it.
        std::function<bool(const MacroStep& step)> allow;
        std::function<void(const std::string& message, bool finished)> played;
    };
    // The macro is recorded and played here, where everything is entered. It has to outlive
    // this. A dialog is never recorded or played, and nor is a secret.
    void connect(Macro* macro, Hooks hooks);
    // The key of the open page in the menus.
    std::string openKey() const;
    // The page as it is, for a dialog over it.
    Frame page() const;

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
    // browsable fields and prompts open the file browser with Ctrl+O, or their Browse.
    Edit edit(std::string text, const std::string& help, const std::function<Frame(const std::string*, size_t)>& render,
              bool browsable = false);

    enum class DocKeyKind {
        Text, Enter, Backspace, Delete, Left, Right, Up, Down,
        Home, EndOfLine, PageUp, PageDown, Save, Undo, Redo, Click,
        // With Shift, to select.
        SelectLeft, SelectRight, SelectUp, SelectDown, SelectHome, SelectEnd,
        Drag,     // the mouse moved with the button down, or was let go after it did
        Context,  // a right-click on clickedInput, or Shift+F10 or the Menu key with nothing clicked
    };
    struct DocKey {
        DocKeyKind kind = DocKeyKind::Text;
        std::string text;
        std::string clickedInput;
        int clickedOffset = -1;
        DragInput drag;
        bool live = false;  // a Drag that is still going on
    };
    // Multi-line live document editing loop. Returns the clicked nav input that exited, if any.
    std::string editDocument(const std::string& help,
                             const std::function<Frame()>& render,
                             const std::function<bool(const DocKey&)>& onKey,
                             const std::function<bool()>& onIdle = nullptr,
                             int idleTimeoutMs = 80);

    struct ModalKey {
        enum class Kind {
            Text, Enter, Backspace, Delete, EraseLine, Left, Right, Up, Down, Home, End,
            PageUp, PageDown, WheelUp, WheelDown, Tab, ShowAll, Click
        };
        Kind kind = Kind::Text;
        std::string text;
        std::string input;  // of what was clicked
    };
    // A pop-up that handles its own keys, until onKey returns false or Esc closes it. It is
    // never recorded or played, and the page is as it was afterwards.
    void modal(const std::function<Frame()>& render, const std::function<bool(const ModalKey&)>& onKey);
    // The lines that a pop-up shows without scrolling.
    int popupRows() const;

    // The input of the highlighted link.
    std::string focus;

    // What is being dragged while the button is still down, for a page to show where it would go.
    const std::optional<DragInput>& dragging() const;

    // Keeps reading keys directly between calls, so none typed in between are lost or echoed.
    std::shared_ptr<void> hold() const;

    // These keep the last frame on the screen.
    // Nothing is returned if the prompt was cancelled. It can be left through the navigation
    // bar as well, and then next is set to the feature's input.
    std::optional<std::string> askField(const std::string& label, const std::string& help, std::string& next,
                                        bool secret = false, bool browsable = false);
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
    enum class Group { Page, PopupBody, PopupButtons };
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
    void remember(const std::vector<Hit>& found, Group group, bool pinned = false);
    int drawPanel(std::vector<std::string>& rows, int columns, int height);
    void drawBody(std::vector<std::string>& rows, int columns, int height);
    void drawMenu(std::vector<std::string>& rows, int columns, int height);
    std::string menuBar(int columns);
    bool asksForMenu(int key, int row, int column);
    void record(MacroStep step);
    void stopPlaying(const std::string& message, bool finished = false);
    bool pauseForStep(int milliseconds);
    const MacroStep* nextStep(const std::string& place, std::initializer_list<MacroStep::Kind> kinds);
    void drawPopup(std::vector<std::string>& rows, int columns);
    void draw(const std::string& prompt, const std::string& typed);
    std::string read(const std::string& prompt, const std::function<void()>& resized = nullptr,
                     const std::function<bool()>& onIdle = nullptr, int idleTimeoutMs = 250);
    const Hit* hitAt(int row, int column) const;
    struct Press {
        int row = 0;
        int column = 0;
        std::string input;
        int offset = 0;
    };
    // Notes a press on a link that can be dragged, and otherwise forgets any.
    void pressAt(int row, int column);
    DragInput dragTo(const Press& press, int row, int column) const;
    static bool listed(const std::vector<std::string>& starts, const std::string& input);
    bool onField() const;
    void moveFocus(const std::vector<Group>& groups, int direction);
    int& scroll();
    const Item* focused() const;

    Theme m_theme;
    bool m_dense = false;
    MainMenu m_menu;
    bool m_menuPending = false;  // asked for while editing
    int m_menuGroup = -1;        // the one that was asked for
    int m_barFirst = 0;          // the title at the left, where they don't all fit
    int m_menuLeft = 0;          // below the open title
    Macro* m_macro = nullptr;
    Hooks m_hooks;
    std::string m_place;  // of the last prompt
    std::string m_browseFirst;   // the field that is to be edited by browsing
    std::string m_browsePrompt;  // the prompt being asked, if it takes a file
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
    std::optional<Press> m_press;         // while the button is down on a link that can be dragged
    std::optional<DragInput> m_dragging;  // once it has moved
};

}

#endif
