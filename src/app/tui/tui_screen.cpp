#include "tui_screen.h"
#include "../../cli/cli.h"
#include "../../platform/platform.h"
#include "../../util/string_utils.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef DISABLE_NEWLINE_AUTO_RETURN
#define DISABLE_NEWLINE_AUTO_RETURN 0x0008
#endif
#ifndef ENABLE_QUICK_EDIT_MODE
#define ENABLE_QUICK_EDIT_MODE 0x0040
#endif
#ifndef ENABLE_EXTENDED_FLAGS
#define ENABLE_EXTENDED_FLAGS 0x0080
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif
#else
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace glia::app {

namespace {
// A link is kOpen input kHelp help kLabel label kClose.
constexpr char kOpen = '\x01';
constexpr char kLabel = '\x02';
constexpr char kClose = '\x03';
constexpr char kHelp = '\x1f';
constexpr char kCursor = '\x04';

constexpr int kTimedOut = -1;
constexpr int kEndOfInput = -2;
constexpr int kWheelLines = 3;
constexpr size_t kHelpRows = 2;
constexpr int kMargin = 2;  // on both sides of the page

struct Size {
    int rows = 24;
    int columns = 80;
};

constexpr char kMouseOn[] = "\033[?1000h\033[?1006h";
constexpr char kMouseOff[] = "\033[?1006l\033[?1000l";

#ifdef _WIN32
bool findTerminal() {
    HANDLE inH = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE outH = GetStdHandle(STD_OUTPUT_HANDLE);
    if (inH == INVALID_HANDLE_VALUE || outH == INVALID_HANDLE_VALUE || !inH || !outH) return false;
    DWORD inMode = 0;
    DWORD outMode = 0;
    if (!GetConsoleMode(inH, &inMode) || !GetConsoleMode(outH, &outMode)) return false;
    const DWORD vtOut = (outMode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING) &
                        ~static_cast<DWORD>(DISABLE_NEWLINE_AUTO_RETURN);
    if (!SetConsoleMode(outH, vtOut)) return false;
    SetConsoleMode(outH, outMode);
    return true;
}

Size terminalSize() {
    Size size;
    HANDLE outH = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info{};
    if (outH != INVALID_HANDLE_VALUE && GetConsoleScreenBufferInfo(outH, &info)) {
        const int rows = info.srWindow.Bottom - info.srWindow.Top + 1;
        const int cols = info.srWindow.Right - info.srWindow.Left + 1;
        if (rows > 0 && cols > 0) {
            size.rows = rows;
            size.columns = cols;
        }
    }
    return size;
}

std::deque<unsigned char> winInputQueue;
DWORD winPrevButtons = 0;

void enqueueWinText(const std::string& seq) {
    for (unsigned char ch : seq) winInputQueue.push_back(ch);
}

void translateWinKey(const KEY_EVENT_RECORD& key) {
    const int reps = std::max(1, static_cast<int>(key.wRepeatCount));
    const WORD vk = key.wVirtualKeyCode;
    const bool shift = (key.dwControlKeyState & SHIFT_PRESSED) != 0;
    const bool ctrl = (key.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
    const bool alt = (key.dwControlKeyState & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
    std::string seq;
    if (vk == VK_UP) seq = "\033[A";
    else if (vk == VK_DOWN) seq = "\033[B";
    else if (vk == VK_RIGHT) seq = "\033[C";
    else if (vk == VK_LEFT) seq = "\033[D";
    else if (vk == VK_HOME) seq = "\033[H";
    else if (vk == VK_END) seq = "\033[F";
    else if (vk == VK_DELETE) seq = "\033[3~";
    else if (vk == VK_PRIOR) seq = "\033[5~";
    else if (vk == VK_NEXT) seq = "\033[6~";
    else if (vk == VK_TAB && shift) seq = "\033[Z";
    else if (vk == VK_ESCAPE) seq = "\x1b";

    if (!seq.empty()) {
        for (int i = 0; i < reps; ++i) enqueueWinText(seq);
        return;
    }
    if (ctrl && !alt && vk >= 'A' && vk <= 'Z') {
        const unsigned char ctrlByte = static_cast<unsigned char>(vk - 'A' + 1);
        for (int i = 0; i < reps; ++i) winInputQueue.push_back(ctrlByte);
        return;
    }
    const unsigned char ch = static_cast<unsigned char>(key.uChar.AsciiChar);
    if (ch != 0) {
        for (int i = 0; i < reps; ++i) winInputQueue.push_back(ch);
    }
}

bool pumpWinInput(int timeoutMs) {
    if (!winInputQueue.empty()) return true;
    HANDLE inH = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE outH = GetStdHandle(STD_OUTPUT_HANDLE);
    if (inH == INVALID_HANDLE_VALUE || !inH) return false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(0, timeoutMs));
    while (true) {
        DWORD count = 0;
        if (!GetNumberOfConsoleInputEvents(inH, &count)) return false;
        if (count == 0) {
            if (timeoutMs <= 0) return false;
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline) return false;
            const DWORD waitMs = static_cast<DWORD>(
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
            if (WaitForSingleObject(inH, waitMs) != WAIT_OBJECT_0) return false;
            if (!GetNumberOfConsoleInputEvents(inH, &count) || count == 0) continue;
        }
        while (count > 0) {
            INPUT_RECORD rec{};
            DWORD readCount = 0;
            if (!ReadConsoleInputA(inH, &rec, 1, &readCount) || readCount == 0) break;
            --count;
            if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) return false;
            if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown) {
                translateWinKey(rec.Event.KeyEvent);
            } else if (rec.EventType == MOUSE_EVENT) {
                const auto& mouse = rec.Event.MouseEvent;
                int viewLeft = 0;
                int viewTop = 0;
                CONSOLE_SCREEN_BUFFER_INFO info{};
                if (outH != INVALID_HANDLE_VALUE && GetConsoleScreenBufferInfo(outH, &info)) {
                    viewLeft = info.srWindow.Left;
                    viewTop = info.srWindow.Top;
                }
                const int col = std::max(1, static_cast<int>(mouse.dwMousePosition.X) - viewLeft + 1);
                const int row = std::max(1, static_cast<int>(mouse.dwMousePosition.Y) - viewTop + 1);
                if (mouse.dwEventFlags & MOUSE_WHEELED) {
                    const short delta = static_cast<short>(HIWORD(mouse.dwButtonState));
                    const int btn = delta > 0 ? 64 : 65;
                    enqueueWinText("\033[<" + std::to_string(btn) + ";" + std::to_string(col) + ";" + std::to_string(row) + "M");
                } else if (mouse.dwEventFlags == 0 || mouse.dwEventFlags == MOUSE_MOVED || mouse.dwEventFlags == DOUBLE_CLICK) {
                    const bool wasDown = (winPrevButtons & FROM_LEFT_1ST_BUTTON_PRESSED) != 0;
                    const bool isDown = (mouse.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED) != 0;
                    if (wasDown && !isDown) {
                        enqueueWinText("\033[<0;" + std::to_string(col) + ";" + std::to_string(row) + "m");
                    }
                    winPrevButtons = mouse.dwButtonState;
                }
            }
            if (!winInputQueue.empty()) return true;
        }
        if (timeoutMs <= 0) return false;
    }
}

bool inputPending(int timeoutMs = 0) {
    const bool ready = pumpWinInput(timeoutMs);
    return ready;
}

int readByte(int timeoutMs) {
    if (!pumpWinInput(timeoutMs)) return kTimedOut;
    const unsigned char byte = winInputQueue.front();
    winInputQueue.pop_front();
    return byte;
}

DWORD savedWinInMode = 0;
DWORD savedWinOutMode = 0;
UINT savedWinOutCP = 0;
bool winModesSaved = false;

void restoreTerminal() {
    if (!winModesSaved) return;
    HANDLE inH = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE outH = GetStdHandle(STD_OUTPUT_HANDLE);
    if (outH != INVALID_HANDLE_VALUE && outH) {
        DWORD written = 0;
        WriteFile(outH, kMouseOff, static_cast<DWORD>(sizeof(kMouseOff) - 1), &written, nullptr);
        SetConsoleMode(outH, savedWinOutMode);
    }
    if (inH != INVALID_HANDLE_VALUE && inH) SetConsoleMode(inH, savedWinInMode);
    if (savedWinOutCP != 0) SetConsoleOutputCP(savedWinOutCP);
    winModesSaved = false;
}

void restoreAndDie(int signal) {
    restoreTerminal();
    std::signal(signal, SIG_DFL);
    std::raise(signal);
}

class RawTerminal {
public:
    RawTerminal() {
        if (depth++ > 0) return;
        HANDLE inH = GetStdHandle(STD_INPUT_HANDLE);
        HANDLE outH = GetStdHandle(STD_OUTPUT_HANDLE);
        if (inH == INVALID_HANDLE_VALUE || outH == INVALID_HANDLE_VALUE || !inH || !outH) return;
        if (!GetConsoleMode(inH, &savedWinInMode) || !GetConsoleMode(outH, &savedWinOutMode)) return;
        savedWinOutCP = GetConsoleOutputCP();
        winModesSaved = true;
        winPrevButtons = 0;
        m_terminate = std::signal(SIGTERM, restoreAndDie);
        SetConsoleOutputCP(CP_UTF8);
        const DWORD vtOut = (savedWinOutMode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING) &
                            ~static_cast<DWORD>(DISABLE_NEWLINE_AUTO_RETURN);
        SetConsoleMode(outH, vtOut);
        const DWORD rawIn = (savedWinInMode & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT |
                                                ENABLE_QUICK_EDIT_MODE | ENABLE_VIRTUAL_TERMINAL_INPUT))
                            | ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT | ENABLE_EXTENDED_FLAGS;
        if (!SetConsoleMode(inH, rawIn)) {
            const DWORD basicIn = (savedWinInMode & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT))
                                  | ENABLE_WINDOW_INPUT;
            SetConsoleMode(inH, basicIn);
        }
        std::cout << kMouseOn << std::flush;
    }
    ~RawTerminal() {
        if (--depth > 0) return;
        std::cout << std::flush;
        restoreTerminal();
        std::signal(SIGTERM, m_terminate);
    }
    RawTerminal(const RawTerminal&) = delete;
    RawTerminal& operator=(const RawTerminal&) = delete;

