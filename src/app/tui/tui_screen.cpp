#include "tui_screen.h"
#include "../../cli/cli.h"
#include "../../platform/platform.h"
#include "../../util/i18n.h"
#include "../../util/string_utils.h"
#include "../../util/unicode.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <set>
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

using glia::util::i18n::mark;
using glia::util::i18n::tr;
using glia::util::i18n::trText;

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
constexpr int kWideEnoughForOneHelpRow = 100;
constexpr int kWideEnoughForSide = 76;
constexpr int kNarrowestSide = 32;
constexpr int kWidestSide = 56;
constexpr int kLeastShrunk = 2;  // lines left of a section that shrinks
const std::string kMenuLink = "menu:";  // and the number of the group
constexpr int kStepMs = 280;       // for each step of a macro, so that it can be followed
constexpr int kTypeMs = 12;        // for each character that one types
constexpr int kMargin = 2;  // on both sides of the page

struct Size {
    int rows = 24;
    int columns = 80;
};

int helpRowsFor(const Size& size) {
    const int rows = size.columns >= kWideEnoughForOneHelpRow ? 1 : 2;
    return rows;
}

int pageRowsFor(const Size& size) {
    const int rows = size.rows - 3 - helpRowsFor(size);  // the menu, the status and the prompt
    return std::max(1, rows);
}

// Button-event tracking (1002) reports moves only while a button is down, for dragging.
constexpr char kMouseOn[] = "\033[?1000h\033[?1002h\033[?1006h";
constexpr char kMouseOff[] = "\033[?1006l\033[?1002l\033[?1000l";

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
wchar_t winHighSurrogate = 0;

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
    const bool arrow = vk == VK_UP || vk == VK_DOWN || vk == VK_RIGHT || vk == VK_LEFT || vk == VK_HOME || vk == VK_END;
    if (shift && arrow) {
        const char last = vk == VK_UP ? 'A' : vk == VK_DOWN ? 'B' : vk == VK_RIGHT ? 'C' : vk == VK_LEFT ? 'D' : vk == VK_HOME ? 'H' : 'F';
        seq = std::string("\033[1;2") + last;
    }
    else if (vk == VK_APPS) seq = "\033[29~";
    else if (vk == VK_F10 && shift) seq = "\033[21;2~";
    else if (vk == VK_UP) seq = "\033[A";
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
    else if (vk == VK_F9) seq = "\033[20~";
    else if (vk == VK_F10) seq = "\033[21~";

    if (!seq.empty()) {
        for (int i = 0; i < reps; ++i) enqueueWinText(seq);
        return;
    }
    if (ctrl && !alt && vk >= 'A' && vk <= 'Z') {
        const unsigned char ctrlByte = static_cast<unsigned char>(vk - 'A' + 1);
        for (int i = 0; i < reps; ++i) winInputQueue.push_back(ctrlByte);
        return;
    }
    const wchar_t unit = key.uChar.UnicodeChar;
    if (unit == 0) return;
    char32_t value = static_cast<char32_t>(unit);
    if (unit >= 0xD800 && unit <= 0xDBFF) {  // the first half of a character beyond U+FFFF
        winHighSurrogate = unit;
        return;
    }
    if (unit >= 0xDC00 && unit <= 0xDFFF) {
        if (winHighSurrogate == 0) return;
        value = 0x10000 + ((static_cast<char32_t>(winHighSurrogate) - 0xD800) << 10) + (value - 0xDC00);
    }
    winHighSurrogate = 0;
    std::string typed;
    glia::util::appendUtf8(typed, value);
    for (int i = 0; i < reps; ++i) enqueueWinText(typed);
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
            if (!ReadConsoleInputW(inH, &rec, 1, &readCount) || readCount == 0) break;
            --count;
            if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) return false;
            // An Alt code's character comes when Alt is released.
            if (rec.EventType == KEY_EVENT &&
                (rec.Event.KeyEvent.bKeyDown ||
                 (rec.Event.KeyEvent.wVirtualKeyCode == VK_MENU && rec.Event.KeyEvent.uChar.UnicodeChar != 0))) {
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
                    // The same reports as a terminal's: a press, moves while it is down, and a release.
                    const bool wasDown = (winPrevButtons & FROM_LEFT_1ST_BUTTON_PRESSED) != 0;
                    const bool isDown = (mouse.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED) != 0;
                    const bool rightWasDown = (winPrevButtons & RIGHTMOST_BUTTON_PRESSED) != 0;
                    const bool rightIsDown = (mouse.dwButtonState & RIGHTMOST_BUTTON_PRESSED) != 0;
                    const std::string at = std::to_string(col) + ";" + std::to_string(row);
                    if (!wasDown && isDown) enqueueWinText("\033[<0;" + at + "M");
                    else if (wasDown && isDown && mouse.dwEventFlags == MOUSE_MOVED) enqueueWinText("\033[<32;" + at + "M");
                    else if (wasDown && !isDown) enqueueWinText("\033[<0;" + at + "m");
                    if (rightWasDown && !rightIsDown) enqueueWinText("\033[<2;" + at + "m");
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

UINT codePageBefore = 0;  // the screen's, which lasts through the commands it runs
bool alternateScreen = false;

// A sequence for the console, which takes it while it processes them.
void writeSequence(const char* sequence) {
    HANDLE outH = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (outH == INVALID_HANDLE_VALUE || !outH || !GetConsoleMode(outH, &mode)) return;
    SetConsoleMode(outH, mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    DWORD written = 0;
    WriteConsoleA(outH, sequence, static_cast<DWORD>(std::strlen(sequence)), &written, nullptr);
    SetConsoleMode(outH, mode);
}

// The dashboard is drawn on the alternate screen, which has no scrollback. On the main one, Windows
// Terminal and the console keep the mouse wheel to scroll their own history, and a long dialog
// can't be scrolled with it.
void useUtf8() {
    if (codePageBefore == 0) codePageBefore = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
    if (!alternateScreen) writeSequence("\033[?1049h");
    alternateScreen = true;
}

void restoreCodePage() {
    if (alternateScreen) writeSequence("\033[?1049l");
    alternateScreen = false;
    if (codePageBefore != 0) SetConsoleOutputCP(codePageBefore);
    codePageBefore = 0;
}

// Bytes written to a console can be split inside a character, so it gets UTF-16.
void writeTerminal(const std::string& text) {
    std::cout << std::flush;
    HANDLE outH = GetStdHandle(STD_OUTPUT_HANDLE);
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    DWORD mode = 0;
    if (length <= 0 || !GetConsoleMode(outH, &mode)) {
        std::cout << text << std::flush;
        return;
    }
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &wide[0], length);
    for (size_t at = 0; at < wide.size();) {
        size_t count = std::min<size_t>(8000, wide.size() - at);
        if (at + count < wide.size() && wide[at + count - 1] >= 0xD800 && wide[at + count - 1] <= 0xDBFF) --count;
        DWORD written = 0;
        if (!WriteConsoleW(outH, wide.data() + at, static_cast<DWORD>(count), &written, nullptr) || written == 0) return;
        at += written;
    }
}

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
    restoreCodePage();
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

void useUtf8() {
    // The locale already says what the terminal shows.
}

void restoreCodePage() {
    // Nothing was changed.
}

void writeTerminal(const std::string& text) {
    std::cout << text << std::flush;
}

termios savedTerminal;

void restoreTerminal() {
    const auto written = ::write(STDOUT_FILENO, kMouseOff, sizeof(kMouseOff) - 1);
    static_cast<void>(written);
    tcsetattr(STDIN_FILENO, TCSANOW, &savedTerminal);
}

void restoreAndDie(int signal) {
    restoreTerminal();
    restoreCodePage();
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
    Save, Undo, Redo, Menu, Browse, ShowAll,
    Press, Motion, RightClick, Context,  // the left button goes down, moves while down; the right is let go; Shift+F10
    SelectLeft, SelectRight, SelectUp, SelectDown, SelectHome, SelectEnd
};

struct Event {
    Key key = Key::Other;
    std::string text;  // one character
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
        else if (button == 0 && last == 'M') event.key = Key::Press;
        else if (button == 32 && last == 'M') event.key = Key::Motion;
        else if (button == 2 && last == 'm') event.key = Key::RightClick;
        else if (button == 64) event.key = Key::WheelUp;
        else if (button == 65) event.key = Key::WheelDown;
    }
    else if (sequence == "1;2A") event.key = Key::SelectUp;
    else if (sequence == "1;2B") event.key = Key::SelectDown;
    else if (sequence == "1;2C") event.key = Key::SelectRight;
    else if (sequence == "1;2D") event.key = Key::SelectLeft;
    else if (sequence == "1;2H") event.key = Key::SelectHome;
    else if (sequence == "1;2F") event.key = Key::SelectEnd;
    else if (sequence == "29~" || sequence == "21;2~") event.key = Key::Context;  // the Menu key, and Shift+F10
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
    else if (sequence == "20~" || sequence == "21~") event.key = Key::Menu;  // F9 and F10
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
    else if (byte == 15) event.key = Key::Browse;   // Ctrl+O
    else if (byte == 19) event.key = Key::Save;
    else if (byte == 20) event.key = Key::ShowAll;  // Ctrl+T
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
        event.text = std::string(1, static_cast<char>(byte));
        size_t size = byte >= 0xF0 ? 4 : byte >= 0xE0 ? 3 : byte >= 0xC0 ? 2 : 1;
        while (event.text.size() < size) {
            const int next = readByte(50);
            if (next < 0) break;
            if ((next & 0xC0) != 0x80) {
                heldByte = next;
                break;
            }
            event.text += static_cast<char>(next);
        }
    }
    return event;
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

