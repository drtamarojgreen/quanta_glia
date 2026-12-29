#include "i18n.h"
#include "app_files.h"
#include "fs_utils.h"
#include "string_utils.h"
#include "../platform/platform.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace glia::util::i18n {

namespace {
struct Entry {
    const char* english;
    const char* text;
};

constexpr Entry kSpanish[] = {
#include "../../data/locales/es.inc"
};
constexpr Entry kFrench[] = {
#include "../../data/locales/fr.inc"
};
constexpr Entry kGerman[] = {
#include "../../data/locales/de.inc"
};
constexpr Entry kChinese[] = {
#include "../../data/locales/zh.inc"
};
constexpr Entry kJapanese[] = {
#include "../../data/locales/ja.inc"
};

struct BuiltIn {
    const char* code;
    const char* name;
    const Entry* entries;
    size_t count;
};

constexpr BuiltIn kBuiltIn[] = {
    {"en", "English", nullptr, 0},
    {"es", "Español", kSpanish, std::size(kSpanish)},
    {"fr", "Français", kFrench, std::size(kFrench)},
    {"de", "Deutsch", kGerman, std::size(kGerman)},
    {"zh", "简体中文", kChinese, std::size(kChinese)},
    {"ja", "日本語", kJapanese, std::size(kJapanese)},
};

constexpr size_t kLeastLiteral = 4;  // characters that a pattern must have besides its values
constexpr size_t kDistinctLiteral = 10;  // with fewer, a pattern that starts with a value takes only numbers
constexpr size_t kLargestCatalog = 2000000;
const std::string kNameEntry = "@name";

struct Pattern {
    std::string english;
    std::vector<std::string> literals;  // around the positions
    std::vector<size_t> positions;
    size_t weight = 0;
};

struct Active {
    Language language{"en", "English"};
    std::map<std::string, std::string> text;
    std::vector<Pattern> patterns;  // the most specific first
};

Active& active() {
    static Active instance;
    auto& reference = instance;
    return reference;
}

// The position "{N}" at the start of what follows, with the length it takes.
bool positionAt(const std::string& text, size_t at, size_t& number, size_t& length) {
    if (text[at] != '{') return false;
    size_t end = at + 1;
    number = 0;
    while (end < text.size() && end < at + 3 && text[end] >= '0' && text[end] <= '9') {
        number = number * 10 + static_cast<size_t>(text[end++] - '0');
    }
    length = end - at + 1;
    return end > at + 1 && end < text.size() && text[end] == '}';
}

std::string substitute(const std::string& text, const Args& args) {
    if (args.empty()) return text;
    std::string out;
    for (size_t at = 0; at < text.size();) {
        size_t number = 0;
        size_t length = 0;
        if (positionAt(text, at, number, length) && number < args.size()) {
            out += args[number];
            at += length;
        } else {
            out += text[at++];
        }
    }
    return out;
}

Pattern patternOf(const std::string& english) {
    Pattern pattern;
    pattern.english = english;
    std::string literal;
    for (size_t at = 0; at < english.size();) {
        size_t number = 0;
        size_t length = 0;
        if (positionAt(english, at, number, length)) {
            pattern.literals.push_back(literal);
            pattern.positions.push_back(number);
            literal.clear();
            at += length;
        } else {
            if (english[at] != ' ') ++pattern.weight;
            literal += english[at++];
        }
    }
    pattern.literals.push_back(literal);
    return pattern;
}

bool matches(const Pattern& pattern, const std::string& text, Args& args) {
    const auto& parts = pattern.literals;
    if (!startsWith(text, parts.front())) return false;
    size_t at = parts.front().size();
    args.clear();
    for (size_t i = 1; i < parts.size(); ++i) {
        const bool last = i + 1 == parts.size();
        size_t found = std::string::npos;
        if (!last) found = text.find(parts[i], at);
        else if (text.size() >= at + parts[i].size() &&
                 text.compare(text.size() - parts[i].size(), parts[i].size(), parts[i]) == 0) {
            found = text.size() - parts[i].size();
        }
        if (found == std::string::npos || found == at) return false;
        const size_t number = pattern.positions[i - 1];
        if (number >= args.size()) args.resize(number + 1);
        args[number] = text.substr(at, found - at);
        at = found + parts[i].size();
    }
    return true;
}

std::filesystem::path homeFile(const char* name) {
    const std::filesystem::path home(gliaHome());
    return home / name;
}

std::string readFile(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return "";
    if (std::filesystem::file_size(path, error) > kLargestCatalog || error) return "";
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

bool isCode(const std::string& code) {
    if (code.size() < 2 || code.size() > 16) return false;
    return std::all_of(code.begin(), code.end(), [](unsigned char c) {
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        return allowed;
    });
}

std::string systemLocale() {
#ifdef _WIN32
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    const LANGID id = GetUserDefaultUILanguage();
    if (LCIDToLocaleName(MAKELCID(id, SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0) == 0) return "";
    std::string locale;
    for (const wchar_t* c = name; *c; ++c) locale += static_cast<char>(*c);
    return locale;
#else
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const std::string locale = platform::Environment::getVar(name);
        if (locale.empty()) continue;
        const std::string lower = toLower(locale);
        // Translations need a terminal that shows UTF-8.
        const bool utf8 = lower.find("utf-8") != std::string::npos || lower.find("utf8") != std::string::npos;
        return utf8 ? locale : "";
    }
    return "";
#endif
}
}

std::vector<std::pair<std::string, std::string>> parseCatalog(const std::string& content) {
    std::vector<std::pair<std::string, std::string>> entries;
    std::stringstream stream(content);
    for (std::string line; std::getline(stream, line);) {
        line = trim(line);
        if (line.empty() || line.front() != '{') continue;
        std::vector<std::string> values;
        for (size_t at = 1; at < line.size() && values.size() < 2; ++at) {
            if (line[at] != '"') continue;
            std::string value;
            bool closed = false;
            for (++at; at < line.size(); ++at) {
                char c = line[at];
                if (c == '"') {
                    closed = true;
                    break;
                }
                if (c == '\\' && at + 1 < line.size()) c = line[++at];
                value += c;
            }
            if (!closed) break;
            values.push_back(printable(value));  // it is drawn, so it can't carry control characters
        }
        if (values.size() == 2 && !values[0].empty() && !values[1].empty()) entries.emplace_back(values[0], values[1]);
    }
    return entries;
}

std::vector<Language> languages() {
    std::vector<Language> list;
    for (const auto& builtIn : kBuiltIn) list.push_back({builtIn.code, builtIn.name});
    std::vector<Language> added;
    std::error_code error;
    for (std::filesystem::directory_iterator it(homeFile("locales"), error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() != ".inc") continue;
        const std::string code = it->path().stem().string();
        if (!isCode(code)) continue;
        const auto same = [&](const Language& item) {
            const bool equal = item.code == code;
            return equal;
        };
        if (std::any_of(list.begin(), list.end(), same)) continue;
        std::string name = code;
        for (const auto& [english, text] : parseCatalog(readFile(it->path()))) {
            if (english == kNameEntry) name = printable(text);
        }
        added.push_back({code, name});
    }
    std::sort(added.begin(), added.end(), [](const Language& a, const Language& b) {
        const bool before = a.code < b.code;
        return before;
    });
    list.insert(list.end(), added.begin(), added.end());
    return list;
}

const Language& language() {
    const auto& current = active().language;
    return current;
}

bool setLanguage(const std::string& wanted) {
    std::string code = toLower(trim(wanted));
    code = code.substr(0, code.find_first_of(".@"));
    std::replace(code.begin(), code.end(), '_', '-');
    if (code == "c" || code == "posix") code = "en";
    if (!isCode(code)) return false;

    const auto available = languages();
    const Language* chosen = nullptr;
    const std::string primary = code.substr(0, code.find('-'));
    // Simplified Chinese isn't a translation for readers of Traditional Chinese.
    const bool traditional = primary == "zh" && (code.find("hant") != std::string::npos || code.find("-tw") != std::string::npos ||
                                                code.find("-hk") != std::string::npos);
    for (const auto& item : available) {
        if (item.code == code) {
            chosen = &item;
            break;
        }
        if (item.code == primary && !traditional) chosen = &item;
    }
    if (!chosen) return false;

    Active loaded;
    loaded.language = *chosen;
    for (const auto& builtIn : kBuiltIn) {
        if (chosen->code != builtIn.code) continue;
        for (size_t i = 0; i < builtIn.count; ++i) loaded.text[builtIn.entries[i].english] = builtIn.entries[i].text;
    }
    for (const auto& [english, text] : parseCatalog(readFile(homeFile("locales") / (chosen->code + ".inc")))) {
        if (english != kNameEntry) loaded.text[english] = text;
    }
    for (const auto& entry : loaded.text) {
        if (entry.first.find('{') == std::string::npos) continue;
        Pattern pattern = patternOf(entry.first);
        if (!pattern.positions.empty() && pattern.weight >= kLeastLiteral) loaded.patterns.push_back(std::move(pattern));
    }
    std::stable_sort(loaded.patterns.begin(), loaded.patterns.end(), [](const Pattern& a, const Pattern& b) {
        const bool first = a.weight > b.weight;
        return first;
    });
    active() = std::move(loaded);
    return true;
}

void usePreferredLanguage() {
    if (setLanguage(platform::Environment::getVar("GLIA_LANG"))) return;
    std::string chosen;
    bool exists = false;
    appfiles::read(homeFile("language"), chosen, exists);
    if (setLanguage(trim(chosen))) return;
    if (setLanguage(systemLocale())) return;
    setLanguage("en");
}

bool saveLanguage() {
    if (appfiles::held(homeFile("language"))) return appfiles::write(homeFile("language"), language().code + "\n").empty();
    std::error_code error;
    std::filesystem::create_directories(gliaHome(), error);
    std::ofstream file(homeFile("language"), std::ios::trunc);
    file << language().code << "\n";
    file.close();
    return !file.fail();
}

std::string tr(const std::string& english, const Args& args) {
    const auto& text = active().text;
    const auto found = text.find(english);
    return substitute(found == text.end() ? english : found->second, args);
}

std::string trCount(const std::string& one, const std::string& many, long long count, Args args) {
    const std::string& code = language().code;
    bool singular = count == 1;
    if (code == "fr") singular = count == 0 || count == 1;
    else if (code == "zh" || code == "ja") singular = false;
    args.insert(args.begin(), std::to_string(count));
    return tr(singular ? one : many, args);
}

std::string trText(const std::string& english) {
    const Active& current = active();
    if (english.empty() || current.text.empty()) return english;
    const auto found = current.text.find(english);
    if (found != current.text.end()) return found->second;
    Args args;
    for (const auto& pattern : current.patterns) {
        if (!matches(pattern, english, args)) continue;
        if (pattern.literals.front().empty() && pattern.weight < kDistinctLiteral) {
            const bool numbers = std::all_of(args.begin(), args.end(), [](const std::string& value) {
                const bool digits = value.find_first_not_of("0123456789") == std::string::npos;
                return digits;
            });
            if (!numbers) continue;
        }
        return substitute(current.text.at(pattern.english), args);
    }
    return english;
}

}