private:
    static int depth;
    void (*m_terminate)(int) = SIG_DFL;
};
int RawTerminal::depth = 0;
#else
bool findTerminal() {
    const char* term = std::getenv("TERM");
    return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO) && term && *term && std::string(term) != "dumb";
}

Size terminalSize() {
    Size size;
    winsize window{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &window) == 0 && window.ws_row > 0 && window.ws_col > 0) {
        size.rows = window.ws_row;
        size.columns = window.ws_col;
    }
    return size;
}

// Whether there is something to read within the time.
bool inputPending(int timeoutMs = 0) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(STDIN_FILENO, &set);
    timeval timeout{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    return select(STDIN_FILENO + 1, &set, nullptr, nullptr, &timeout) > 0;
}

int readByte(int timeoutMs) {
    if (!inputPending(timeoutMs)) return kTimedOut;
    unsigned char byte = 0;
    if (::read(STDIN_FILENO, &byte, 1) == 1) return byte;
    return kEndOfInput;
}

// Being interrupted by this ends the wait in readByte, so that a resize is drawn at once.
void noteResize(int) {}

termios savedTerminal;

void restoreTerminal() {
    const auto written = ::write(STDOUT_FILENO, kMouseOff, sizeof(kMouseOff) - 1);
    static_cast<void>(written);
    tcsetattr(STDIN_FILENO, TCSANOW, &savedTerminal);
}

void restoreAndDie(int signal) {
    restoreTerminal();
    std::signal(signal, SIG_DFL);
    std::raise(signal);
}

// Reads keys and mouse events as they happen, only while this exists. Commands and their
// own prompts run with the terminal as it was. Only the outermost one does anything.
class RawTerminal {
public:
    RawTerminal() {
        if (depth++ > 0) return;
        tcgetattr(STDIN_FILENO, &savedTerminal);
        m_terminate = std::signal(SIGTERM, restoreAndDie);
        m_hangUp = std::signal(SIGHUP, restoreAndDie);
        m_resize = std::signal(SIGWINCH, noteResize);
        termios raw = savedTerminal;
        raw.c_iflag &= ~static_cast<tcflag_t>(IXON | IXOFF);
        raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO | ISIG | IEXTEN);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);
        std::cout << kMouseOn << std::flush;
    }
    ~RawTerminal() {
        if (--depth > 0) return;
        std::cout << std::flush;
        restoreTerminal();
        std::signal(SIGTERM, m_terminate);
        std::signal(SIGHUP, m_hangUp);
        std::signal(SIGWINCH, m_resize);
    }
    RawTerminal(const RawTerminal&) = delete;
    RawTerminal& operator=(const RawTerminal&) = delete;

private:
    static int depth;
    void (*m_terminate)(int) = SIG_DFL;
    void (*m_hangUp)(int) = SIG_DFL;
    void (*m_resize)(int) = SIG_DFL;
};
int RawTerminal::depth = 0;
#endif

