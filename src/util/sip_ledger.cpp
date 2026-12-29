#include "sip_ledger.h"
#include "string_utils.h"
#include <optional>
#include <sstream>
#include <system_error>
#include <utility>

namespace glia::util::sips {

namespace {
namespace fs = std::filesystem;

struct Record {
    Sip sip;
    std::string result;
    bool failed = false;
    bool completed = false;  // ticked, or named as a sip in a line of its own
};

std::string without(const std::string& text, const std::string& characters) {
    std::string kept;
    for (const char c : text) {
        if (characters.find(c) == std::string::npos) kept += c;
    }
    return trim(kept);
}

bool isIdentifier(const std::string& text) {
    const std::string allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.";
    const bool plain = !text.empty() && text.find_first_not_of(allowed) == std::string::npos;
    return plain;
}

bool endsWith(const std::string& text, const std::string& end) {
    if (text.size() < end.size()) return false;
    return text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// The field of a record that the label names.
std::string Sip::*fieldNamed(const std::string& label) {
    const std::string key = toLower(label);
    if (key == "artifacts" || key == "artifact") return &Sip::artifacts;
    if (key == "measurement" || key == "measurements" || key == "sip_measurements") return &Sip::measurement;
    if (key == "observation" || key == "observations") return &Sip::observation;
    if (key == "notes" || key == "note") return &Sip::notes;
    if (key == "started") return &Sip::started;
    if (key == "completed" || key == "stopped") return &Sip::completed;
    if (key == "duration") return &Sip::duration;
    return nullptr;
}

// "LABEL: value", with the emphasis around the label removed.
bool labelled(const std::string& text, std::string& label, std::string& value) {
    const size_t colon = text.find(':');
    if (colon == std::string::npos) return false;
    label = without(text.substr(0, colon), "*`");
    value = trim(text.substr(colon + 1));
    // The emphasis of "*Label:*" ends after the colon.
    if (!text.empty() && text.front() == '*') {
        while (!value.empty() && value.front() == '*') value.erase(0, 1);
        value = trim(value);
    }
    return true;
}

// The names of "a_sip = 1, b_sip = 0", with whether each was done.
std::vector<std::pair<std::string, bool>> namedSips(const std::string& observation) {
    std::vector<std::pair<std::string, bool>> names;
    std::stringstream parts(without(observation, "`"));
    for (std::string part; std::getline(parts, part, ',');) {
        const size_t equals = part.find('=');
        if (equals == std::string::npos) continue;
        const std::string name = trim(part.substr(0, equals));
        const std::string value = trim(part.substr(equals + 1));
        if (!isIdentifier(name) || !endsWith(name, "_sip")) continue;
        names.emplace_back(name, value != "0" && value != "0.0" && toLower(value) != "false");
    }
    return names;
}

void finish(const Record& record, Ledger& ledger) {
    const Sip& sip = record.sip;
    const bool evidence = !sip.artifacts.empty() || !sip.observation.empty() || !sip.measurement.empty();
    if (record.failed || startsWith(toLower(record.result), "failed")) {
        ++ledger.failed;
        return;
    }
    // Lessons and other lists have neither evidence nor a tick.
    if (!evidence && !record.completed) return;
    if (!sip.name.empty()) {
        ledger.completed.push_back(sip);
        return;
    }
    const auto names = namedSips(sip.observation);
    for (const auto& [name, done] : names) {
        if (!done) {
            ++ledger.failed;
            continue;
        }
        Sip named = sip;
        named.name = name;
        ledger.completed.push_back(named);
    }
    if (!names.empty()) return;
    Sip described = sip;
    for (const std::string* text : {&sip.observation, &sip.measurement, &sip.artifacts}) {
        if (described.name.empty()) described.name = without(*text, "`");
    }
    ledger.completed.push_back(described);
}
}

Ledger parse(const std::string& content) {
    Ledger ledger;
    std::optional<Record> record;
    std::string* continued = nullptr;  // what a line that isn't a bullet goes on with
    const auto close = [&] {
        if (record) finish(*record, ledger);
        record.reset();
        continued = nullptr;
    };
    const auto open = [&](int line) {
        close();
        record.emplace();
        record->sip.line = line;
    };

    std::istringstream lines(startsWith(content, "\xef\xbb\xbf") ? content.substr(3) : content);
    bool fenced = false;
    int number = 0;
    for (std::string line; std::getline(lines, line);) {
        ++number;
        std::string text = trim(line);
        if (startsWith(text, "```")) {
            fenced = !fenced;
            continue;
        }
        if (fenced || startsWith(text, "<!--")) continue;
        if (text.empty()) {
            continued = nullptr;
            continue;
        }
        if (text[0] == '#' || text == "---") {
            close();
            continue;
        }
        const bool indented = line[0] == ' ' || line[0] == '\t';
        const bool bullet = text.size() > 1 && (text[0] == '-' || text[0] == '*' || text[0] == '+') &&
                            (text[1] == ' ' || text[1] == '\t');
        if (bullet) text = trim(text.substr(1));

        std::string label, value;
        const bool hasLabel = labelled(text, label, value);
        const auto field = hasLabel ? fieldNamed(label) : nullptr;
        const std::string key = toLower(label);
        const bool inRecord = indented && record.has_value();

        if (field && (bullet || inRecord)) {
            const bool another = !indented && field == &Sip::artifacts && record &&
                                 (!record->sip.artifacts.empty() || !record->sip.observation.empty() || !record->sip.name.empty());
            if (!record || another) open(number);
            continued = &(record->sip.*field);
            *continued += (continued->empty() ? "" : " ") + value;
        } else if (inRecord && hasLabel && key == "result") {
            record->result = value;
            continued = nullptr;
        } else if (inRecord && bullet) {
            continued = nullptr;  // a detail that the panel doesn't show, such as a violation
        } else if (bullet && !indented) {
            open(number);
            Sip& sip = record->sip;
            if (startsWith(text, "[x]") || startsWith(text, "[X]") || startsWith(text, "[ ]")) {
                record->completed = text[1] != ' ';
                sip.name = without(text.substr(3), "*`");
            } else if (startsWith(text, "**")) {
                const size_t end = text.find("**", 2);
                sip.name = without(text.substr(2, end == std::string::npos ? end : end - 2), "`*");
                while (!sip.name.empty() && sip.name.back() == ':') sip.name.pop_back();
                if (end != std::string::npos) sip.summary = trim(text.substr(end + 2));
                record->failed = startsWith(sip.name, "FAILED");
            } else if (hasLabel && (key == "card" || key == "sip")) {
                sip.name = without(value, "`");
            } else if (hasLabel && isIdentifier(label) && endsWith(label, "_sip")) {
                sip.name = label;
                sip.summary = value;
                record->completed = true;
            } else {
                sip.name = without(text, "*`");
            }
            continued = &sip.summary;
        } else if (continued) {
            *continued += (continued->empty() ? "" : " ") + text;
        }
    }
    close();
    return ledger;
}

fs::path find(const fs::path& directory) {
    for (const char* folder : {"tests/sdd", "sdd", ""}) {
        for (const char* name : {"sorrel_checkouts.md", "sorrel_checkout.md"}) {
            const fs::path file = *folder ? directory / folder / name : directory / name;
            std::error_code error;
            if (fs::is_regular_file(file, error)) return file;
        }
    }
    return fs::path();
}

}
