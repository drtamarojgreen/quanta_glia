#include "tui_macro.h"
#include "tui_screen.h"
#include "../../util/string_utils.h"
#include "../../util/unicode.h"
#include <algorithm>
#include <sstream>

namespace glia::app {

namespace {
const std::string kHeading = "# Glia macro 1";
constexpr size_t kLongestText = 16384;
constexpr int kMostRepeats = 1000;
constexpr int kFarthestColumn = 9999;
constexpr size_t kStepBytes = 32;  // besides the place and value

struct KindName {
    MacroStep::Kind kind;
    const char* name;
};
constexpr KindName kKinds[] = {
    {MacroStep::Kind::Input, "input"}, {MacroStep::Kind::Prompt, "prompt"}, {MacroStep::Kind::Cancel, "cancel"},
    {MacroStep::Kind::Field, "field"}, {MacroStep::Kind::Escape, "escape"}, {MacroStep::Kind::Type, "type"},
    {MacroStep::Kind::Key, "key"},     {MacroStep::Kind::Click, "click"},
};

bool safe(const std::string& text) {
    if (text.size() > kLongestText) return false;
    for (size_t at = 0; at < text.size();) {
        const auto point = glia::util::codePointAt(text, at);
        if (!point.valid || glia::util::unsafeToShow(point.value)) return false;
        at += point.size;
    }
    return true;
}

// Without what couldn't be loaded again, such as half a character from a paste.
std::string loadable(const std::string& text) {
    std::string out;
    for (size_t at = 0; at < text.size();) {
        const auto point = glia::util::codePointAt(text, at);
        if (point.valid && !glia::util::unsafeToShow(point.value)) out += text.substr(at, point.size);
        at += point.size;
    }
    return out;
}

std::string escaped(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == '\\') out += "\\\\";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    return out;
}

bool unescaped(const std::string& text, std::string& out) {
    out.clear();
    for (size_t at = 0; at < text.size(); ++at) {
        if (text[at] != '\\') {
            out += text[at];
            continue;
        }
        if (++at == text.size()) return false;
        if (text[at] == 't') out += '\t';
        else if (text[at] == '\\') out += '\\';
        else return false;
    }
    return true;
}

bool allowed(const MacroStep& step, const std::string& panelKeys) {
    using Kind = MacroStep::Kind;
    const bool menuItem = glia::util::startsWith(step.value, "nav:");
    if (menuItem && (step.value.size() != 5 || panelKeys.find(step.value[4]) == std::string::npos)) return false;
    if (step.place == Macro::kAnywhere) return step.kind == Kind::Input && menuItem;

    const bool inPlan = step.place == Macro::kDocument;
    const bool editsPlan = step.kind == Kind::Type || step.kind == Kind::Key || step.kind == Kind::Click;
    if (inPlan != editsPlan) return false;
    // A macro can't record or play one.
    if (step.kind == Kind::Input && step.place == "Glia" && (step.value == "m" || step.value == "M")) return false;
    if (step.kind == Kind::Click) {
        // A line of the plan, or a selection dragged from one line to another.
        const auto drag = parseDrag(step.value);
        const bool lines = drag && glia::util::startsWith(drag->from, "line:") &&
                           (drag->to.empty() || glia::util::startsWith(drag->to, "line:"));
        return lines || glia::util::startsWith(step.value, "line:");
    }
    if (step.kind != Kind::Key) return true;
    const std::vector<std::string> keys = {"enter", "backspace", "delete", "left", "right", "up", "down",
                                           "home", "end", "save", "undo", "redo", "leave",
                                           "select-left", "select-right", "select-up", "select-down",
                                           "select-home", "select-end"};
    const bool known = std::find(keys.begin(), keys.end(), step.value) != keys.end();
    return known && step.number >= 1;
}
}

const std::string Macro::kAnywhere = "*";
const std::string Macro::kMenuOnly = "BOWFUXGmMK";
const std::string Macro::kDocument = "document";

Macro::State Macro::state() const {
    const State now = m_state;
    return now;
}

bool Macro::recording() const {
    const bool now = m_state == State::Recording;
    return now;
}

bool Macro::playing() const {
    const bool now = m_state == State::Playing;
    return now;
}

const std::vector<MacroStep>& Macro::steps() const {
    const auto& list = m_steps;
    return list;
}

size_t Macro::recordedSteps() const {
    const size_t count = m_steps.size() - std::min(m_lead, m_steps.size());
    return count;
}

bool Macro::empty() const {
    const bool nothing = recordedSteps() == 0;
    return nothing;
}

bool Macro::unsaved() const {
    const bool changed = m_unsaved;
    return changed && !empty();
}

bool Macro::fromFile() const {
    const bool loaded = m_fromFile;
    return loaded;
}

bool Macro::approved() const {
    const bool seen = !m_fromFile || m_approved;
    return seen;
}

void Macro::approve() {
    m_approved = true;
}

void Macro::markSaved() {
    m_unsaved = false;
}