enum class Key {
    Other, Idle, End, Interrupt, Text, Enter, Backspace, Escape, Tab, BackTab,
    Home, EndOfLine, Delete, EraseLine, Left, Right, Up, Down, PageUp, PageDown, WheelUp, WheelDown, Click,
    Save, Undo, Redo
};

struct Event {
    Key key = Key::Other;
    char text = 0;
    int row = 0;
    int column = 0;
};

Event decodeSequence(const std::string& sequence) {
    Event event;
    int button = 0;
    char last = 0;
    if (std::sscanf(sequence.c_str(), "<%d;%d;%d%c", &button, &event.column, &event.row, &last) == 4) {
        --event.row;
        --event.column;
        // Acting on the release means no mouse report is left over to be read as text.
        if (button == 0 && last == 'm') event.key = Key::Click;
        else if (button == 64) event.key = Key::WheelUp;
        else if (button == 65) event.key = Key::WheelDown;
    }
    else if (sequence == "A") event.key = Key::Up;
    else if (sequence == "B") event.key = Key::Down;
    else if (sequence == "C") event.key = Key::Right;
    else if (sequence == "D") event.key = Key::Left;
    else if (sequence == "Z") event.key = Key::BackTab;
    else if (sequence == "H" || sequence == "1~" || sequence == "7~") event.key = Key::Home;
    else if (sequence == "F" || sequence == "4~" || sequence == "8~") event.key = Key::EndOfLine;
    else if (sequence == "3~") event.key = Key::Delete;
    else if (sequence == "5~") event.key = Key::PageUp;
    else if (sequence == "6~") event.key = Key::PageDown;
    return event;
}

// The byte after an Esc that turned out to be a key of its own.
int heldByte = kTimedOut;

bool moreToRead() {
    if (heldByte != kTimedOut) return true;
    return inputPending();
}

Event nextEvent(int idleTimeoutMs = 250) {
    Event event;
    const int byte = heldByte != kTimedOut ? heldByte : readByte(idleTimeoutMs);
    heldByte = kTimedOut;
    if (byte == kTimedOut) event.key = Key::Idle;
    else if (byte == kEndOfInput || byte == 4) event.key = Key::End;
    else if (byte == 3) event.key = Key::Interrupt;
    else if (byte == 1) event.key = Key::Home;
    else if (byte == 5) event.key = Key::EndOfLine;
    else if (byte == 19) event.key = Key::Save;
    else if (byte == 21) event.key = Key::EraseLine;
    else if (byte == 25) event.key = Key::Redo;
    else if (byte == 26) event.key = Key::Undo;
    else if (byte == '\n' || byte == '\r') event.key = Key::Enter;
    else if (byte == 8 || byte == 127) event.key = Key::Backspace;
    else if (byte == '\t') event.key = Key::Tab;
    else if (byte == 27) {
        const int next = readByte(50);
        if (next != '[' && next != 'O') {
            heldByte = next;
            event.key = Key::Escape;
            return event;
        }
        std::string sequence;
        for (int c = readByte(50); c >= 0; c = readByte(50)) {
            sequence += static_cast<char>(c);
            if (c >= 0x40 && c <= 0x7e) break;
        }
        return decodeSequence(sequence);
    } else if (byte >= 0x20) {
        event.key = Key::Text;
        event.text = static_cast<char>(byte);
    }
    return event;
}

bool startsCharacter(char c) {
    const auto byte = static_cast<unsigned char>(c);
    return (byte & 0xC0) != 0x80;
}

// The end of the escape sequence that starts at position start.
size_t sequenceEnd(const std::string& text, size_t start) {
    size_t i = start + 1;
    if (i >= text.size() || text[i] != '[') return i;
    for (++i; i < text.size(); ++i) {
        if (text[i] >= 0x40 && text[i] <= 0x7e) return i + 1;
    }
    return i;
}

std::string withoutLinks(const std::string& text) {
    std::string out;
    bool hidden = false;
    for (char c : text) {
        if (c == kOpen) hidden = true;
        else if (c == kLabel) hidden = false;
        else if (c != kClose && c != kCursor && !hidden) out += c;
    }
    return out;
}

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> lines;
    std::stringstream stream(text);
    for (std::string line; std::getline(stream, line);) lines.push_back(line);
    return lines;
}

std::string withoutColors(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '\033') i = sequenceEnd(text, i);
        else out += text[i++];
    }
    return out;
}

// The given columns of plain text.
std::string slice(const std::string& text, int from, int count) {
    std::string out;
    int column = -1;
    for (char c : text) {
        if (startsCharacter(c)) ++column;
        if (column >= from && column < from + count) out += c;
    }
    return out;
}

// The end of the text that fits in the columns, so the cursor stays in view.
std::string tail(const std::string& text, int columns) {
    size_t start = 0;
    for (int extra = displayWidth(text) - std::max(1, columns); extra > 0; --extra) {
        do ++start; while (start < text.size() && !startsCharacter(text[start]));
    }
    return text.substr(start);
}

size_t previousCharacter(const std::string& text, size_t position) {
    if (position == 0) return 0;
    do --position; while (position > 0 && !startsCharacter(text[position]));
    return position;
}

size_t nextCharacter(const std::string& text, size_t position) {
    if (position >= text.size()) return text.size();
    do ++position; while (position < text.size() && !startsCharacter(text[position]));
    return position;
}

// Ends the program the way Ctrl-C normally does. If that is ignored, input ends instead.
void interrupt() {
    restoreTerminal();
    std::cout << "\033[0m\033[2J\033[H\033[?25h" << std::flush;
    std::raise(SIGINT);
    std::cin.setstate(std::ios::eofbit | std::ios::failbit);
}

std::string color(const std::string& parameters) {
    const std::string start = "\033[";
    return start + parameters + "m";
}
}

const std::string kCursorMark(1, kCursor);

std::string link(const std::string& input, const std::string& help, const std::string& label) {
    const std::string hidden = kOpen + input + kHelp + help + kLabel;
    return hidden + label + kClose;
}

int displayWidth(const std::string& text) {
    const std::string plain = withoutLinks(text);
    int width = 0;
    for (size_t i = 0; i < plain.size();) {
        if (plain[i] == '\033') {
            i = sequenceEnd(plain, i);
            continue;
        }
        if (startsCharacter(plain[i])) ++width;
        ++i;
    }
    return width;
}

Screen::Screen() : interactive(findTerminal()) {}

std::vector<std::string> wrapText(const std::string& text, int width) {
    std::vector<std::string> rows(1);
    int used = 0;
    for (char c : text) {
        if (c != kCursor && startsCharacter(c) && used++ == width) {
            rows.emplace_back();
            used = 1;
        }
        rows.back() += c;
    }
    return rows;
}