// The given columns of plain text. Half of a wide character is a space.
std::string slice(const std::string& text, int from, int count) {
    std::string out;
    int column = 0;
    const int end = from + count;
    for (size_t at = 0; at < text.size();) {
        const auto point = glia::util::codePointAt(text, at);
        const int after = column + point.width;
        if (column >= from && after <= end && (point.width > 0 ? column < end : column > from)) {
            out += text.substr(at, point.size);
        } else if (after > from && column < end) {
            out += std::string(static_cast<size_t>(std::min(after, end) - std::max(column, from)), ' ');
        }
        column = after;
        at += point.size;
    }
    return out;
}

// The end of the text that fits in the columns, so the cursor stays in view.
std::string tail(const std::string& text, int columns) {
    int width = glia::util::textWidth(text);
    size_t start = 0;
    while (start < text.size() && width > std::max(1, columns)) {
        const size_t next = glia::util::nextCluster(text, start);
        width -= glia::util::textWidth(text.substr(start, next - start));
        start = next;
    }
    return text.substr(start);
}

// Ends the program the way Ctrl-C normally does. If that is ignored, input ends instead.
void interrupt() {
    restoreTerminal();
    std::cout << "\033[0m\033[2J\033[H\033[?25h" << std::flush;
    restoreCodePage();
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

// drag:FROM_OFFSET:TO_OFFSET:COLUMNS:ROWS:LENGTH:FROMTO, where LENGTH is that of FROM, so that
// the inputs can hold anything.
std::string dragInput(const DragInput& drag) {
    const std::string text = kDragPrefix + std::to_string(drag.fromOffset) + ":" + std::to_string(drag.toOffset) + ":" +
                             std::to_string(drag.columns) + ":" + std::to_string(drag.rows) + ":" +
                             std::to_string(drag.from.size()) + ":" + drag.from + drag.to;
    return text;
}

namespace {
// Reads the numbers before the text, which are separated by colons.
bool readNumbers(const std::string& text, size_t count, std::vector<long long>& numbers, size_t& rest) {
    size_t at = 0;
    numbers.clear();
    while (numbers.size() < count) {
        const size_t colon = text.find(':', at);
        if (colon == std::string::npos || colon == at || colon - at > 9) return false;
        const std::string digits = text.substr(at, colon - at);
        const size_t first = digits[0] == '-' ? 1 : 0;
        if (first == digits.size() || digits.find_first_not_of("0123456789", first) != std::string::npos) return false;
        numbers.push_back(std::stoll(digits));
        at = colon + 1;
    }
    rest = at;
    return true;
}
}

std::optional<DragInput> parseDrag(const std::string& input) {
    if (!glia::util::startsWith(input, kDragPrefix)) return std::nullopt;
    const std::string text = input.substr(kDragPrefix.size());
    std::vector<long long> numbers;
    size_t rest = 0;
    const bool read = readNumbers(text, 5, numbers, rest) && numbers[4] >= 0 && rest + static_cast<size_t>(numbers[4]) <= text.size();
    if (!read) return std::nullopt;
    DragInput drag;
    drag.fromOffset = static_cast<int>(numbers[0]);
    drag.toOffset = static_cast<int>(numbers[1]);
    drag.columns = static_cast<int>(numbers[2]);
    drag.rows = static_cast<int>(numbers[3]);
    drag.from = text.substr(rest, static_cast<size_t>(numbers[4]));
    drag.to = text.substr(rest + static_cast<size_t>(numbers[4]));
    return drag;
}

std::string contextInput(const ContextInput& context) {
    const std::string text = kContextPrefix + std::to_string(context.offset) + ":" + context.input;
    return text;
}

std::optional<ContextInput> parseContext(const std::string& input) {
    if (!glia::util::startsWith(input, kContextPrefix)) return std::nullopt;
    const std::string text = input.substr(kContextPrefix.size());
    std::vector<long long> numbers;
    size_t rest = 0;
    if (!readNumbers(text, 1, numbers, rest)) return std::nullopt;
    ContextInput context{text.substr(rest), static_cast<int>(numbers[0])};
    return context;
}

int displayWidth(const std::string& text) {
    const std::string plain = withoutLinks(text);
    if (plain.find('\033') == std::string::npos) return glia::util::textWidth(plain);
    return glia::util::textWidth(withoutColors(plain));
}

std::string browseButton(const Style& style, const std::string& field, int columns) {
    const std::string label = " " + tr("Browse") + " ";
    if (displayWidth(label) > columns) return "";
    return link(kBrowsePrefix + field, tr("Pick a file in the file browser. Ctrl+O opens it too."), style.paint(&Theme::button, label));
}

Screen::Screen() : interactive(findTerminal()) {
    if (interactive) useUtf8();
}

Screen::~Screen() {
    if (!interactive) return;
    std::cout << std::flush;
    restoreCodePage();
}

std::vector<std::string> wrapText(const std::string& text, int width) {
    std::vector<std::string> rows(1);
    int used = 0;
    for (size_t at = 0; at < text.size();) {
        if (text[at] == kCursor) {
            rows.back() += text[at++];
            continue;
        }
        const size_t next = glia::util::nextCluster(text, at);
        const std::string character = text.substr(at, next - at);
        const int columns = glia::util::textWidth(character);
        if (used > 0 && columns > 0 && used + columns > width) {
            rows.emplace_back();
            used = 0;
        }
        rows.back() += character;
        used += columns;
        at = next;
    }
    return rows;
}

std::vector<std::string> wrapWords(const std::string& text, int width) {
    width = std::max(1, width);
    struct Piece {
        std::string text;
        bool spaced;
    };
    // A word, or a character of a script that breaks anywhere.
    std::vector<Piece> pieces;
    std::string piece;
    bool spaced = false;
    auto end = [&] {
        if (piece.empty()) return;
        pieces.push_back({piece, spaced});
        piece.clear();
        spaced = false;
    };
    for (size_t at = 0; at < text.size();) {
        if (std::isspace(static_cast<unsigned char>(text[at]))) {
            end();
            spaced = true;
            ++at;
            continue;
        }
        const auto point = glia::util::codePointAt(text, at);
        const size_t next = glia::util::nextCluster(text, at);
        const std::string character = text.substr(at, next - at);
        if (glia::util::staysWithPrevious(point.value)) {
            if (piece.empty() && !spaced && !pieces.empty()) pieces.back().text += character;
            else piece += character;
        } else if (glia::util::breaksAnywhere(point.value)) {
            end();
            piece = character;
            end();
        } else {
            piece += character;
        }
        at = next;
    }
    end();

    std::vector<std::string> rows(1);
    int used = 0;
    for (const auto& word : pieces) {
        bool gap = word.spaced;
        for (const auto& part : wrapText(word.text, width)) {
            const int columns = glia::util::textWidth(part);
            const bool space = gap && used > 0;
            gap = false;
            if (used > 0 && used + (space ? 1 : 0) + columns > width) {
                rows.emplace_back();
                used = 0;
            }
            if (space && used > 0) {
                rows.back() += ' ';
                ++used;
            }
            rows.back() += part;
            used += columns;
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
    if (width < 3) return slice(text, 0, std::max(0, width));
    const int room = width - 2;
    const size_t end = glia::util::byteAtColumn(text, room);
    return text.substr(0, end) + "..";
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

void Screen::setDense(bool dense) {
    m_dense = dense;
}

int Screen::columns() const {
    const int available = terminalSize().columns - 2 * kMargin;
    return std::max(20, available);
}

int Screen::pageRows() const {
    const Size size = terminalSize();
    return pageRowsFor(size);
}

int Screen::terminalRows() const {
    const Size size = terminalSize();
    return size.rows;
}

int Screen::terminalColumns() const {
    const Size size = terminalSize();
    return size.columns;
}

Panel Screen::arrange(bool hasSide, const std::function<Panel(const PanelSpace&)>& write) const {
    const int width = columns();
    const int height = pageRows();
    PanelSpace space;
    const int frame = m_dense ? 1 : 2;  // the title, and the shadow
    space.rows = std::max(1, height - frame);
    if (hasSide && width >= kWideEnoughForSide) {
        const int sideWidth = std::max(kNarrowestSide, std::min(kWidestSide, width * 32 / 100));
        space.split = true;
        space.side = sideWidth - 4;
        space.text = width - sideWidth - 1 - 4;
        Panel panel = write(space);
        panel.sideWidth = sideWidth;
        if (panel.side.empty()) {
            space.split = false;
        } else {
            int least = 0;
            for (const auto& section : panel.side) {
                const int count = static_cast<int>(section.lines.size());
                least += frame + (section.shrinks ? std::min(count, kLeastShrunk) : count);
            }
            if (least <= height) return panel;
        }
    }
    space.split = false;
    space.text = space.side = width - 4;
    Panel panel = write(space);
    panel.stacked = true;
    panel.sideWidth = 0;
    for (const auto& section : panel.side) {
        if (!panel.lines.empty()) panel.lines.emplace_back();
        panel.lines.push_back("\033[" + m_theme.header + "m" + fitText(section.title, space.text) + "\033[0m");
        panel.lines.insert(panel.lines.end(), section.lines.begin(), section.lines.end());
    }
    panel.side.clear();
    return panel;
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

// Whether the event is a press of the menu's key, or a click on its button.
bool Screen::asksForMenu(int key, int row, int column) {
    if (m_frame.nav.empty() || m_frame.popup) return false;
    m_menuGroup = -1;
    if (key == static_cast<int>(Key::Menu)) return true;
    if (key != static_cast<int>(Key::Click)) return false;
    const Hit* hit = hitAt(row, column);
    if (!hit || !glia::util::startsWith(hit->input, kMenuLink)) return false;
    m_menuGroup = std::atoi(hit->input.c_str() + kMenuLink.size());
    return true;
}

const std::optional<DragInput>& Screen::dragging() const {
    const std::optional<DragInput>& drag = m_dragging;
    return drag;
}

bool Screen::listed(const std::vector<std::string>& starts, const std::string& input) {
    for (const auto& start : starts) {
        if (start != "*" && !start.empty() && glia::util::startsWith(input, start)) return true;
    }
    return false;
}

void Screen::pressAt(int row, int column) {
    m_press.reset();
    m_dragging.reset();
    if (m_menu.isOpen() || m_frame.popup || m_modal != Modal::None) return;
    const Hit* hit = hitAt(row, column);
    if (hit && listed(m_frame.draggable, hit->input)) m_press = Press{row, column, hit->input, std::max(0, column - hit->first)};
}

DragInput Screen::dragTo(const Press& press, int row, int column) const {
    DragInput drag;
    drag.from = press.input;
    drag.fromOffset = press.offset;
    drag.columns = column - press.column;
    drag.rows = row - press.row;
    if (const Hit* hit = hitAt(row, column)) {
        drag.to = hit->input;
        drag.toOffset = std::max(0, column - hit->first);
    }
    return drag;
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
        } else {
            const auto point = glia::util::codePointAt(line, i);
            if (!glia::util::unsafeToShow(point.value)) {
                if (used + point.width > columns) break;
                if (point.value == '\t') out += ' ';
                else if (point.valid) out += line.substr(i, point.size);
                else glia::util::appendUtf8(out, point.value);
                used += point.width;
            }
            i += point.size;
            continue;
        }
        ++i;
    }
    close();
    return out + std::string(std::max(0, columns - used), ' ');
}

void Screen::remember(const std::vector<Hit>& found, Group group, bool pinned) {
    const bool scrolls = !pinned && (group == Group::Page || group == Group::PopupBody);
    std::set<std::string> known;
    for (const auto& item : m_items) known.insert(item.input);
    for (const auto& hit : found) {
        if (known.insert(hit.input).second) m_items.push_back({hit.input, hit.help, scrolls ? hit.row : -1, group});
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
    const std::string title = fitText(popup.title, width - 6);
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
    box.push_back(border + corner + across(1) + " " + color(m_theme.header) + title + border + " " +
                  across(std::max(0, width - displayWidth(title) - 5)) + corner);
    box.push_back(blank);
    for (int i = m_popupScroll; i < m_popupScroll + m_bodyHeight; ++i) {
        box.push_back(side + "  " + (i < count ? body[i] : std::string(inner, ' ')) + surface + "  " + side);
    }
    box.push_back(blank);
    std::vector<Hit> buttonHits;
    const std::string indent(std::max(0, inner - displayWidth(buttons)), ' ');
    box.push_back(side + "  " + layoutLine(indent + buttons, inner, 0, buttonHits, m_theme.surface) + surface + "  " + side);
    remember(buttonHits, Group::PopupButtons);
    const std::string position = count > m_bodyHeight
        ? " " + tr("{0}-{1} of {2}", {std::to_string(m_popupScroll + 1), std::to_string(m_popupScroll + m_bodyHeight),
                                     std::to_string(count)}) + ", " + tr("PgUp/PgDn scroll") + " "
        : "";
    box.push_back(border + corner + across(std::max(0, width - 3 - displayWidth(position))) + surface + position + border + across(1) + corner);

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

// Draws what scrolls of a page that isn't a panel.
void Screen::drawBody(std::vector<std::string>& rows, int columns, int height) {
    const bool lines = hasLines();
    const int topRows = static_cast<int>(rows.size());
    const int bodyColumns = std::max(1, std::min(this->columns(), columns - kMargin));
    std::vector<Hit> none;
    const std::string empty = layoutLine("", columns, 0, none, m_theme.base);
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
    m_bodyHeight = height;
    visibleRows = height;
    if (m_editing && !m_frame.popup && m_cursorRow >= 0) {
        m_scroll = std::max(m_cursorRow - height + 1, std::min(m_scroll, m_cursorRow));
    }
    m_scroll = std::max(0, std::min(m_scroll, bodyRows - height));
    for (int i = m_scroll; i < std::min(bodyRows, m_scroll + height); ++i) layOut(static_cast<size_t>(i));
    if (m_cursorRow >= 0) {
        m_cursorRow += topRows - m_scroll;
        m_cursorColumn += kMargin;
    }
    const bool overflows = bodyRows > height;
    const int thumb = overflows ? std::max(1, height * height / bodyRows) : 0;
    const int thumbStart = overflows ? m_scroll * (height - thumb) / (bodyRows - height) : 0;
    const std::string base = color("0;" + m_theme.base);
    for (int i = 0; i < height; ++i) {
        const int line = m_scroll + i;
        const bool onThumb = i >= thumbStart && i < thumbStart + thumb;
        const std::string row = base + "  " + (line < bodyRows ? body[line] : std::string(bodyColumns, ' ')) + base + " " +
                                color(m_theme.border) + (onThumb ? (lines ? "\u2590" : "#") : " ");
        rows.push_back(line < bodyRows || overflows ? row : empty);
    }
    for (const Hit& hit : bodyHits) {
        if (hit.row < m_scroll || hit.row >= m_scroll + height) continue;
        m_hits.push_back({hit.row + topRows - m_scroll, hit.first + kMargin, hit.last + kMargin, hit.input, hit.help});
    }
}

// Draws a panel over the whole height, and returns how many lines scroll in it.
int Screen::drawPanel(std::vector<std::string>& rows, int columns, int height) {
    const Panel& panel = *m_frame.panel;
    const Style look = style();
    const int topRows = static_cast<int>(rows.size());
    const int width = std::max(12, columns - 2 * kMargin);
    const bool split = panel.sideWidth > 0 && !panel.side.empty() && width - panel.sideWidth - 1 >= 12;
    const int mainWidth = split ? width - panel.sideWidth - 1 : width;
    const int textWidth = mainWidth - 4;
    const int frame = m_dense ? 1 : 2;
    const int inside = std::max(1, height - frame);

    // What is pinned scrolls with the rest where it would leave too little room for it.
    const int pinCount = static_cast<int>(panel.pinned.size());
    const bool pins = pinCount > 0 && inside - pinCount >= 3;
    std::vector<std::string> body;
    if (!pins) body = panel.pinned;
    body.insert(body.end(), panel.lines.begin(), panel.lines.end());
    const int top = pins ? pinCount : 0;
    const int visible = inside - top;
    const int count = static_cast<int>(body.size());
    m_bodyHeight = visible;
    visibleRows = visible;

    std::vector<Hit> pinHits;
    std::vector<std::string> shown;
    for (int i = 0; i < top; ++i) shown.push_back(layoutLine(panel.pinned[i], textWidth, i, pinHits, m_theme.surface));
    const int pinCursor = m_cursorRow;
    const int pinColumn = m_cursorColumn;
    m_cursorRow = -1;

    std::vector<Hit> bodyHits;
    std::vector<bool> laidOut(body.size(), false);
    auto layOut = [&](size_t i) {
        if (laidOut[i]) return;
        body[i] = layoutLine(body[i], textWidth, static_cast<int>(i), bodyHits, m_theme.surface);
        laidOut[i] = true;
    };
    for (size_t i = 0; i < body.size(); ++i) {
        if (body[i].find(kOpen) != std::string::npos || body[i].find(kCursor) != std::string::npos) layOut(i);
    }
    if (m_editing && !m_frame.popup && m_cursorRow >= 0) {
        m_scroll = std::max(m_cursorRow - visible + 1, std::min(m_scroll, m_cursorRow));
    }
    m_scroll = std::max(0, std::min(m_scroll, count - visible));
    for (int i = m_scroll; i < std::min(count, m_scroll + visible); ++i) {
        layOut(static_cast<size_t>(i));
        shown.push_back(body[i]);
    }
    if (pinCursor >= 0) {
        m_cursorRow = pinCursor + topRows + 1;
        m_cursorColumn = pinColumn + kMargin + 2;
    } else if (m_cursorRow >= 0) {
        m_cursorRow += topRows + 1 + top - m_scroll;
        m_cursorColumn += kMargin + 2;
    }

    std::vector<std::string> page = card(look, fitText(panel.title, mainWidth - 6), shown, mainWidth, static_cast<size_t>(inside));
    if (m_dense) page.pop_back();
    if (count > visible) {  // the thumb takes the place of the panel's edge
        const std::string edge = look.lines ? "\u2592" : ":";
        const int thumb = std::max(1, visible * visible / count);
        const int start = m_scroll * (visible - thumb) / (count - visible);
        for (int i = start; i < start + thumb; ++i) {
            std::string& row = page[static_cast<size_t>(1 + top + i)];
            const size_t at = row.rfind(edge);
            if (at != std::string::npos) row.replace(at, edge.size(), color(m_theme.header) + (look.lines ? "\u2590" : "#"));
        }
    }

    std::vector<Hit> sideHits;
    if (split) {
        std::vector<int> room;
        int spare = height;
        for (const auto& section : panel.side) {
            room.push_back(static_cast<int>(section.lines.size()));
            spare -= room.back() + frame;
        }
        for (size_t i = room.size(); i-- > 0 && spare < 0;) {
            if (!panel.side[i].shrinks) continue;
            const int cut = std::min(-spare, std::max(0, room[i] - kLeastShrunk));
            room[i] -= cut;
            spare += cut;
        }
        if (spare > 0) room.back() += spare;  // the last one reaches the bottom

        const int sideText = panel.sideWidth - 4;
        std::vector<std::string> side;
        for (size_t i = 0; i < room.size(); ++i) {
            const auto& section = panel.side[i];
            std::vector<std::string> kept;
            const int total = static_cast<int>(section.lines.size());
            const int row = static_cast<int>(side.size()) + 1;
            for (int at = 0; at < std::min(total, room[i]); ++at) {
                std::string line = section.lines[at];
                if (total > room[i] && at + 1 == room[i]) {
                    line = color(m_theme.dim) + tr("+{0} more", {std::to_string(total - at)}) + "\033[0m";
                }
                kept.push_back(layoutLine(line, sideText, row + at, sideHits, m_theme.surface));
            }
            const auto box = card(look, fitText(section.title, panel.sideWidth - 6), kept, panel.sideWidth,
                                  static_cast<size_t>(room[i]));
            side.insert(side.end(), box.begin(), m_dense ? box.end() - 1 : box.end());
        }
        page = beside(page, mainWidth, side);
    }

    std::vector<Hit> none;
    const std::string margin(kMargin, ' ');
    for (int i = 0; i < height; ++i) {
        rows.push_back(layoutLine(i < static_cast<int>(page.size()) ? margin + page[i] : "", columns, 0, none, m_theme.base));
    }

    if (panel.byColumn) {
        std::stable_sort(bodyHits.begin(), bodyHits.end(), [](const Hit& a, const Hit& b) {
            const bool before = a.first != b.first ? a.first < b.first : a.row < b.row;
            return before;
        });
    }
    remember(pinHits, Group::Page, true);
    remember(bodyHits, Group::Page);
    remember(sideHits, Group::Page, true);

    for (const Hit& hit : pinHits) {
        m_hits.push_back({hit.row + topRows + 1, hit.first + kMargin + 2, hit.last + kMargin + 2, hit.input, hit.help});
    }
    for (const Hit& hit : bodyHits) {
        if (hit.row < m_scroll || hit.row >= m_scroll + visible) continue;
        m_hits.push_back({hit.row - m_scroll + topRows + 1 + top, hit.first + kMargin + 2, hit.last + kMargin + 2,
                          hit.input, hit.help});
    }
    const int sideLeft = kMargin + mainWidth + 1 + 2;
    for (const Hit& hit : sideHits) {
        if (hit.row < height) m_hits.push_back({hit.row + topRows, hit.first + sideLeft, hit.last + sideLeft, hit.input, hit.help});
    }
    return count;
}

// The titles, and on the right what a macro is doing, or the application's name.
std::string Screen::menuBar(int columns) {
    const bool lines = hasLines();
    const auto titles = MainMenu::titlesOf(m_frame.nav);
    const int count = static_cast<int>(titles.size());

    std::string note;
    if (m_macro && m_macro->recording()) {
        note = " " + std::string(lines ? "\u25cf" : "*") + " " + tr("REC {0}", {std::to_string(m_macro->recordedSteps())}) + " ";
    } else if (m_macro && m_macro->playing()) {
        note = " " + std::string(lines ? "\u25b6" : ">") + " " +
               tr("PLAY {0}/{1}", {std::to_string(m_macro->position()), std::to_string(m_macro->steps().size())}) + " ";
    }
    const int noteWidth = displayWidth(note);

    std::vector<int> widths;
    int total = 1;
    for (const auto& title : titles) {
        widths.push_back(displayWidth(title.text) + 2);
        total += widths.back() + 1;
    }
    int focusGroup = 0;
    for (int i = 0; i < count; ++i) {
        if (titles[i].active) focusGroup = i;
    }
    if (m_menu.isOpen()) focusGroup = m_menu.group();

    const int room = std::max(8, columns - noteWidth);
    int first = 0;
    int last = count;
    if (total > room) {
        // As many as fit between the arrows, with the one that matters among them.
        const auto endFrom = [&](int from) {
            int used = 5;
            int end = from;
            while (end < count && (end == from || used + widths[end] + 1 <= room)) used += widths[end++] + 1;
            return end;
        };
        first = std::max(0, std::min(m_barFirst, focusGroup));
        while (first < focusGroup && endFrom(first) <= focusGroup) ++first;
        while (first > 0 && endFrom(first - 1) == count) --first;
        last = endFrom(first);
    }
    m_barFirst = first;

    std::string bar = " ";
    if (total > room) {
        const std::string arrow = lines ? "\u2039" : "<";
        bar += first > 0 ? link(kMenuLink + std::to_string(first - 1), "", color(m_theme.header) + arrow + " \033[0m") : "  ";
    }
    for (int i = first; i < last; ++i) {
        const bool open = m_menu.isOpen() && m_menu.group() == i;
        if (open) m_menuLeft = displayWidth(bar);
        const std::string paint = open ? m_theme.highlight : titles[i].active && !m_menu.isOpen() ? m_theme.navActive : "";
        const std::string label = " " + titles[i].text + " ";
        bar += link(kMenuLink + std::to_string(i), "", paint.empty() ? label : color(paint) + label + "\033[0m") + " ";
    }
    if (last < count) {
        bar += link(kMenuLink + std::to_string(last), "", color(m_theme.header) + (lines ? "\u203a" : ">") + " \033[0m");
    }

    int left = columns - displayWidth(bar) - noteWidth;
    const int place = displayWidth(m_frame.location);
    if (place > 0 && place + 2 <= left) {
        const std::string mark = place + 4 <= left ? std::string(" ") + (lines ? "\u203a" : ">") + " " : " ";
        bar += mark + color(m_theme.header) + m_frame.location + "\033[0m";
        left -= place + displayWidth(mark);
    }
    const std::string name = m_frame.title.empty() ? "" : (lines ? "\u25c6 " : "") + m_frame.title + " ";
    const int nameWidth = displayWidth(name);
    const bool named = note.empty() && nameWidth > 0 && left >= nameWidth + 2;
    bar += std::string(static_cast<size_t>(std::max(0, left - (named ? nameWidth : 0))), ' ');
    if (named) bar += color(m_theme.dim) + name;
    if (!note.empty()) bar += color(m_theme.error) + note + "\033[0m";
    return bar;
}

// Drops the open menu down below its title, over the page, which is dimmed and can't be used
// meanwhile.
void Screen::drawMenu(std::vector<std::string>& rows, int columns, int height) {
    // Without a background of its own, as in monochrome, it needs an outline.
    const bool lines = hasLines() && m_theme.surface != "0";
    const auto box = m_menu.layout(columns, height);
    std::vector<Hit> titles;
    for (const Hit& hit : m_hits) {
        if (glia::util::startsWith(hit.input, kMenuLink)) titles.push_back(hit);
    }
    m_hits = titles;
    m_items.clear();
    m_cursorRow = -1;

    const int left = std::max(0, std::min(m_menuLeft, columns - box.width));
    const std::string surface = color("0;" + m_theme.surface);
    const std::string border = surface + color(m_theme.border);
    const std::string side = lines ? surface + " " : border + ":";
    const NavItem* chosen = m_menu.selected();
    const int inner = box.width - 2;
    const int labelWidth = std::max(1, inner - 7);

    auto edge = [&](const std::string& note) {
        const std::string run(static_cast<size_t>(std::max(0, inner - displayWidth(note))), lines ? ' ' : '-');
        const std::string corner = lines ? " " : "+";
        return border + corner + run + note + corner;
    };
    std::vector<std::string> menu;
    menu.push_back(edge(""));
    for (int row = box.first; row < box.first + box.height && row < static_cast<int>(box.items.size()); ++row) {
        const NavItem& item = *box.items[static_cast<size_t>(row)];
        const bool selected = chosen == &item;
        const std::string paint = selected ? color("0;" + m_theme.highlight)
                                  : item.active ? color("0;" + m_theme.navActive)
                                  : item.disabled ? surface + color(m_theme.dim) : surface;
        const std::string key = selected || item.active || item.disabled ? "" : color(m_theme.header);
        const std::string line = padText(" " + item.key + "  " + fitText(item.label, labelWidth), inner - 2);
        m_hits.push_back({1 + static_cast<int>(menu.size()), left + 1, left + inner, item.input, item.help});
        const size_t keyEnd = 1 + item.key.size();
        menu.push_back(side + surface + " " + paint + key + line.substr(0, keyEnd) + paint + line.substr(keyEnd) + surface + " " + side);
    }
    std::string note;
    if (box.more) note = lines ? " \u2191\u2193 " : " Up/Down ";
    menu.push_back(edge(note));

    const std::string dimmed = color("0;" + m_theme.base) + color(m_theme.dim);
    for (size_t i = 1; i < rows.size() && i <= static_cast<size_t>(height); ++i) {
        std::string under = withoutColors(rows[i]);
        for (size_t at = under.find("\u2592"); at != std::string::npos; at = under.find("\u2592", at)) under.replace(at, 3, " ");
        rows[i] = dimmed + under;
        if (i > menu.size()) continue;
        rows[i] = dimmed + slice(under, 0, left) + menu[i - 1] + dimmed +
                  slice(under, left + box.width, columns - left - box.width);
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

    std::string bar;
    if (m_frame.nav.empty()) {
        bar = " " + color(m_theme.header) + (m_frame.title.empty() ? "" : (lines ? "\u25c6 " : "") + m_frame.title);
    } else {
        m_menu.refresh(m_frame.nav);
        bar = menuBar(size.columns);
    }
    rows.push_back(layoutLine(bar, size.columns, 0, m_hits, m_theme.base));

    const int height = pageRowsFor(size);
    int count = 0;
    const bool panelled = m_frame.panel.has_value();
    if (panelled) count = drawPanel(rows, size.columns, height);
    else drawBody(rows, size.columns, height);
    if (!panelled) count = static_cast<int>(linesOf(m_frame.body).size());
    // A prompt can be left through the menu, but not through the page.
    if (m_modal == Modal::Field) {
        std::vector<Hit> kept;
        for (const auto& hit : m_hits) {
            if (glia::util::startsWith(hit.input, kMenuLink)) kept.push_back(hit);
        }
        m_hits = kept;
        m_items.clear();
    }

    const std::string position = count > m_bodyHeight
        ? "  " + tr("Lines {0}-{1} of {2}", {std::to_string(m_scroll + 1), std::to_string(std::min(count, m_scroll + m_bodyHeight)),
                                            std::to_string(count)}) + " "
        : "";
    const int summaryWidth = std::max(0, size.columns - displayWidth(position));
    rows.push_back(layoutLine(m_frame.summary, summaryWidth, 0, none, m_theme.bar) +
                   (position.empty() ? "" : layoutLine(position, std::min(size.columns, displayWidth(position)), 0, none, m_theme.bar)));
    const std::string shownPrompt = prompt.empty() ? "" : " " + trText(prompt) + ": ";
    const int promptWidth = displayWidth(shownPrompt);
    const std::string shownTyped = tail(typed, size.columns - promptWidth - 1);
    const bool waiting = typed.empty() && m_modal == Modal::None && !prompt.empty() && !m_menu.isOpen();
    std::string promptRow = color(m_theme.header) + shownPrompt + "\033[0m" + shownTyped +
                            (waiting ? color(m_theme.dim) + tr("type a key or a command") : "");
    if (m_modal == Modal::Field && !m_browsePrompt.empty() && !m_frame.popup && !m_menu.isOpen()) {
        const int used = displayWidth(promptRow);
        const std::string button = browseButton(style(), m_browsePrompt, size.columns - used - 2);
        if (!button.empty()) promptRow = padText(promptRow, size.columns - displayWidth(button) - 1) + button;
    }
    std::vector<Hit> promptHits;
    rows.push_back(layoutLine(promptRow, size.columns, 0, promptHits, m_theme.base));
    if (m_frame.popup) drawPopup(rows, size.columns);
    else if (m_menu.isOpen()) drawMenu(rows, size.columns, height);

    const Item* item = focused();
    std::string help = m_frame.help;
    if (m_menu.isOpen()) {
        const NavItem* chosen = m_menu.selected();
        help = chosen ? chosen->help + " " : "";
        if (!chosen || !chosen->disabled) help += tr("Enter opens, Esc closes.");
    } else if (m_editing || (m_modal == Modal::Field && !item)) {
        help = m_fieldHelp;
    } else if (item && !item->help.empty()) {
        help = item->help;
    }
    auto helpRows = wrapWords(tr("Help:") + " " + help, size.columns - 1);
    const size_t least = static_cast<size_t>(helpRowsFor(size));
    if (helpRows.size() > 2) helpRows.resize(2);
    if (helpRows.size() < least) helpRows.resize(least);
    // Help too long for its row takes the one of the page's shadow, so that the status stays.
    // Where the last row of the page has content, it takes the status bar's.
    if (helpRows.size() > least && rows.size() > 3) {
        // A pop-up's last row can be in the page's last one.
        const bool shadow = !m_frame.popup && (panelled ? !m_dense : count <= height);
        rows.erase(rows.end() - (shadow ? 3 : 2));
    }
    if (!m_menu.isOpen() && !m_frame.popup) {
        for (Hit hit : promptHits) {
            hit.row = static_cast<int>(rows.size()) - 1;
            m_hits.push_back(hit);
        }
    }
    for (const auto& row : helpRows) rows.push_back(layoutLine(color(m_theme.help) + " " + row, size.columns, 0, none, m_theme.base));

    std::string out = "\033[?25l\033[H";
    const int total = std::min(static_cast<int>(rows.size()), size.rows);
#ifdef _WIN32
    const char* rowBreak = "\r\n";
#else
    const char* rowBreak = "\n";
#endif
    for (int i = 0; i < total; ++i) out += rows[i] + (i + 1 < total ? rowBreak : "");
    int cursorRow = std::max(1, total - static_cast<int>(helpRows.size()));
    int cursorColumn = std::min(size.columns, promptWidth + displayWidth(shownTyped) + 1);
    if (m_editing && m_cursorRow >= 0) {
        cursorRow = m_cursorRow + 1;
        cursorColumn = m_cursorColumn + 1;
    }
    out += "\033[0m\033[" + std::to_string(cursorRow) + ";" + std::to_string(cursorColumn) + "H";
    // Typing on a highlighted field goes there, so don't point at the prompt.
    if (!m_menu.isOpen() && (m_editing || (!m_frame.popup && (!onField() || !typed.empty())))) out += "\033[?25h";
    writeTerminal(out);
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
    m_press.reset();
    m_dragging.reset();
    m_menu.close();
    if (m_menuPending && !m_frame.popup) m_menu.open(m_frame.nav, m_menuGroup);
    m_menuPending = false;
    m_menuGroup = -1;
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
        const bool mouse = event.key == Key::Press || event.key == Key::Motion || event.key == Key::Click;
        if (!mouse) {
            m_press.reset();
            m_dragging.reset();
        }
        if (event.key == Key::Press) {
            pressAt(event.row, event.column);
            continue;
        }
        if (event.key == Key::Motion) {
            if (!m_press) continue;
            m_dragging = dragTo(*m_press, event.row, event.column);
            if (resized) resized();  // so that the page can show where it would go
            if (!moreToRead()) draw(prompt, typed);
            continue;
        }
        if (event.key == Key::Click && m_press) {
            const Press press = *m_press;
            m_press.reset();
            m_dragging.reset();
            if (event.row != press.row || event.column != press.column) {
                // The highlight stays where it was, so that it isn't taken for what was dragged over.
                selection = Selection::Clicked;
                clickedOffset = press.offset;
                return dragInput(dragTo(press, event.row, event.column));
            }
        }
        if ((event.key == Key::RightClick || event.key == Key::Context) && !m_menu.isOpen() && !m_frame.popup &&
            m_modal == Modal::None && !m_frame.contextual.empty()) {
            ContextInput context;
            if (event.key == Key::RightClick) {
                const Hit* hit = hitAt(event.row, event.column);
                if (hit && listed(m_frame.contextual, hit->input)) context = {hit->input, std::max(0, event.column - hit->first)};
            } else if (focused() && listed(m_frame.contextual, focus)) {
                context.input = focus;
            }
            const bool anywhere = std::find(m_frame.contextual.begin(), m_frame.contextual.end(), "*") != m_frame.contextual.end();
            if (context.input.empty() && !anywhere) continue;
            selection = Selection::Clicked;
            clickedOffset = context.offset;
            if (!context.input.empty()) focus = context.input;
            return contextInput(context);
        }
        if (m_menu.isOpen() && event.key != Key::End && event.key != Key::Interrupt) {
            const NavItem* picked = nullptr;
            bool close = event.key == Key::Escape || event.key == Key::Menu;
            switch (event.key) {
                case Key::Enter: picked = m_menu.selected(); break;
                case Key::Text: picked = m_menu.withKey(event.text); break;
                case Key::Up: case Key::BackTab: case Key::WheelUp: m_menu.step(-1); break;
                case Key::Down: case Key::Tab: case Key::WheelDown: m_menu.step(1); break;
                case Key::Left: m_menu.turn(-1); break;
                case Key::Right: m_menu.turn(1); break;
                case Key::Home: case Key::PageUp: m_menu.first(); break;
                case Key::EndOfLine: case Key::PageDown: m_menu.last(); break;
                case Key::Click: {
                    const Hit* hit = hitAt(event.row, event.column);
                    close = !hit;
                    if (hit && glia::util::startsWith(hit->input, kMenuLink)) {
                        const int group = std::atoi(hit->input.c_str() + kMenuLink.size());
                        close = group == m_menu.group();
                        if (!close) m_menu.select(group);
                        break;
                    }
                    for (const auto& item : m_menu.items()) {
                        if (hit && hit->input == item.input) picked = &item;
                    }
                    break;
                }
                default: break;
            }
            if (picked && !picked->disabled) {
                const std::string input = picked->input;
                m_menu.close();
                selection = Selection::Clicked;
                focus.clear();
                return input;
            }
            if (close) m_menu.close();
            draw(prompt, typed);
            continue;
        }
        if (!m_frame.popup && m_hooks.browse) {
            const Hit* hit = event.key == Key::Click ? hitAt(event.row, event.column) : nullptr;
            const bool asked = event.key == Key::Browse || (hit && glia::util::startsWith(hit->input, kBrowsePrefix));
            if (asked && m_modal == Modal::Field) {
                if (m_browsePrompt.empty()) continue;
                const auto picked = m_hooks.browse(m_browsePrompt, typed);
                if (!std::cin) return "";
                if (picked) {
                    selection = Selection::Entered;
                    return *picked;
                }
                draw(prompt, typed);
                continue;
            }
            if (event.key == Key::Browse && !m_frame.nav.empty()) {
                const auto& takesFile = m_frame.browsable;
                const bool onPath = std::find(takesFile.begin(), takesFile.end(), focus) != takesFile.end();
                selection = Selection::Entered;
                return onPath ? kBrowsePrefix + focus : "nav:B";
            }
        }
        const bool sideKey = (event.key == Key::Left || event.key == Key::Right) && !m_frame.popup && typed.empty();
        if (sideKey || asksForMenu(static_cast<int>(event.key), event.row, event.column)) {
            m_menu.open(m_frame.nav, m_menuGroup);
            m_menuGroup = -1;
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
                // Esc stops a macro, also in the dialogs it waits at.
                if (m_frame.popup && m_macro && m_macro->playing()) stopPlaying(mark("Playback stopped"));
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
            return event.text;
        }
        const bool popup = m_frame.popup.has_value();
        bool list = false;  // whether a dialog has anything to pick besides its buttons
        for (const auto& item : m_items) list = list || item.group == Group::PopupBody;
        const std::vector<Group> sideways = {Group::PopupButtons};
        const std::vector<Group> all = popup ? std::vector<Group>{Group::PopupBody, Group::PopupButtons} : std::vector<Group>{Group::Page};
        switch (event.key) {
            case Key::Text: typed += event.text; break;
            case Key::Backspace: typed.resize(glia::util::previousCluster(typed, typed.size())); break;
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
            // The ends of a dialog. A page keeps Home and End for what it does with them.
            case Key::Home:
                if (popup) scroll() = 0;
                break;
            case Key::EndOfLine:
                if (popup) scroll() = std::numeric_limits<int>::max() / 2;
                break;
            default: break;
        }
        if (!moreToRead()) draw(prompt, typed);  // pasted text is drawn once
    }
}

Screen::Edit Screen::edit(std::string text, const std::string& help,
                          const std::function<Frame(const std::string*, size_t)>& render, bool browsable) {
    Edit result;
    const auto raw = hold();
    using StepKind = MacroStep::Kind;
    const bool dialog = m_frame.popup.has_value();
    const std::string field = focus;
    if (selection == Selection::Text) text += m_typeAhead;
    m_typeAhead.clear();
    selection = Selection::Entered;
    size_t cursor = text.size();
    m_fieldHelp = browsable ? help + " " + tr("Ctrl+O browses.") : help;
    m_editing = true;
    // Returns whether a file was picked for the field.
    const auto pick = [&] {
        const auto picked = m_hooks.browse ? m_hooks.browse(field, text) : std::nullopt;
        focus = field;
        if (!picked) return false;
        text = *picked;
        cursor = text.size();
        result.accepted = result.advance = true;
        return true;
    };
    const bool browseFirst = browsable && m_browseFirst == field;
    m_browseFirst.clear();
    Size size = terminalSize();
    bool redraw = true;
    if (!dialog && m_macro && m_macro->playing()) {
        setFrame(render(&text, cursor));
        draw("", "");
        if (const MacroStep* step = nextStep(field, {StepKind::Field, StepKind::Escape})) {
            result.accepted = step->kind == StepKind::Field;
            result.advance = result.accepted && step->number == 1;
            result.text = result.accepted ? step->value : text;
            if (result.accepted) {
                setFrame(render(&result.text, result.text.size()));
                draw("", "");
            }
            m_editing = false;
            return result;
        }
        if (m_menuPending || !std::cin) {  // the macro was stopped for the menu
            m_editing = false;
            result.text = text;
            return result;
        }
    }
    if (browseFirst) {
        setFrame(render(&text, cursor));
        draw("", "");
        pick();
    }
    // Leaving the browser that was asked for first leaves the field as it was.
    for (bool done = browseFirst; !done;) {
        if (redraw && !moreToRead()) {
            setFrame(render(&text, cursor));
            draw("", "");
            redraw = false;
        }
        const Event event = nextEvent();
        const Size now = terminalSize();
        redraw = redraw || event.key != Key::Idle || now.rows != size.rows || now.columns != size.columns;
        size = now;
        if (asksForMenu(static_cast<int>(event.key), event.row, event.column)) {
            result.accepted = m_menuPending = true;
            break;
        }
        if (browsable) {
            const Hit* hit = event.key == Key::Click ? hitAt(event.row, event.column) : nullptr;
            if (event.key == Key::Browse || (hit && hit->input == kBrowsePrefix + field)) {
                if (pick() || !std::cin) break;
                continue;
            }
        }
        switch (event.key) {
            case Key::Text:
                text.insert(cursor, event.text);
                cursor += event.text.size();
                break;
            case Key::Left: cursor = glia::util::previousCluster(text, cursor); break;
            case Key::Right: cursor = glia::util::nextCluster(text, cursor); break;
            case Key::Home: cursor = 0; break;
            case Key::EndOfLine: cursor = text.size(); break;
            case Key::Delete: text.erase(cursor, glia::util::nextCluster(text, cursor) - cursor); break;
            case Key::EraseLine:
                text.clear();
                cursor = 0;
                break;
            case Key::Backspace: {
                const size_t start = glia::util::previousCluster(text, cursor);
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
                result.next = hit->input;
                selection = Selection::Clicked;
                if (glia::util::startsWith(result.next, kBrowsePrefix)) {
                    // The other field is edited by browsing, as when its Browse is selected from the page.
                    result.next.erase(0, kBrowsePrefix.size());
                    m_browseFirst = result.next;
                    selection = Selection::Entered;
                }
                focus = result.next;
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
    if (!dialog) {
        if (result.accepted) record({StepKind::Field, field, text, result.advance ? 1 : 0});
        else record({StepKind::Escape, field, "", -1});
        if (!result.next.empty()) record({StepKind::Input, m_place, result.next, -1});
    }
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
    using StepKind = MacroStep::Kind;
    const struct {
        const char* name;
        DocKeyKind kind;
    } named[] = {{"enter", DocKeyKind::Enter}, {"backspace", DocKeyKind::Backspace}, {"delete", DocKeyKind::Delete},
                 {"left", DocKeyKind::Left}, {"right", DocKeyKind::Right}, {"up", DocKeyKind::Up}, {"down", DocKeyKind::Down},
                 {"home", DocKeyKind::Home}, {"end", DocKeyKind::EndOfLine}, {"save", DocKeyKind::Save},
                 {"undo", DocKeyKind::Undo}, {"redo", DocKeyKind::Redo},
                 {"select-left", DocKeyKind::SelectLeft}, {"select-right", DocKeyKind::SelectRight},
                 {"select-up", DocKeyKind::SelectUp}, {"select-down", DocKeyKind::SelectDown},
                 {"select-home", DocKeyKind::SelectHome}, {"select-end", DocKeyKind::SelectEnd}};
    const auto leave = [&] {
        record({StepKind::Key, Macro::kDocument, "leave", 1});
    };
    for (bool done = false; !done;) {
        if (m_macro && m_macro->playing()) {
            setFrame(render());
            draw("", "");
            redraw = true;
            const MacroStep* step = nextStep(Macro::kDocument, {StepKind::Type, StepKind::Key, StepKind::Click});
            if (!std::cin || m_menuPending) break;
            if (!step) continue;
            if (onIdle) onIdle();
            DocKey key;
            if (step->kind == StepKind::Click) {
                key.kind = DocKeyKind::Click;
                key.clickedInput = step->value;
                key.clickedOffset = step->number;
                if (const auto drag = parseDrag(step->value)) {
                    key.kind = DocKeyKind::Drag;
                    key.drag = *drag;
                    key.clickedInput.clear();
                }
                if (!onKey(key)) done = true;
            } else if (step->kind == StepKind::Type) {
                const std::string typed = step->value;
                for (size_t at = 0; at < typed.size();) {
                    const size_t length = glia::util::codePointAt(typed, at).size;
                    key.text = typed.substr(at, length);
                    at += length;
                    if (!onKey(key)) done = true;
                    setFrame(render());
                    draw("", "");
                    if (!pauseForStep(kTypeMs)) break;
                }
            } else if (step->value == "leave") {
                done = true;
            } else {
                for (const auto& entry : named) {
                    if (step->value != entry.name) continue;
                    key.kind = entry.kind;
                    for (int i = 0; i < step->number && !done; ++i) done = !onKey(key);
                }
            }
            if (m_menuPending) done = true;
            continue;
        }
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
        if (asksForMenu(static_cast<int>(event.key), event.row, event.column)) {
            m_menuPending = true;
            leave();
            done = true;
            continue;
        }
        if (event.key == Key::Escape) {
            leave();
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
        if (event.key != Key::Press && event.key != Key::Motion && event.key != Key::Click) {
            m_press.reset();
            m_dragging.reset();
        }
        if (event.key == Key::Press) {
            pressAt(event.row, event.column);
            redraw = false;
            continue;
        }
        if (event.key == Key::Motion || (event.key == Key::Click && m_press &&
                                         (event.row != m_press->row || event.column != m_press->column))) {
            if (!m_press) {
                redraw = false;
                continue;
            }
            DocKey dk;
            dk.kind = DocKeyKind::Drag;
            dk.drag = dragTo(*m_press, event.row, event.column);
            dk.live = event.key == Key::Motion;
            m_dragging = dk.drag;
            if (!dk.live) {
                m_press.reset();
                m_dragging.reset();
                record({StepKind::Click, Macro::kDocument, dragInput(dk.drag), -1});
            }
            if (!onKey(dk)) done = true;
            continue;
        }
        m_press.reset();
        if (event.key == Key::RightClick || event.key == Key::Context) {
            DocKey dk;
            dk.kind = DocKeyKind::Context;
            const Hit* hit = event.key == Key::RightClick ? hitAt(event.row, event.column) : nullptr;
            if (hit && listed(m_frame.contextual, hit->input)) {
                dk.clickedInput = hit->input;
                dk.clickedOffset = std::max(0, event.column - hit->first);
            }
            if (!onKey(dk)) done = true;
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
            if (glia::util::startsWith(dk.clickedInput, "line:")) {
                record({StepKind::Click, Macro::kDocument, dk.clickedInput, dk.clickedOffset});
            } else if (!dk.clickedInput.empty()) {
                leave();
                record({StepKind::Input, m_place, dk.clickedInput, -1});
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
            case Key::SelectLeft: dk.kind = DocKeyKind::SelectLeft; break;
            case Key::SelectRight: dk.kind = DocKeyKind::SelectRight; break;
            case Key::SelectUp: dk.kind = DocKeyKind::SelectUp; break;
            case Key::SelectDown: dk.kind = DocKeyKind::SelectDown; break;
            case Key::SelectHome: dk.kind = DocKeyKind::SelectHome; break;
            case Key::SelectEnd: dk.kind = DocKeyKind::SelectEnd; break;
            default: dispatch = false; break;
        }
        if (dispatch) {
            if (dk.kind == DocKeyKind::Text) record({StepKind::Type, Macro::kDocument, dk.text, -1});
            // A page is as many lines as this terminal shows.
            const int page = std::max(1, visibleRows / 2);
            if (dk.kind == DocKeyKind::PageUp) record({StepKind::Key, Macro::kDocument, "up", page});
            if (dk.kind == DocKeyKind::PageDown) record({StepKind::Key, Macro::kDocument, "down", page});
            for (const auto& entry : named) {
                if (dk.kind == entry.kind) record({StepKind::Key, Macro::kDocument, entry.name, 1});
            }
        }
        if (dispatch && !onKey(dk)) done = true;
    }
    m_editing = false;
    return leaveFor;
}

void Screen::connect(Macro* macro, Hooks hooks) {
    m_macro = macro;
    m_hooks = std::move(hooks);
}

std::string Screen::openKey() const {
    for (const auto& item : m_frame.nav) {
        if (item.active) return item.key;
    }
    return "";
}

Frame Screen::page() const {
    Frame under = m_frame;
    under.popup.reset();
    return under;
}

void Screen::record(MacroStep step) {
    if (!m_macro || !m_macro->recording() || !std::cin) return;
    if (!m_macro->add(step) && m_hooks.played) m_hooks.played(mark("Recording stopped: the macro is full"), false);
}

void Screen::stopPlaying(const std::string& message, bool finished) {
    m_macro->stop();
    if (m_hooks.played) m_hooks.played(message, finished);
}

// Waits before a step, so that it can be seen and stopped.
bool Screen::pauseForStep(int milliseconds) {
    using Clock = std::chrono::steady_clock;
    const auto until = Clock::now() + std::chrono::milliseconds(milliseconds);
    while (true) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
        const Event event = nextEvent(static_cast<int>(std::max<long long>(0, left)));
        if (event.key == Key::Interrupt) {
            interrupt();
            return false;
        }
        if (event.key == Key::End) {
            std::cin.setstate(std::ios::eofbit | std::ios::failbit);
            return false;
        }
        const bool menu = asksForMenu(static_cast<int>(event.key), event.row, event.column);
        if (menu || event.key == Key::Escape) {
            m_menuPending = menu;
            stopPlaying(mark("Playback stopped"));
            return false;
        }
        if (left <= 0) return true;
    }
}

// The step to enter at the place, which is allowed and counted. nullptr once it stops.
const MacroStep* Screen::nextStep(const std::string& place, std::initializer_list<MacroStep::Kind> kinds) {
    if (!m_macro || !m_macro->playing()) return nullptr;
    const MacroStep* step = m_macro->current();
    if (!step) {
        stopPlaying(mark("Macro finished"), true);
        return nullptr;
    }
    const bool here = step->place == place || (step->place == Macro::kAnywhere && place != Macro::kDocument);
    if (!here || std::find(kinds.begin(), kinds.end(), step->kind) == kinds.end()) {
        stopPlaying("Playback stopped at step " + std::to_string(m_macro->position() + 1) + ": the page isn't the one recorded");
        return nullptr;
    }
    if (!pauseForStep(step->kind == MacroStep::Kind::Type || step->kind == MacroStep::Kind::Key ? kTypeMs : kStepMs)) return nullptr;
    if (m_hooks.allow) {
        const bool editing = m_editing;
        m_editing = false;  // for the dialog that may ask
        const bool allowed = m_hooks.allow(*step);
        m_editing = editing;
        if (!m_macro->playing()) return nullptr;
        if (!allowed) {
            stopPlaying(mark("Playback stopped"));
            return nullptr;
        }
    }
    m_macro->advance();
    return step;
}

int Screen::popupRows() const {
    const Size size = terminalSize();
    const int most = size.rows - helpRowsFor(size) - 8;
    // It leaves the status bar in view, unless that would leave too little of it.
    return std::max({1, pageRowsFor(size) - 7, std::min(most, 12)});
}

void Screen::modal(const std::function<Frame()>& render, const std::function<bool(const ModalKey&)>& onKey) {
    if (!interactive) return;
    const auto raw = hold();
    const Frame under = page();
    const bool editing = m_editing;
    const Modal prompt = m_modal;
    const std::string fieldHelp = m_fieldHelp;
    m_menu.close();
    m_modal = Modal::None;
    m_editing = true;  // for the cursor
    Size size = terminalSize();
    bool redraw = true;
    for (bool done = false; !done;) {
        if (redraw && !moreToRead()) {
            Frame frame = render();
            m_fieldHelp = frame.help;
            setFrame(frame);
            draw("", "");
            redraw = false;
        }
        const Event event = nextEvent();
        const Size now = terminalSize();
        redraw = redraw || event.key != Key::Idle || now.rows != size.rows || now.columns != size.columns;
        size = now;
        using Kind = ModalKey::Kind;
        ModalKey key;
        bool dispatch = true;
        switch (event.key) {
            case Key::Text: key.text = event.text; break;
            case Key::Enter: key.kind = Kind::Enter; break;
            case Key::Backspace: key.kind = Kind::Backspace; break;
            case Key::Delete: key.kind = Kind::Delete; break;
            case Key::EraseLine: key.kind = Kind::EraseLine; break;
            case Key::Left: key.kind = Kind::Left; break;
            case Key::Right: key.kind = Kind::Right; break;
            case Key::Up: key.kind = Kind::Up; break;
            case Key::Down: key.kind = Kind::Down; break;
            case Key::Home: key.kind = Kind::Home; break;
            case Key::EndOfLine: key.kind = Kind::End; break;
            case Key::PageUp: key.kind = Kind::PageUp; break;
            case Key::PageDown: key.kind = Kind::PageDown; break;
            case Key::WheelUp: key.kind = Kind::WheelUp; break;
            case Key::WheelDown: key.kind = Kind::WheelDown; break;
            case Key::Tab:
            case Key::BackTab: key.kind = Kind::Tab; break;
            case Key::ShowAll: key.kind = Kind::ShowAll; break;
            case Key::Click: {
                // The list moves as it is drawn, so the click is for what is on the screen now.
                const Hit* hit = hitAt(event.row, event.column);
                dispatch = hit != nullptr;
                key.kind = Kind::Click;
                if (hit) key.input = hit->input;
                break;
            }
            case Key::Escape:
                if (m_macro && m_macro->playing()) stopPlaying(mark("Playback stopped"));
                dispatch = false;
                done = true;
                break;
            case Key::End:
                std::cin.setstate(std::ios::eofbit | std::ios::failbit);
                dispatch = false;
                done = true;
                break;
            case Key::Interrupt:
                interrupt();
                dispatch = false;
                done = true;
                break;
            default: dispatch = false; break;
        }
        if (dispatch && !onKey(key)) done = true;
    }
    m_editing = editing;
    m_modal = prompt;
    m_fieldHelp = fieldHelp;
    setFrame(under);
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
    if (interactive) {
        // A dialog always waits for the person.
        if (m_frame.popup) return read(prompt, makeAgain, onIdle, idleTimeoutMs);
        const auto raw = hold();
        m_place = prompt;
        while (true) {
            if (m_macro && m_macro->playing()) {
                draw(prompt, "");
                if (const MacroStep* step = nextStep(prompt, {MacroStep::Kind::Input})) {
                    selection = step->number >= 0 ? Selection::Clicked : Selection::Entered;
                    clickedOffset = step->number;
                    focus.clear();
                    if (!glia::util::startsWith(step->value, "nav:")) focus = step->value;
                    return step->value;
                }
                if (!std::cin) return "";
                makeAgain();
                continue;
            }
            std::string input = read(prompt, makeAgain, onIdle, idleTimeoutMs);
            if (!std::cin) return input;
            if (glia::util::startsWith(input, kBrowsePrefix)) {
                const std::string field = input.substr(kBrowsePrefix.size());
                const auto& takesFile = m_frame.browsable;
                if (std::find(takesFile.begin(), takesFile.end(), field) != takesFile.end()) {
                    // The field is edited by browsing, so a macro has the field and what was chosen.
                    m_browseFirst = field;
                    selection = Selection::Entered;
                    clickedOffset = -1;
                    focus = field;
                    input = field;
                }
            }
            if (m_hooks.act && m_hooks.act(input, prompt)) {
                makeAgain();
                continue;
            }
            record({MacroStep::Kind::Input, prompt, input, clickedOffset});
            return input;
        }
    }
    print();
    return glia::cli::Prompter::ask(prompt);
}

std::optional<std::string> Screen::askField(const std::string& label, const std::string& help, std::string& next, bool secret,
                                            bool browsable) {
    if (!interactive) {
        std::cout << " Help: " << help << "\n";
        return glia::cli::Prompter::ask(label);
    }
    // Enter on an empty prompt has to mean blank, so nothing starts out highlighted.
    m_modal = Modal::Field;
    focus.clear();
    m_fieldHelp = trText(help) + " " + tr("Esc cancels.");
    if (browsable) m_fieldHelp += " " + tr("Ctrl+O browses.");
    using Kind = MacroStep::Kind;
    const auto raw = hold();
    if (!secret && m_macro && m_macro->playing()) {
        draw(label, "");
        m_modal = Modal::None;  // for the dialog that may ask about the step
        if (const MacroStep* step = nextStep(label, {Kind::Prompt, Kind::Cancel})) {
            if (step->kind == Kind::Cancel) return std::nullopt;
            selection = Selection::Entered;
            return step->value;
        }
        m_modal = Modal::Field;
    }
    if (browsable) m_browsePrompt = label;
    const std::string value = read(label);
    m_browsePrompt.clear();
    m_modal = Modal::None;
    if (selection == Selection::Clicked) next = value;
    if (selection != Selection::Entered) {
        if (!secret) record({Kind::Cancel, label, "", -1});
        // What left the prompt goes to the page without being asked for.
        const bool leaves = selection == Selection::Clicked && value.size() == 5;
        if (leaves && Macro::kMenuOnly.find(value[4]) == std::string::npos) record({Kind::Input, m_place, value, -1});
        return std::nullopt;
    }
    if (!secret) record({Kind::Prompt, label, value, -1});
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
    std::string text;
    for (const auto& line : linesOf(question)) text += (text.empty() ? "" : "\n") + trText(line);
    return choose(trText(title), text, {{"n", trText(no), tr("Go back. Nothing is done."), false},
                                        {"y", trText(yes), tr("Go ahead."), true}}) == "y";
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
    writeTerminal("\n" + tr("{0}, or click anywhere", {trText(prompt)}) + ": ");
    const auto raw = hold();
    for (Key key = Key::Idle; key != Key::Enter && key != Key::Click && key != Key::Escape;) {
        key = nextEvent().key;
        if (key == Key::Interrupt) interrupt();
        if (key == Key::End) std::cin.setstate(std::ios::eofbit | std::ios::failbit);
        if (!std::cin) break;
    }
}

}