void Macro::record(std::vector<MacroStep> lead) {
    m_steps = std::move(lead);
    m_lead = m_steps.size();
    m_size = 256;  // the heading and the lead
    m_state = State::Recording;
    m_next = 0;
    m_unsaved = false;
    m_fromFile = m_approved = false;
}

bool Macro::add(const MacroStep& entered) {
    if (!recording()) return true;
    using Kind = MacroStep::Kind;
    MacroStep step = entered;
    step.value = loadable(entered.value);
    if (step.value.empty() && !entered.value.empty() && step.kind == Kind::Type) return true;
    // What is recorded can always be saved and loaded again. Escapes can double a value.
    const MacroStep* last = m_steps.size() > m_lead ? &m_steps.back() : nullptr;
    const bool typed = last && step.kind == Kind::Type && last->kind == Kind::Type && last->value.size() + step.value.size() <= kLongestText;
    const bool repeated = last && step.kind == Kind::Key && last->kind == Kind::Key && last->value == step.value &&
                          step.value != "leave" && last->number + step.number <= kMostRepeats;
    // What joins the step before adds only itself.
    const size_t bytes = repeated ? 0 : typed ? 2 * step.value.size() : kStepBytes + 2 * (step.place.size() + step.value.size());
    if (step.value.size() > kLongestText || m_size + bytes > kLargestFile) {
        m_state = State::Idle;
        return false;
    }
    m_size += bytes;
    if (typed || repeated) {
        if (typed) m_steps.back().value += step.value;
        else m_steps.back().number += step.number;
        return true;
    }
    if (m_steps.size() >= kMostSteps) {
        m_state = State::Idle;
        return false;
    }
    m_steps.push_back(step);
    m_unsaved = true;
    return true;
}

void Macro::play() {
    m_next = 0;
    m_state = empty() ? State::Idle : State::Playing;
}

void Macro::stop() {
    m_state = State::Idle;
    m_next = 0;
}

const MacroStep* Macro::current() const {
    if (!playing() || m_next >= m_steps.size()) return nullptr;
    return &m_steps[m_next];
}

void Macro::advance() {
    ++m_next;
}

size_t Macro::position() const {
    const size_t at = m_next;
    return at;
}

std::string Macro::write() const {
    std::ostringstream out;
    out << kHeading << "\n# lead " << m_lead << "\n";
    for (const auto& step : m_steps) {
        for (const auto& kind : kKinds) {
            if (kind.kind == step.kind) out << kind.name;
        }
        out << '\t' << escaped(step.place) << '\t' << step.number << '\t' << escaped(step.value) << '\n';
    }
    return out.str();
}

bool Macro::recognizes(const std::string& content) {
    const bool ours = glia::util::startsWith(content, kHeading);
    return ours;
}

std::string Macro::read(const std::string& content, const std::string& panelKeys) {
    if (!recognizes(content)) return "The file isn't a Glia macro";
    std::vector<MacroStep> steps;
    size_t lead = 0;
    std::istringstream in(content);
    int number = 0;
    for (std::string line; std::getline(in, line);) {
        ++number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string wrong = "Line " + std::to_string(number) + " isn't a valid step";
        if (glia::util::startsWith(line, "# lead ")) {
            if (line.size() != 8 || line[7] < '0' || line[7] > '2') return wrong;
            lead = static_cast<size_t>(line[7] - '0');
            continue;
        }
        if (line.empty() || line[0] == '#') continue;

        std::vector<std::string> parts;
        size_t from = 0;
        while (parts.size() < 3) {
            const size_t tab = line.find('\t', from);
            if (tab == std::string::npos) return wrong;
            parts.push_back(line.substr(from, tab - from));
            from = tab + 1;
        }
        parts.push_back(line.substr(from));
        if (parts[3].find('\t') != std::string::npos) return wrong;

        MacroStep step;
        bool known = false;
        for (const auto& kind : kKinds) {
            if (parts[0] != kind.name) continue;
            step.kind = kind.kind;
            known = true;
        }
        if (!known || !unescaped(parts[1], step.place) || !unescaped(parts[3], step.value)) return wrong;
        const std::string& count = parts[2];
        if (count == "-1") {
            step.number = -1;
        } else {
            if (count.empty() || count.size() > 4 || count.find_first_not_of("0123456789") != std::string::npos) return wrong;
            step.number = std::stoi(count);
            if (step.number > (step.kind == MacroStep::Kind::Key ? kMostRepeats : kFarthestColumn)) return wrong;
        }
        if (!safe(step.place) || !safe(step.value) || !allowed(step, panelKeys)) return wrong;
        if (steps.size() >= kMostSteps) return "The macro has too many steps";
        steps.push_back(std::move(step));
    }
    if (steps.size() <= lead) return "The macro has no steps";
    m_steps = std::move(steps);
    m_lead = lead;
    m_state = State::Idle;
    m_next = 0;
    m_unsaved = false;
    m_fromFile = true;
    m_approved = false;
    return "";
}

}