std::vector<std::string> wrapWords(const std::string& text, int width) {
    std::vector<std::string> rows(1);
    std::stringstream stream(text);
    for (std::string word; stream >> word;) {
        for (const auto& part : wrapText(word, std::max(1, width))) {
            if (!rows.back().empty() && displayWidth(rows.back()) + 1 + displayWidth(part) > width) rows.emplace_back();
            rows.back() += (rows.back().empty() ? "" : " ") + part;
        }
    }
    return rows;
}

std::string padText(const std::string& text, int width) {
    const int missing = std::max(0, width - displayWidth(text));
    return text + std::string(missing, ' ');
}

bool Screen::hasLines() {
    if (!glia::platform::Environment::isTerminal()) return false;
#ifdef _WIN32
    if (!glia::platform::Environment::getVar("WT_SESSION").empty() ||
        !glia::platform::Environment::getVar("TERM_PROGRAM").empty()) return true;
#endif
    for (const char* name : {"LC_ALL", "LC_CTYPE", "LANG"}) {  // the first one set decides
        const std::string locale = glia::util::toLower(glia::platform::Environment::getVar(name));
        if (locale.empty()) continue;
        return locale.find("utf-8") != std::string::npos || locale.find("utf8") != std::string::npos;
    }
    return false;
}

std::string fitText(const std::string& text, int width) {
    if (displayWidth(text) <= width) return text;
    return slice(text, 0, std::max(0, width - 2)) + "..";
}

Style Screen::style() const {
    Style style;
    style.theme = &m_theme;
    style.lines = hasLines();
    return style;
}

void Screen::setTheme(const Theme& theme) {
    m_theme = theme;
}

int Screen::columns() const {
    const int available = terminalSize().columns - 2 * kMargin;
    return std::max(20, available);
}

int Screen::popupColumns() const {
    const int available = std::min(terminalSize().columns - 12, 92);
    return std::max(16, available);
}

int& Screen::scroll() {
    if (m_frame.popup) return m_popupScroll;
    return m_scroll;
}

std::shared_ptr<void> Screen::hold() const {
    if (!interactive) return nullptr;
    return std::make_shared<RawTerminal>();
}

const Screen::Hit* Screen::hitAt(int row, int column) const {
    for (const auto& hit : m_hits) {
        if (row == hit.row && column >= hit.first && column <= hit.last) return &hit;
    }
    return nullptr;
}

bool Screen::onField() const {
    const auto& fields = m_frame.fields;
    return m_modal == Modal::None && focused() && std::find(fields.begin(), fields.end(), focus) != fields.end();
}

void Screen::setFrame(const Frame& frame) {
    if (m_frame.popup && !frame.popup) focus = m_pageFocus;
    if (frame.id != m_frame.id) {
        m_scroll = 0;
        focus.clear();
    }
    if (frame.popup && (!m_frame.popup || m_frame.popup->title != frame.popup->title)) {
        if (!m_frame.popup) m_pageFocus = focus;
        focus = frame.popup->focus;
        m_popupScroll = 0;
    }
    m_frame = frame;
}

void Screen::print() const {
    const char* gap = m_frame.spacious ? "\n" : "";
    std::cout << m_frame.banner << gap;
    if (!m_frame.nav.empty()) {
        std::cout << " ";
        for (const auto& item : m_frame.nav) {
            std::cout << color(item.active ? m_theme.navActive : m_theme.navIdle) << " " << item.key << ": " << item.label << " \033[0m  ";
        }
        std::cout << "\n\n" << gap;
    }
    std::cout << m_frame.breadcrumbs << withoutLinks(m_frame.body) << m_frame.status << std::flush;
}

// Makes the line exactly as wide as columns, on the base color, and notes where its links are.
std::string Screen::layoutLine(const std::string& line, int columns, int row, std::vector<Hit>& hits, const std::string& base) {
    const std::string reset = color("0;" + base);
    std::string out = reset;
    std::string around;  // colors set since the last reset, to go back to after a highlight
    Hit open{row, 0, 0, "", ""};
    bool inLink = false;
    int used = 0;
    auto close = [&]() {
        if (!inLink) return;
        inLink = false;
        open.last = used - 1;
        if (open.last >= open.first) hits.push_back(open);
        if (open.input == focus) out += reset + around;
    };
    for (size_t i = 0; i < line.size();) {
        const char c = line[i];
        if (c == '\033') {
            const size_t end = sequenceEnd(line, i);
            if (line[end - 1] == 'm') {
                const std::string sequence = line.substr(i, end - i);
                const bool resets = sequence == "\033[0m";
                around = resets ? "" : around + sequence;
                // A highlighted link has one color throughout.
                if (!inLink || open.input != focus) out += resets ? reset : sequence;
            }
            i = end;
            continue;
        }
        if (c == kOpen) {
            const size_t help = line.find(kHelp, i);
            const size_t label = line.find(kLabel, i);
            if (help == std::string::npos || label == std::string::npos || help > label) break;
            open.input = line.substr(i + 1, help - i - 1);
            open.help = line.substr(help + 1, label - help - 1);
            open.first = used;
            inLink = true;
            if (open.input == focus) out += color("0;" + m_theme.highlight);
            i = label + 1;
            continue;
        }
        if (c == kClose) {
            close();
        } else if (c == kCursor) {
            m_cursorRow = row;
            m_cursorColumn = std::min(used, columns - 1);
        } else if (c == '\t' || static_cast<unsigned char>(c) >= 0x20) {
            if (startsCharacter(c) && used++ == columns) {
                --used;
                break;
            }
            out += c == '\t' ? ' ' : c;
        }
        ++i;
    }
    close();
    return out + std::string(std::max(0, columns - used), ' ');
}

void Screen::remember(const std::vector<Hit>& found, Group group) {
    const bool scrolls = group == Group::Page || group == Group::PopupBody;
    for (const auto& hit : found) {
        bool known = false;
        for (const auto& item : m_items) known = known || item.input == hit.input;
        if (!known) m_items.push_back({hit.input, hit.help, scrolls ? hit.row : -1, group});
    }
}

