#ifndef GLIA_APP_TUI_MACRO_H
#define GLIA_APP_TUI_MACRO_H

#include <cstddef>
#include <string>
#include <vector>

namespace glia::app {

// A step is what was chosen or entered, and where, rather than where it was clicked.
struct MacroStep {
    enum class Kind {
        Input,   // at a page's prompt, with the column in the clicked link, or -1
        Prompt,  // the answer to a prompt for a value
        Cancel,  // a prompt that was left
        Field,   // the text of a field, with 1 if Enter ended it
        Escape,  // a field that was left as it was
        Type,    // text typed into the plan
        Key,     // a key in the plan, with how often
        Click,   // a line of the plan, with the column
    };
    Kind kind = Kind::Input;
    std::string place;  // the prompt, in English, or the field's key
    std::string value;
    int number = -1;
};

// The macro of the session. Screen records it and plays it, and never in a dialog.
class Macro {
public:
    // The keys of the menu items that a macro can't use, as they are the File and Macro menus'.
    static const std::string kMenuOnly;
    static const std::string kAnywhere;  // the place of the steps that lead to the first page
    static const std::string kDocument;  // the place of the plan while it is edited
    static constexpr size_t kMostSteps = 5000;
    static constexpr size_t kLargestFile = 256 * 1024;

    enum class State { Idle, Recording, Playing };
    State state() const;
    bool recording() const;
    bool playing() const;

    const std::vector<MacroStep>& steps() const;
    // Whether there is anything to play, besides the way to where it starts.
    bool empty() const;
    size_t recordedSteps() const;
    bool unsaved() const;
    bool fromFile() const;
    bool approved() const;
    void approve();
    void markSaved();

    void record(std::vector<MacroStep> lead);
    // Returns false once there is no room, and then recording has stopped.
    bool add(const MacroStep& step);
    void play();
    void stop();
    // The step to enter now, or nullptr at the end.
    const MacroStep* current() const;
    void advance();
    size_t position() const;

    std::string write() const;
    static bool recognizes(const std::string& content);
    // Takes the macro in the file, if every step is one that can be recorded. panelKeys are
    // those of the menu items that a macro may use. Returns what is wrong, or "".
    std::string read(const std::string& content, const std::string& panelKeys);

private:
    std::vector<MacroStep> m_steps;
    State m_state = State::Idle;
    size_t m_next = 0;
    size_t m_lead = 0;
    size_t m_size = 0;  // about the bytes in its file
    bool m_unsaved = false;
    bool m_fromFile = false;
    bool m_approved = false;
};

}

#endif