// Centers the dialog over the rows, which are dimmed and lose their links.
void Screen::drawPopup(std::vector<std::string>& rows, int columns) {
    const Popup& popup = *m_frame.popup;
    const bool lines = hasLines();
    m_hits.clear();
    m_items.clear();
    m_cursorRow = -1;

    std::string buttons;
    for (const auto& button : popup.buttons) {
        buttons += (buttons.empty() ? "" : "  ") +
                   link(button.key, button.help, color(button.main ? m_theme.navActive : m_theme.button) + " " + button.key + " " +
                                                     button.label + " \033[0m");
    }
    std::vector<std::string> text;
    int inner = std::max(40, std::max(displayWidth(buttons), displayWidth(popup.title) + 4));
    for (const auto& line : linesOf(popup.body)) {
        // Plain text is wrapped rather than cut: a long path can be what is being agreed to.
        const bool plain = line.find('\033') == std::string::npos && line.find(kOpen) == std::string::npos;
        for (const auto& row : plain ? wrapText(line, popupColumns()) : std::vector<std::string>{line}) {
            text.push_back(row);
            inner = std::max(inner, displayWidth(row));
        }
    }
    inner = std::min(inner, popupColumns());
    const int count = static_cast<int>(text.size());
    m_bodyHeight = std::max(1, std::min(count, static_cast<int>(rows.size()) - 8));

    std::vector<Hit> bodyHits;
    std::vector<std::string> body;
    for (const auto& line : text) body.push_back(layoutLine(line, inner, static_cast<int>(body.size()), bodyHits, m_theme.surface));
    remember(bodyHits, Group::PopupBody);
    if (m_editing && m_cursorRow >= 0) {
        m_popupScroll = std::max(m_cursorRow - m_bodyHeight + 1, std::min(m_popupScroll, m_cursorRow));
    }
    m_popupScroll = std::max(0, std::min(m_popupScroll, count - m_bodyHeight));

    const int width = inner + 6;
    const int left = std::max(0, (columns - width) / 2);
    const int top = std::max(0, (static_cast<int>(rows.size()) - m_bodyHeight - 5) / 2);
    const std::string surface = color("0;" + m_theme.surface);
    const std::string border = surface + color(m_theme.border);
    const std::string side = lines ? surface + " " : border + ":" + surface;
    const std::string blank = side + std::string(inner + 4, ' ') + side;
    const std::string corner = lines ? " " : "+";
    auto across = [&](int length) {
        std::string run(length, lines ? ' ' : '-');
        return run;
    };

    std::vector<std::string> box;
    box.push_back(border + corner + across(1) + " " + color(m_theme.header) + popup.title + border + " " +
                  across(width - displayWidth(popup.title) - 5) + corner);
    box.push_back(blank);
    for (int i = m_popupScroll; i < m_popupScroll + m_bodyHeight; ++i) {
        box.push_back(side + "  " + (i < count ? body[i] : std::string(inner, ' ')) + surface + "  " + side);
    }
    box.push_back(blank);
    std::vector<Hit> buttonHits;
    const std::string indent(std::max(0, inner - displayWidth(buttons)), ' ');
    box.push_back(side + "  " + layoutLine(indent + buttons, inner, 0, buttonHits, m_theme.surface) + surface + "  " + side);
    remember(buttonHits, Group::PopupButtons);
    const std::string position = count > m_bodyHeight ? " " + std::to_string(m_popupScroll + 1) + "-" +
                                 std::to_string(m_popupScroll + m_bodyHeight) + " of " + std::to_string(count) + " " : "";
    box.push_back(border + corner + across(width - 3 - displayWidth(position)) + surface + position + border + across(1) + corner);

    // The same shaded shadow as a card's.
    const int shadow = lines && left + width < columns ? 1 : 0;
    if (shadow > 0) {
        const std::string shade = color("0;" + m_theme.base) + color(m_theme.border) + "\u2592";
        std::string below = color("0;" + m_theme.base) + " " + color(m_theme.border);
        for (int i = 0; i < width; ++i) below += "\u2592";
        box.front() += color("0;" + m_theme.base) + " ";
        for (size_t i = 1; i < box.size(); ++i) box[i] += shade;
        box.push_back(below);
    }

    const std::string dimmed = color("0;" + m_theme.base) + color(m_theme.dim);
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        std::string under = withoutColors(rows[i]);
        for (size_t at = under.find("\u2592"); at != std::string::npos; at = under.find("\u2592", at)) under.replace(at, 3, " ");
        rows[i] = dimmed + under;
        if (i < top || i >= top + static_cast<int>(box.size())) continue;
        rows[i] = dimmed + slice(under, 0, left) + box[i - top] + dimmed + slice(under, left + width + shadow, columns);
    }
    for (Hit hit : bodyHits) {
        if (hit.row < m_popupScroll || hit.row >= m_popupScroll + m_bodyHeight) continue;
        m_hits.push_back({hit.row - m_popupScroll + top + 2, hit.first + left + 3, hit.last + left + 3, hit.input, hit.help});
    }
    for (const Hit& hit : buttonHits) {
        m_hits.push_back({top + m_bodyHeight + 3, hit.first + left + 3, hit.last + left + 3, hit.input, hit.help});
    }
    if (m_cursorRow >= 0) {
        m_cursorRow += top + 2 - m_popupScroll;
        m_cursorColumn += left + 3;
    }
}

void Screen::draw(const std::string& prompt, const std::string& typed) {
    const Size size = terminalSize();
    const bool lines = hasLines();
    std::vector<std::string> rows;
    std::vector<Hit> none;
    m_hits.clear();
    m_items.clear();
    m_cursorRow = -1;

    const std::string title = std::string(" ") + (lines ? "\u25c6 " : "") + (m_frame.title.empty() ? "" : m_frame.title);
    std::string trail;
    for (const auto& line : linesOf(withoutColors(m_frame.breadcrumbs))) trail += line;
    if (displayWidth(title) + displayWidth(trail) + 3 > size.columns) trail.clear();
    rows.push_back(layoutLine(color(m_theme.header) + padText(title, size.columns - displayWidth(trail) - 1) + "\033[0m" +
                              color(m_theme.dim) + trail, size.columns, 0, none, m_theme.base));

    std::string navLine;
    int navWidth = 0;
    auto endNavLine = [&] {
        if (navWidth > 0) rows.push_back(layoutLine(navLine, size.columns, static_cast<int>(rows.size()), m_hits, m_theme.navIdle));
        navLine.clear();
        navWidth = 0;
    };
    for (const auto& item : m_frame.nav) {
        const std::string label = " " + item.key + " " + item.label + " ";
        if (navWidth + displayWidth(label) > size.columns) endNavLine();
        navLine += link(item.input, item.help, item.active ? color(m_theme.navActive) + label + "\033[0m" : label);
        navWidth += displayWidth(label);
    }
    endNavLine();
    remember(m_hits, Group::Nav);
    const std::string empty = layoutLine("", size.columns, 0, none, m_theme.base);
    if (m_frame.spacious && size.rows >= 24) rows.push_back(empty);

    const int topRows = static_cast<int>(rows.size());
    const int bodyColumns = columns();
    std::vector<Hit> bodyHits;
    std::vector<std::string> body = linesOf(m_frame.body);
    while (!body.empty() && withoutColors(withoutLinks(body.back())).find_first_not_of(' ') == std::string::npos) body.pop_back();
    // Only links and the cursor matter outside the rows in view, and a page can be a long file.
    std::vector<bool> laidOut(body.size(), false);
    auto layOut = [&](size_t i) {
        if (laidOut[i]) return;
        std::string line = body[i];
        if (line.size() > 8 && line.rfind("--- ", 0) == 0 && line.compare(line.size() - 4, 4, " ---") == 0) {
            line = color(m_theme.header) + (lines ? "\u258d" : "") + line.substr(4, line.size() - 8);
        } else if (line.rfind("---", 0) == 0 && line.find_first_not_of("-+ ") == std::string::npos) {
            std::string rule;
            for (char c : line) rule += !lines || c == ' ' ? std::string(1, c) : c == '+' ? "\u253c" : "\u2500";
            line = color(m_theme.border) + rule;
        }
        body[i] = layoutLine(line, bodyColumns, static_cast<int>(i), bodyHits, m_theme.base);
        laidOut[i] = true;
    };
    for (size_t i = 0; i < body.size(); ++i) {
        if (body[i].find(kOpen) != std::string::npos || body[i].find(kCursor) != std::string::npos) layOut(i);
    }
    remember(bodyHits, Group::Page);

    const int bodyRows = static_cast<int>(body.size());
    m_bodyHeight = std::max(1, size.rows - topRows - static_cast<int>(kHelpRows) - 2);
    visibleRows = m_bodyHeight;
    if (m_editing && !m_frame.popup && m_cursorRow >= 0) {
        m_scroll = std::max(m_cursorRow - m_bodyHeight + 1, std::min(m_scroll, m_cursorRow));
    }
    m_scroll = std::max(0, std::min(m_scroll, bodyRows - m_bodyHeight));
    for (int i = m_scroll; i < std::min(bodyRows, m_scroll + m_bodyHeight); ++i) layOut(static_cast<size_t>(i));
    if (m_cursorRow >= 0) {
        m_cursorRow += topRows - m_scroll;
        m_cursorColumn += kMargin;
    }
    const bool overflows = bodyRows > m_bodyHeight;
    const int thumb = overflows ? std::max(1, m_bodyHeight * m_bodyHeight / bodyRows) : 0;
    const int thumbStart = overflows ? m_scroll * (m_bodyHeight - thumb) / (bodyRows - m_bodyHeight) : 0;
    const std::string base = color("0;" + m_theme.base);
    for (int i = 0; i < m_bodyHeight; ++i) {
        const int line = m_scroll + i;
        const bool onThumb = i >= thumbStart && i < thumbStart + thumb;
        rows.push_back(line < bodyRows || overflows
                           ? base + "  " + (line < bodyRows ? body[line] : "") + base + " " + color(m_theme.border) +
                                 (onThumb ? (lines ? "\u2590" : "#") : " ")
                           : empty);
    }
    for (const Hit& hit : bodyHits) {
        if (hit.row < m_scroll || hit.row >= m_scroll + m_bodyHeight) continue;
        m_hits.push_back({hit.row + topRows - m_scroll, hit.first + kMargin, hit.last + kMargin, hit.input, hit.help});
    }
    // A prompt can be left through the top bar, but not through the page.
    if (m_modal == Modal::Field) {
        std::vector<Hit> hits;
        for (const auto& item : m_frame.nav) {
            for (const auto& hit : m_hits) {
                if (hit.input == item.input) hits.push_back(hit);
            }
        }
        m_hits = hits;
        m_items.clear();
        remember(m_hits, Group::Nav);
    }

    const std::string position = overflows ? "  Lines " + std::to_string(m_scroll + 1) + "-" +
                                 std::to_string(m_scroll + m_bodyHeight) + " of " + std::to_string(bodyRows) + " " : "";
    const int summaryWidth = std::max(0, size.columns - displayWidth(position));
    rows.push_back(layoutLine(m_frame.summary, summaryWidth, 0, none, m_theme.bar) +
                   (position.empty() ? "" : layoutLine(position, displayWidth(position), 0, none, m_theme.bar)));
    const std::string shownPrompt = prompt.empty() ? "" : " " + prompt + ": ";
    const int promptWidth = displayWidth(shownPrompt);
    const std::string shownTyped = tail(typed, size.columns - promptWidth - 1);
    const bool waiting = typed.empty() && m_modal == Modal::None && !prompt.empty();
    rows.push_back(layoutLine(color(m_theme.header) + shownPrompt + "\033[0m" + shownTyped +
                              (waiting ? color(m_theme.dim) + "type a key or a command" : ""), size.columns, 0, none, m_theme.base));
    if (m_frame.popup) drawPopup(rows, size.columns);

    const Item* item = focused();
    std::string help = m_frame.help;
    if (m_editing || (m_modal == Modal::Field && !item)) help = m_fieldHelp;
    else if (item) help = item->help;
    auto helpRows = wrapWords("Help: " + help, size.columns - 1);
    helpRows.resize(kHelpRows);
    for (const auto& row : helpRows) rows.push_back(layoutLine(color(m_theme.help) + " " + row, size.columns, 0, none, m_theme.base));

    std::string out = "\033[?25l\033[H";
    const int count = std::min(static_cast<int>(rows.size()), size.rows);
#ifdef _WIN32
    const char* rowBreak = "\r\n";
#else
    const char* rowBreak = "\n";
#endif
    for (int i = 0; i < count; ++i) out += rows[i] + (i + 1 < count ? rowBreak : "");
    int cursorRow = std::max(1, count - static_cast<int>(kHelpRows));
    int cursorColumn = std::min(size.columns, promptWidth + displayWidth(shownTyped) + 1);
    if (m_editing && m_cursorRow >= 0) {
        cursorRow = m_cursorRow + 1;
        cursorColumn = m_cursorColumn + 1;
    }
    out += "\033[0m\033[" + std::to_string(cursorRow) + ";" + std::to_string(cursorColumn) + "H";
    // Typing on a highlighted field goes there, so don't point at the prompt.
    if (m_editing || (!m_frame.popup && (!onField() || !typed.empty()))) out += "\033[?25h";
    std::cout << out << std::flush;
}

const Screen::Item* Screen::focused() const {
    for (const auto& item : m_items) {
        if (item.input == focus) return &item;
    }
    return nullptr;
}

void Screen::moveFocus(const std::vector<Group>& groups, int direction) {
    std::vector<Item> group;
    for (const auto& item : m_items) {
        if (std::find(groups.begin(), groups.end(), item.group) != groups.end()) group.push_back(item);
    }
    if (group.empty()) return;

    const int count = static_cast<int>(group.size());
    int current = direction > 0 ? -1 : count;
    for (int i = 0; i < count; ++i) {
        if (group[i].input == focus) current = i;
    }
    if (groups.front() == Group::Nav && (current < 0 || current == count)) {  // start beside the open feature
        for (const auto& item : m_frame.nav) {
            for (int i = 0; i < count; ++i) {
                if (item.active && item.input == group[i].input) current = i;
            }
        }
    }
    const Item& target = group[(current + direction + count) % count];
    focus = target.input;
    if (target.line >= 0) {
        int& first = scroll();
        if (target.line < first) first = target.line;
        else if (target.line >= first + m_bodyHeight) first = target.line - m_bodyHeight + 1;
    }
}

std::string Screen::read(const std::string& prompt, const std::function<void()>& resized,
                         const std::function<bool()>& onIdle, int idleTimeoutMs) {
    std::string typed;
    const auto raw = hold();
    Size size = terminalSize();
    selection = Selection::Entered;
    clickedOffset = -1;
    draw(prompt, typed);
    while (true) {
        const Event event = nextEvent(idleTimeoutMs);
        const Size now = terminalSize();
        const bool changed = now.rows != size.rows || now.columns != size.columns;
        if (changed) {
            size = now;
            if (resized) resized();
        }
        if (event.key == Key::Idle) {
            const bool idleUpdated = onIdle ? onIdle() : false;
            if (idleUpdated && resized) resized();
            if (!changed && !idleUpdated) continue;
            draw(prompt, typed);
            continue;
        }
        if (event.key == Key::Enter) {
            if (!typed.empty() || !focused()) return typed;
            if (m_modal == Modal::Field) selection = Selection::Clicked;
            return focus;
        }
        if (event.key == Key::End) {
            std::cin.setstate(std::ios::eofbit | std::ios::failbit);
            return "";
        }
        if (event.key == Key::Interrupt) {
            interrupt();
            return "";
        }
        if (event.key == Key::Save && m_modal == Modal::None && !m_frame.popup) {
            selection = Selection::Key;
            return "ctrl:s";
        }
        if (event.key == Key::Escape) {
            if (m_modal != Modal::None || m_frame.popup) {
                selection = Selection::Cancelled;
                return "";
            }
            typed.clear();
            focus.clear();
        }
        if (event.key == Key::Click) {
            if (const Hit* hit = hitAt(event.row, event.column)) {
                selection = Selection::Clicked;
                clickedOffset = std::max(0, event.column - hit->first);
                focus = hit->input;
                return focus;
            }
        }
        if (event.key == Key::Text && typed.empty() && onField()) {
            selection = Selection::Text;
            m_typeAhead = event.text;
            return focus;
        }
        if (event.key == Key::Text && m_frame.popup) {
            selection = Selection::Key;
            return std::string(1, event.text);
        }
        const bool popup = m_frame.popup.has_value();
        bool list = false;  // whether a dialog has anything to pick besides its buttons
        for (const auto& item : m_items) list = list || item.group == Group::PopupBody;
        const std::vector<Group> sideways = {popup ? Group::PopupButtons : Group::Nav};
        const std::vector<Group> all = popup ? std::vector<Group>{Group::PopupBody, Group::PopupButtons} : std::vector<Group>{Group::Page};
        switch (event.key) {
            case Key::Text: typed += event.text; break;
            case Key::Backspace: typed.resize(previousCharacter(typed, typed.size())); break;
            case Key::EraseLine: typed.clear(); break;
            case Key::Left: moveFocus(sideways, -1); break;
            case Key::Right: moveFocus(sideways, 1); break;
            case Key::BackTab: moveFocus(all, -1); break;
            case Key::Tab: moveFocus(all, 1); break;
            case Key::Up:
                if (list) moveFocus({Group::PopupBody}, -1);
                else --scroll();
                break;
            case Key::Down:
                if (list) moveFocus({Group::PopupBody}, 1);
                else ++scroll();
                break;
            case Key::WheelUp: scroll() -= kWheelLines; break;
            case Key::WheelDown: scroll() += kWheelLines; break;
            case Key::PageUp: scroll() -= m_bodyHeight; break;
            case Key::PageDown: scroll() += m_bodyHeight; break;
            default: break;
        }
        if (!moreToRead()) draw(prompt, typed);  // pasted text is drawn once
    }
}

Screen::Edit Screen::edit(std::string text, const std::string& help,
                          const std::function<Frame(const std::string*, size_t)>& render) {
    Edit result;
    const auto raw = hold();
    if (selection == Selection::Text) text += m_typeAhead;
    m_typeAhead.clear();
    selection = Selection::Entered;
    size_t cursor = text.size();
    m_fieldHelp = help;
    m_editing = true;
    Size size = terminalSize();
    bool redraw = true;
    for (bool done = false; !done;) {
        if (redraw && !moreToRead()) {
            setFrame(render(&text, cursor));
            draw("", "");
            redraw = false;
        }
        const Event event = nextEvent();
        const Size now = terminalSize();
        redraw = redraw || event.key != Key::Idle || now.rows != size.rows || now.columns != size.columns;
        size = now;
        switch (event.key) {
            case Key::Text: text.insert(cursor++, 1, event.text); break;
            case Key::Left: cursor = previousCharacter(text, cursor); break;
            case Key::Right: cursor = nextCharacter(text, cursor); break;
            case Key::Home: cursor = 0; break;
            case Key::EndOfLine: cursor = text.size(); break;
            case Key::Delete: text.erase(cursor, nextCharacter(text, cursor) - cursor); break;
            case Key::EraseLine:
                text.clear();
                cursor = 0;
                break;
            case Key::Backspace: {
                const size_t start = previousCharacter(text, cursor);
                text.erase(start, cursor - start);
                cursor = start;
                break;
            }
            case Key::Enter:
                result.accepted = result.advance = done = true;
                break;
            case Key::Tab:
            case Key::BackTab:
                result.accepted = done = true;
                if (m_frame.popup) moveFocus({Group::PopupBody, Group::PopupButtons}, event.key == Key::Tab ? 1 : -1);
                else moveFocus({Group::Page}, event.key == Key::Tab ? 1 : -1);
                break;
            case Key::Click: {
                const Hit* hit = hitAt(event.row, event.column);
                if (!hit || hit->input == focus) break;
                result.accepted = done = true;
                result.next = focus = hit->input;
                selection = Selection::Clicked;
                break;
            }
            case Key::Escape: done = true; break;
            case Key::End:
                std::cin.setstate(std::ios::eofbit | std::ios::failbit);
                done = true;
                break;
            case Key::Interrupt:
                interrupt();
                done = true;
                break;
            default: break;
        }
    }
    m_editing = false;
    result.text = text;
    return result;
}

std::string Screen::editDocument(const std::string& help,
                                 const std::function<Frame()>& render,
                                 const std::function<bool(const DocKey&)>& onKey,
                                 const std::function<bool()>& onIdle,
                                 int idleTimeoutMs) {
    if (!interactive) return "";
    const auto raw = hold();
    m_fieldHelp = help;
    focus.clear();
    m_editing = true;
    Size size = terminalSize();
    bool redraw = true;
    std::string leaveFor;
    for (bool done = false; !done;) {
        if (redraw && !moreToRead()) {
            setFrame(render());
            draw("", "");
            redraw = false;
        }
        const Event event = nextEvent(idleTimeoutMs);
        const Size now = terminalSize();
        const bool resized = now.rows != size.rows || now.columns != size.columns;
        size = now;
        if (event.key == Key::Idle) {
            const bool idleUpdated = onIdle ? onIdle() : false;
            redraw = redraw || resized || idleUpdated;
            continue;
        }
        redraw = true;
        if (event.key == Key::Escape) {
            done = true;
            continue;
        }
        if (event.key == Key::End) {
            std::cin.setstate(std::ios::eofbit | std::ios::failbit);
            done = true;
            continue;
        }
        if (event.key == Key::Interrupt) {
            interrupt();
            done = true;
            continue;
        }
        if (event.key == Key::WheelUp) {
            scroll() -= kWheelLines;
            continue;
        }
        if (event.key == Key::WheelDown) {
            scroll() += kWheelLines;
            continue;
        }
        if (event.key == Key::Click) {
            const Hit* hit = hitAt(event.row, event.column);
            if (hit && glia::util::startsWith(hit->input, "nav:")) {
                leaveFor = hit->input;
                selection = Selection::Clicked;
                focus = hit->input;
                done = true;
                continue;
            }
            DocKey dk;
            dk.kind = DocKeyKind::Click;
            if (hit) {
                dk.clickedInput = hit->input;
                dk.clickedOffset = std::max(0, event.column - hit->first);
            }
            if (!onKey(dk)) done = true;
            continue;
        }
        DocKey dk;
        bool dispatch = true;
        switch (event.key) {
            case Key::Text: dk.kind = DocKeyKind::Text; dk.text = event.text; break;
            case Key::Enter: dk.kind = DocKeyKind::Enter; break;
            case Key::Backspace: dk.kind = DocKeyKind::Backspace; break;
            case Key::Delete: dk.kind = DocKeyKind::Delete; break;
            case Key::Left: dk.kind = DocKeyKind::Left; break;
            case Key::Right: dk.kind = DocKeyKind::Right; break;
            case Key::Up: dk.kind = DocKeyKind::Up; break;
            case Key::Down: dk.kind = DocKeyKind::Down; break;
            case Key::Home: dk.kind = DocKeyKind::Home; break;
            case Key::EndOfLine: dk.kind = DocKeyKind::EndOfLine; break;
            case Key::PageUp: dk.kind = DocKeyKind::PageUp; break;
            case Key::PageDown: dk.kind = DocKeyKind::PageDown; break;
            case Key::Save: dk.kind = DocKeyKind::Save; break;
            case Key::Undo: dk.kind = DocKeyKind::Undo; break;
            case Key::Redo: dk.kind = DocKeyKind::Redo; break;
            default: dispatch = false; break;
        }
        if (dispatch && !onKey(dk)) done = true;
    }
    m_editing = false;
    return leaveFor;
}

void Screen::show(const Frame& frame) {
    setFrame(frame);
    if (interactive) draw("", "");
    else print();
}

std::string Screen::ask(const Frame& frame, const std::string& prompt, const std::function<Frame()>& resized,
                        const std::function<bool()>& onIdle, int idleTimeoutMs) {
    const auto makeAgain = [&] {
        if (resized) setFrame(resized());
    };
    setFrame(frame);
    if (interactive) return read(prompt, makeAgain, onIdle, idleTimeoutMs);
    print();
    return glia::cli::Prompter::ask(prompt);
}

std::optional<std::string> Screen::askField(const std::string& label, const std::string& help, std::string& next) {
    if (!interactive) {
        std::cout << " Help: " << help << "\n";
        return glia::cli::Prompter::ask(label);
    }
    // Enter on an empty prompt has to mean blank, so nothing starts out highlighted.
    m_modal = Modal::Field;
    focus.clear();
    m_fieldHelp = help + " Esc cancels.";
    const std::string value = read(label);
    m_modal = Modal::None;
    if (selection == Selection::Clicked) next = value;
    if (selection != Selection::Entered) return std::nullopt;
    return value;
}

std::string Screen::choose(const std::string& title, const std::string& text, const std::vector<PopupButton>& buttons) {
    const Frame page = m_frame;
    Frame frame = page;
    frame.fields.clear();
    frame.popup = Popup{title, text, buttons, buttons.front().key};
    setFrame(frame);
    std::string answer;
    while (answer.empty()) {
        std::string key = read("");
        if (key.empty() || !std::cin) key = buttons.front().key;
        key = glia::util::toLower(key);
        for (const auto& button : buttons) {
            if (button.key == key) answer = key;
        }
    }
    setFrame(page);
    return answer;
}

bool Screen::confirm(const std::string& question, const std::string& title, const std::string& yes, const std::string& no) {
    if (!interactive) return glia::cli::Prompter::confirm(question);
    return choose(title, question, {{"n", no, "Go back. Nothing is done.", false}, {"y", yes, "Go ahead.", true}}) == "y";
}

void Screen::leave() {
    if (interactive) std::cout << "\033[0m\033[2J\033[H" << std::flush;
}

void Screen::scrollBy(int delta) {
    scroll() = std::max(0, scroll() + delta);
}

void Screen::scrollToTop() {
    scroll() = 0;
}

void Screen::scrollToBottom() {
    scroll() = 1000000;
}

void Screen::pause(const std::string& prompt) {
    if (!interactive) {
        glia::cli::Prompter::ask(prompt);
        return;
    }
    std::cout << "\n" << prompt << ", or click anywhere: " << std::flush;
    const auto raw = hold();
    for (Key key = Key::Idle; key != Key::Enter && key != Key::Click && key != Key::Escape;) {
        key = nextEvent().key;
        if (key == Key::Interrupt) interrupt();
        if (key == Key::End) std::cin.setstate(std::ios::eofbit | std::ios::failbit);
        if (!std::cin) break;
    }
}

}
