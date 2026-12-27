#include "tui_browser.h"
#include "tui_container.h"
#include "../../util/fs_utils.h"
#include "../../util/i18n.h"
#include "../../util/string_utils.h"
#include "../../util/unicode.h"
#include "../../util/user_files.h"
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace glia::app::browser {

namespace fs = std::filesystem;
using glia::util::i18n::mark;
using glia::util::i18n::tr;
using glia::util::i18n::trText;

namespace {
const std::string kEntryLink = "entry:";
const std::string kPlaceLink = "place:";
const std::string kFieldLink = "name";
constexpr int kWidest = 88;
constexpr int kTallest = 24;
constexpr int kPlacesWidth = 18;
constexpr int kWideEnoughForPlaces = 56;
constexpr int kWideEnoughForDates = 44;
constexpr int kSizeWidth = 8;
constexpr int kDateWidth = 10;

bool safeName(const std::string& text) {
    for (size_t at = 0; at < text.size();) {
        const auto point = glia::util::codePointAt(text, at);
        if (!point.valid || point.value == '\t' || glia::util::unsafeToShow(point.value)) return false;
        at += point.size;
    }
    return true;
}

// With what could control the terminal as question marks.
std::string shownName(const std::string& text) {
    std::string out;
    for (size_t at = 0; at < text.size();) {
        const auto point = glia::util::codePointAt(text, at);
        if (!point.valid || point.value == '\t' || glia::util::unsafeToShow(point.value)) out += '?';
        else out += text.substr(at, point.size);
        at += point.size;
    }
    return out;
}

std::string extensionOf(const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0 || name.find_first_of("/\\", dot) != std::string::npos) return "";
    if (name[dot - 1] == '/' || name[dot - 1] == '\\') return "";
    return glia::util::toLower(name.substr(dot));
}

std::string sizeText(std::uintmax_t size) {
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double value = static_cast<double>(size);
    size_t unit = 0;
    while (value >= 1024 && unit + 1 < sizeof(units) / sizeof(units[0])) {
        value /= 1024;
        ++unit;
    }
    std::ostringstream out;
    out << std::fixed << std::setprecision(unit > 0 && value < 10 ? 1 : 0) << value << " " << units[unit];
    return out.str();
}

std::string dateText(long long seconds) {
    const std::time_t when = static_cast<std::time_t>(seconds);
    const std::tm* local = std::localtime(&when);
    std::ostringstream out;
    if (local) out << std::put_time(local, "%Y-%m-%d");
    return out.str();
}

// Looks at an entry without following it where following could reach another computer.
bool inspect(const fs::path& path, Entry& entry) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.wstring().c_str(), GetFileExInfoStandard, &data)) return false;
    entry.folder = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    entry.hidden = (data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
    entry.size = (static_cast<std::uintmax_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    const auto ticks = static_cast<long long>((static_cast<unsigned long long>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                                              data.ftLastWriteTime.dwLowDateTime);
    entry.modified = ticks / 10000000LL - 11644473600LL;  // from 1601
#else
    struct stat data {};
    if (::stat(path.c_str(), &data) != 0 && ::lstat(path.c_str(), &data) != 0) return false;
    entry.folder = S_ISDIR(data.st_mode);
    entry.regular = S_ISREG(data.st_mode);
    entry.size = static_cast<std::uintmax_t>(data.st_size);
    entry.modified = static_cast<long long>(data.st_mtime);
#endif
    entry.known = true;
    return true;
}

fs::path tidy(const fs::path& path) {
    fs::path out = path.lexically_normal();
    out.make_preferred();
    if (!out.has_filename() && out.has_relative_path()) out = out.parent_path();
    return out;
}
}

Listing HostFiles::list(const std::string& folder) {
    Listing listing;
    listing.folder = folder;
    try {
        const fs::path directory(folder);
        std::error_code error;
        if (!fs::is_directory(directory, error)) {
            listing.problem = mark("No such folder");
            return listing;
        }
        error.clear();
        fs::directory_iterator it(directory, error);
        if (error) {
            listing.problem = mark("Unable to list the folder");
            return listing;
        }
        for (const fs::directory_iterator end; it != end; it.increment(error)) {
            if (error) break;
            if (listing.entries.size() >= kMostEntries) {
                listing.more = true;
                break;
            }
            Entry entry;
            try {
                entry.name = it->path().filename().string();
            } catch (const std::exception&) {
                entry.name = "?\t";  // a name that has no UTF-8, which can be listed but not taken
            }
            if (!inspect(it->path(), entry)) entry.known = false;
            entry.hidden = entry.hidden || entry.name[0] == '.';
            listing.entries.push_back(std::move(entry));
        }
        if (error) listing.problem = mark("Unable to list the folder");
    } catch (const std::exception&) {
        listing.problem = mark("Unable to list the folder");
    }
    return listing;
}

Kind HostFiles::kind(const std::string& path) {
    std::error_code error;
    const auto status = fs::status(fs::path(path), error);
    if (error || !fs::exists(status)) return Kind::None;
    if (fs::is_directory(status)) return Kind::Folder;
    return fs::is_regular_file(status) ? Kind::File : Kind::Other;
}

std::string HostFiles::resolve(const std::string& folder, const std::string& typed) {
    const fs::path entered(glia::util::expandUser(typed));
    fs::path full = entered.is_absolute() || entered.has_root_directory() ? entered : fs::path(folder) / entered;
    std::error_code error;
    if (!full.is_absolute()) {
        const fs::path absolute = fs::absolute(full, error);
        if (!error) full = absolute;
    }
    return tidy(full).string();
}

bool HostFiles::isPath(const std::string& typed) const {
    if (typed.empty()) return false;
#ifdef _WIN32
    if (typed.find('\\') != std::string::npos || (typed.size() > 1 && typed[1] == ':')) return true;
#endif
    return typed[0] == '~' || typed == "." || typed == ".." || typed.find('/') != std::string::npos;
}

std::string HostFiles::parent(const std::string& path) const {
    const fs::path here = tidy(fs::path(path));
    if (!here.has_relative_path()) return here.string();  // a root
    return tidy(here.parent_path()).string();
}

std::vector<std::string> HostFiles::roots() {
    std::vector<std::string> list;
#ifdef _WIN32
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (drives & (1u << i)) list.push_back(std::string(1, static_cast<char>('A' + i)) + ":\\");
    }
#else
    list.emplace_back("/");
#endif
    return list;
}

ContainerFiles::ContainerFiles(const ContainerWorkspace& workspace) : m_workspace(workspace) {}

Listing ContainerFiles::list(const std::string& folder) {
    Listing listing;
    listing.folder = folder;
    std::vector<std::pair<bool, std::string>> found;
    std::string here;
    listing.problem = m_workspace.listFolder(folder, kMostEntries + 1, m_home, here, found);
    if (!listing.problem.empty()) return listing;
    listing.folder = here;
    for (const auto& [isFolder, name] : found) {
        if (listing.entries.size() >= kMostEntries) {
            listing.more = true;
            break;
        }
        Entry entry;
        entry.name = name;
        entry.folder = isFolder;
        entry.hidden = !name.empty() && name[0] == '.';
        listing.entries.push_back(std::move(entry));
    }
    return listing;
}

Kind ContainerFiles::kind(const std::string& path) {
    if (list(path).problem.empty()) return Kind::Folder;
    const std::string name = path.substr(path.rfind('/') + 1);
    for (const auto& entry : list(parent(path)).entries) {
        if (entry.name == name) return entry.folder ? Kind::Folder : Kind::File;
    }
    return Kind::None;
}

std::string ContainerFiles::resolve(const std::string& folder, const std::string& typed) {
    std::string full = typed;
    if (typed == "~" || glia::util::startsWith(typed, "~/")) full = m_home + typed.substr(1);
    else if (typed.empty() || typed[0] != '/') full = folder + "/" + typed;

    std::vector<std::string> kept;
    std::istringstream in(full);
    for (std::string part; std::getline(in, part, '/');) {
        if (part == "..") {
            if (!kept.empty()) kept.pop_back();
        } else if (!part.empty() && part != ".") {
            kept.push_back(part);
        }
    }
    std::string path;
    for (const auto& part : kept) path += "/" + part;
    return path.empty() ? "/" : path;
}

bool ContainerFiles::isPath(const std::string& typed) const {
    if (typed.empty()) return false;
    return typed[0] == '~' || typed == "." || typed == ".." || typed.find('/') != std::string::npos;
}

std::string ContainerFiles::parent(const std::string& path) const {
    if (path.empty()) return path;
    const size_t slash = path.rfind('/');
    if (slash == std::string::npos) return path;
    return slash == 0 ? "/" : path.substr(0, slash);
}

Browser::Browser(Source& source, Request request) : m_source(source), m_request(std::move(request)) {
    const bool names = m_request.mode != Mode::Open;
    if (names) m_text = m_request.name;
    m_cursor = m_text.size();
    m_typed = names;
    go(m_request.folder, m_request.name);
    if (m_listing.problem.empty() || m_request.otherwise == m_request.folder) return;
    m_listing = Listing();
    go(m_request.otherwise);
}

const std::optional<std::string>& Browser::chosen() const {
    const auto& result = m_chosen;
    return result;
}

bool Browser::go(const std::string& folder, const std::string& select) {
    Listing next = m_source.list(folder);
    if (!next.problem.empty() && m_request.creatable.count(folder) > 0 && m_source.kind(folder) == Kind::None) {
        next.problem.clear();  // it is empty until something is saved there
    }
    if (!next.problem.empty() && !m_listing.folder.empty()) {
        m_note = next.problem;  // and what is shown stays
        return false;
    }
    std::sort(next.entries.begin(), next.entries.end(), [](const Entry& a, const Entry& b) {
        const std::string first = glia::util::toLower(a.name);
        const std::string second = glia::util::toLower(b.name);
        const bool before = a.folder != b.folder ? a.folder : first != second ? first < second : a.name < b.name;
        return before;
    });
    m_note = next.problem;
    m_listing = std::move(next);
    m_replacing.clear();
    m_first = 0;
    refilter(select);
    return true;
}

void Browser::refilter(const std::string& select) {
    m_shown.clear();
    m_clicked = -1;
    const bool narrows = m_request.mode == Mode::Open && !m_text.empty() && !m_source.isPath(m_text);
    const std::string wanted = narrows ? glia::util::toLower(m_text) : "";
    if (!narrows) {
        if (m_request.takesFolders && !m_listing.folder.empty()) m_shown.push_back({kHere, true});
        if (!m_listing.folder.empty() && m_source.parent(m_listing.folder) != m_listing.folder) m_shown.push_back({kUp, true});
    }
    const int fixed = static_cast<int>(m_shown.size());
    int exact = -1;
    int prefix = -1;
    int file = -1;
    for (size_t i = 0; i < m_listing.entries.size(); ++i) {
        const Entry& entry = m_listing.entries[i];
        const std::string lower = glia::util::toLower(entry.name);
        const bool named = !select.empty() && entry.name == select;
        if (narrows && lower.find(wanted) == std::string::npos) continue;
        if (!m_all && !named) {
            if (entry.hidden && !(narrows && wanted[0] == '.')) continue;
            const auto& types = m_request.extensions;
            const bool listed = entry.folder || types.empty() ||
                                std::find(types.begin(), types.end(), extensionOf(entry.name)) != types.end();
            if (!listed) continue;
        }
        const int at = static_cast<int>(m_shown.size());
        if (named || (narrows && lower == wanted)) exact = at;
        if (narrows && prefix < 0 && glia::util::startsWith(lower, wanted)) prefix = at;
        if (file < 0 && !entry.folder) file = at;
        m_shown.push_back({static_cast<int>(i), entry.folder});
    }
    const int count = static_cast<int>(m_shown.size());
    if (exact >= 0) m_selected = exact;
    else if (prefix >= 0) m_selected = prefix;
    else if (file >= 0) m_selected = file;
    else m_selected = count > fixed ? fixed : count > 0 ? 0 : -1;
    if (m_selected < m_first) m_first = 0;
}

const Entry* Browser::entryAt(int shown) const {
    if (shown < 0 || shown >= static_cast<int>(m_shown.size())) return nullptr;
    const int at = m_shown[static_cast<size_t>(shown)].entry;
    if (at < 0) return nullptr;
    return &m_listing.entries[static_cast<size_t>(at)];
}

std::string Browser::pathOf(const Entry& entry) {
    // The name is joined as it is, as it can begin with ~.
    const std::string path = m_source.resolve(m_listing.folder, "./" + entry.name);
    return path;
}

void Browser::selectedChanged() {
    m_note.clear();
    m_replacing.clear();
    m_typed = false;
    if (m_request.mode == Mode::Open) return;
    const Entry* entry = entryAt(m_selected);
    if (!entry || entry->folder || !safeName(entry->name)) return;
    m_text = entry->name;
    m_cursor = m_text.size();
}

void Browser::edited() {
    m_inPlaces = false;
    m_note.clear();
    m_replacing.clear();
    m_clicked = -1;
    m_typed = m_request.mode != Mode::Open || m_source.isPath(m_text);
    if (m_request.mode == Mode::Open) refilter();
}

void Browser::move(int rows) {
    if (m_inPlaces) {
        const int count = static_cast<int>(m_request.places.size());
        m_place = std::max(0, std::min(count - 1, m_place + rows));
        return;
    }
    const int count = static_cast<int>(m_shown.size());
    if (count == 0) return;
    m_selected = std::max(0, std::min(count - 1, (m_selected < 0 ? 0 : m_selected) + rows));
    m_clicked = -1;
    selectedChanged();
}

std::string Browser::saveTarget(std::string& problem) {
    problem.clear();
    const std::string typed = glia::util::trim(m_text);
    if (typed.empty() || !safeName(typed)) {
        problem = typed.empty() ? mark("Enter a name") : mark("The name has characters that can't be used");
        return "";
    }
    const std::string added = m_request.extensions.empty() ? "" : m_request.extensions.front();
    if (m_source.isPath(typed)) {
        std::string path = m_source.resolve(m_listing.folder, typed);
        const bool folder = typed.back() == '/' || typed == "." || typed == ".." || typed == "~";
        if (!folder && m_request.mode == Mode::Save && extensionOf(typed).empty()) path += added;
        return path;
    }
    bool exact = m_request.mode != Mode::Save || added.empty();
    for (const auto& entry : m_listing.entries) exact = exact || entry.name == typed;
    const auto& types = m_request.extensions;
    exact = exact || std::find(types.begin(), types.end(), extensionOf(typed)) != types.end();
    if (exact) return m_source.resolve(m_listing.folder, typed);
    const fs::path named = glia::util::namedFile(fs::path(m_listing.folder), added, typed, problem);
    return problem.empty() ? named.string() : "";
}

bool Browser::take(const std::string& path, Kind kind) {
    if (!safeName(path)) {
        m_note = mark("The name has characters that can't be used");
        return true;
    }
    if (kind == Kind::Other) {
        m_note = mark("This isn't a regular file");
        return true;
    }
    if (kind == Kind::None) {
        if (m_request.mode == Mode::Open) {
            m_note = mark("No such file");
            return true;
        }
        const std::string folder = m_source.parent(path);
        if (m_request.creatable.count(folder) == 0 && m_source.kind(folder) != Kind::Folder) {
            m_note = mark("No such folder");
            return true;
        }
    } else if (m_request.mode == Mode::Save && m_request.confirmsReplace && m_replacing != path) {
        m_replacing = path;
        return true;
    }
    m_chosen = path;
    return false;
}

bool Browser::acceptText() {
    if (m_request.mode == Mode::Open) {
        const std::string typed = glia::util::trim(m_text);
        if (typed.empty()) return true;
        std::string path = m_source.resolve(m_listing.folder, typed);
        Kind kind = m_source.kind(path);
        if (kind == Kind::None) {
            for (const auto& extension : m_request.extensions) {
                if (m_source.kind(path + extension) != Kind::File) continue;
                path += extension;
                kind = Kind::File;
                break;
            }
        }
        if (kind != Kind::Folder) return take(path, kind);
        m_text.clear();
        m_cursor = 0;
        m_typed = false;
        go(path);
        return true;
    }
    const std::string typed = glia::util::trim(m_text);
    if (!typed.empty() && m_source.isPath(typed)) {
        const std::string path = m_source.resolve(m_listing.folder, typed);
        if (m_source.kind(path) == Kind::Folder) {
            if (go(path)) {
                m_text.clear();
                m_cursor = 0;
            }
            return true;
        }
    }
    std::string problem;
    const std::string target = saveTarget(problem);
    if (!problem.empty()) {
        m_note = problem;
        return true;
    }
    const Kind kind = m_source.kind(target);
    if (kind != Kind::Folder) return take(target, kind);
    if (go(target)) {
        m_text.clear();
        m_cursor = 0;
    }
    return true;
}

bool Browser::activate() {
    if (m_inPlaces && !m_request.places.empty()) {
        const Place place = m_request.places[static_cast<size_t>(m_place)];
        if (place.file) return take(place.path, m_source.kind(place.path));
        if (m_request.mode == Mode::Open) {
            m_text.clear();
            m_cursor = 0;
        }
        if (go(place.path)) {
            m_inPlaces = false;
            m_typed = m_request.mode != Mode::Open && !m_text.empty();
        }
        return true;
    }
    if (m_typed || m_selected < 0) return acceptText();

    const int at = m_shown[static_cast<size_t>(m_selected)].entry;
    if (at == kHere) return take(m_listing.folder, Kind::Folder);
    if (at == kUp) {
        const std::string from = m_listing.folder;
        const std::string up = m_source.parent(from);
        // Its row is highlighted in the parent, as that is where it came from.
        std::string name = from.substr(up.size());
        while (!name.empty() && (name.front() == '/' || name.front() == '\\')) name.erase(0, 1);
        go(up, name);
        return true;
    }
    const Entry entry = m_listing.entries[static_cast<size_t>(at)];
    if (!safeName(entry.name)) {
        m_note = mark("The name has characters that can't be used");
        return true;
    }
    const std::string path = pathOf(entry);
    if (!entry.folder) return take(path, entry.regular ? Kind::File : Kind::Other);
    if (m_request.mode == Mode::Open) {
        m_text.clear();
        m_cursor = 0;
    }
    if (go(path)) m_typed = m_request.mode != Mode::Open && !m_text.empty();
    return true;
}

bool Browser::handle(const Screen::ModalKey& key) {
    using Kind_ = Screen::ModalKey::Kind;
    const bool textEmpty = m_text.empty();
    switch (key.kind) {
        case Kind_::Text:
            m_text.insert(m_cursor, key.text);
            m_cursor += key.text.size();
            edited();
            break;
        case Kind_::Enter:
            return activate();
        case Kind_::Backspace:
            if (textEmpty) {
                const std::string from = m_listing.folder;
                const std::string up = m_source.parent(from);
                if (up != from) go(up);
                break;
            }
            if (m_cursor > 0) {
                const size_t start = glia::util::previousCluster(m_text, m_cursor);
                m_text.erase(start, m_cursor - start);
                m_cursor = start;
                edited();
            }
            break;
        case Kind_::Delete:
            if (m_cursor < m_text.size()) {
                m_text.erase(m_cursor, glia::util::nextCluster(m_text, m_cursor) - m_cursor);
                edited();
            }
            break;
        case Kind_::EraseLine:
            m_text.clear();
            m_cursor = 0;
            edited();
            break;
        case Kind_::Left:
            if (!textEmpty) {
                m_cursor = glia::util::previousCluster(m_text, m_cursor);
            } else {
                const std::string from = m_listing.folder;
                const std::string up = m_source.parent(from);
                if (up != from) go(up);
            }
            break;
        case Kind_::Right:
            if (!textEmpty) {
                m_cursor = glia::util::nextCluster(m_text, m_cursor);
            } else if (!m_inPlaces) {
                const Entry* entry = entryAt(m_selected);
                if (entry && entry->folder) {
                    m_typed = false;
                    return activate();
                }
            }
            break;
        case Kind_::Up: move(-1); break;
        case Kind_::Down: move(1); break;
        case Kind_::WheelUp: move(-3); break;
        case Kind_::WheelDown: move(3); break;
        case Kind_::PageUp: move(-m_listRows); break;
        case Kind_::PageDown: move(m_listRows); break;
        case Kind_::Home: move(-static_cast<int>(kMostEntries) * 2); break;
        case Kind_::End: move(static_cast<int>(kMostEntries) * 2); break;
        case Kind_::Tab:
            if (!m_request.places.empty()) m_inPlaces = !m_inPlaces;
            break;
        case Kind_::ShowAll: {
            m_all = !m_all;
            const Entry* entry = entryAt(m_selected);
            const std::string kept = entry ? entry->name : "";
            refilter(kept);
            break;
        }
        case Kind_::Click: {
            const std::string& input = key.input;
            if (input == "Esc") return false;
            if (input == "Enter") return activate();
            if (input == "Ctrl+T") {
                m_all = !m_all;
                refilter();
            } else if (input == kFieldLink) {
                m_inPlaces = false;
            } else if (glia::util::startsWith(input, kPlaceLink)) {
                m_place = std::atoi(input.c_str() + kPlaceLink.size());
                m_inPlaces = m_place >= 0 && m_place < static_cast<int>(m_request.places.size());
                if (m_inPlaces) return activate();
                m_place = 0;
            } else if (glia::util::startsWith(input, kEntryLink)) {
                const int at = std::atoi(input.c_str() + kEntryLink.size());
                if (at < 0 || at >= static_cast<int>(m_shown.size())) break;
                m_inPlaces = false;
                const bool again = at == m_clicked && at == m_selected && !m_typed;
                m_selected = at;
                if (again) return activate();
                selectedChanged();
                m_clicked = at;
            }
            break;
        }
    }
    return true;
}

bool Browser::showsPlace() const {
    const bool shows = m_inPlaces && !m_request.places.empty();
    return shows;
}

std::string Browser::help() const {
    if (showsPlace()) return tr("Enter goes to the place, Tab returns to the files.");
    if (m_request.mode == Mode::Open) return tr("Type to narrow the list or enter a path. Tab shows places, Esc cancels.");
    return tr("Type a name or a path. Tab shows places, Esc cancels.");
}

Popup Browser::popup(const Style& style, int columns, int rows) {
    const int width = std::max(8, std::min(kWidest, columns));
    const int height = std::max(2, std::min(kTallest, rows));
    const bool showsPath = height >= 4;
    const bool showsNote = height >= 5;
    const bool showsHeading = height >= 9;
    const bool gaps = height >= 13;
    const int around = 1 + showsPath + showsNote + showsHeading + (gaps ? 2 : 0);
    m_listRows = std::max(1, height - around);

    const bool hasPlaces = !m_request.places.empty();
    const bool beside = hasPlaces && width >= kWideEnoughForPlaces;
    const bool placesOnly = !beside && showsPlace();
    const int listWidth = beside ? width - kPlacesWidth - 2 : width;
    const bool dates = listWidth >= kWideEnoughForDates &&
                       std::any_of(m_listing.entries.begin(), m_listing.entries.end(), [](const Entry& entry) {
                           const bool known = entry.known;
                           return known;
                       });
    const int nameWidth = dates ? listWidth - kSizeWidth - kDateWidth - 3 : listWidth;

    m_first = std::max(m_selected - m_listRows + 1, std::min(m_first, std::max(0, m_selected)));
    m_first = std::max(0, std::min(m_first, static_cast<int>(m_shown.size()) - m_listRows));
    m_placeFirst = std::max(m_place - m_listRows + 1, std::min(m_placeFirst, m_place));

    const auto placeCell = [&](int row, int cellWidth) {
        const int at = m_placeFirst + row;
        if (at >= static_cast<int>(m_request.places.size())) return std::string(static_cast<size_t>(cellWidth), ' ');
        const Place& place = m_request.places[static_cast<size_t>(at)];
        const std::string text = padText(fitText(" " + shownName(place.label), cellWidth), cellWidth);
        const bool selected = m_inPlaces && at == m_place;
        return link(kPlaceLink + std::to_string(at), "", selected ? style.paint(&Theme::highlight, text) : text);
    };
    const auto listCell = [&](int row) {
        const int at = m_first + row;
        if (at >= static_cast<int>(m_shown.size())) {
            const bool only = row == 0 && m_shown.empty();
            const std::string empty = only ? fitText(tr("Nothing here matches."), listWidth) : "";
            return padText(style.paint(&Theme::dim, empty), listWidth);
        }
        const Shown& shown = m_shown[static_cast<size_t>(at)];
        const Entry* entry = entryAt(at);
        const std::string separator = "/";
        std::string name;
        if (shown.entry == kUp) name = ".." + separator;
        else if (shown.entry == kHere) name = tr("(this folder)");
        else name = shownName(entry->name) + (shown.folder ? separator : "");
        std::string text = padText(fitText(" " + name, nameWidth), nameWidth);
        if (dates) {
            const bool known = entry && entry->known;
            const std::string size = known && !shown.folder ? sizeText(entry->size) : "";
            text += " " + std::string(static_cast<size_t>(std::max(0, kSizeWidth - displayWidth(size))), ' ') + size +
                    "  " + padText(known ? dateText(entry->modified) : "", kDateWidth);
        }
        text = padText(fitText(text, listWidth), listWidth);
        const bool usable = !entry || (safeName(entry->name) && (shown.folder || entry->regular));
        const bool lit = at == m_selected && !m_inPlaces && !m_typed;
        const std::string painted = lit ? style.paint(&Theme::highlight, text)
                                    : !usable ? style.paint(&Theme::dim, text)
                                    : shown.folder ? style.paint(&Theme::header, text) : text;
        return link(kEntryLink + std::to_string(at), "", painted);
    };

    std::vector<std::string> body;
    if (showsPath) {
        const std::string folder = m_listing.folder.empty() ? m_request.folder : m_listing.folder;
        body.push_back(style.paint(&Theme::header, padText(fitStart(shownName(folder), width), width)));
    }
    if (gaps) body.emplace_back();
    if (showsHeading) {
        std::string heading;
        if (beside) heading = padText(fitText(" " + tr("Places"), kPlacesWidth), kPlacesWidth + 2);
        if (placesOnly) {
            heading += fitText(" " + tr("Places"), listWidth);
        } else {
            heading += padText(fitText(" " + tr("Name"), nameWidth), nameWidth);
            if (dates) {
                const std::string size = fitText(tr("Size"), kSizeWidth);
                heading += " " + std::string(static_cast<size_t>(std::max(0, kSizeWidth - displayWidth(size))), ' ') + size +
                           "  " + padText(fitText(tr("Date"), kDateWidth), kDateWidth);
            }
        }
        body.push_back(style.paint(&Theme::dim, heading));
    }
    for (int row = 0; row < m_listRows; ++row) {
        if (placesOnly) body.push_back(placeCell(row, width));
        else if (beside) body.push_back(placeCell(row, kPlacesWidth) + "  " + listCell(row));
        else body.push_back(listCell(row));
    }
    if (gaps) body.emplace_back();
    if (showsNote) {
        std::string note;
        if (!m_replacing.empty()) {
            note = style.paint(&Theme::warning, fitText(tr("It exists. Enter again replaces it."), width));
        } else if (!m_note.empty()) {
            note = style.paint(&Theme::warning, fitText(trText(shownName(m_note)), width));
        } else if (m_request.mode != Mode::Open && !m_text.empty()) {
            std::string problem;
            const std::string target = saveTarget(problem);
            note = problem.empty() ? style.paint(&Theme::dim, fitStart(shownName(target), width))
                                   : style.paint(&Theme::warning, fitText(trText(problem), width));
        } else if (m_listing.more) {
            note = style.paint(&Theme::warning, fitText(tr("Only the first {0} are listed.", {std::to_string(kMostEntries)}), width));
        } else if (m_selected >= 0 && m_first + m_listRows < static_cast<int>(m_shown.size())) {
            note = style.paint(&Theme::dim, fitText(tr("{0} of {1}", {std::to_string(m_selected + 1), std::to_string(m_shown.size())}), width));
        }
        body.push_back(padText(note, width));
    }
    const std::string label = fitText(m_request.mode == Mode::Open ? tr("Find:") : tr("Name:"), std::max(1, width / 3)) + " ";
    const int room = std::max(2, width - displayWidth(label) - 1);
    std::string before = shownName(m_text.substr(0, m_cursor));
    // The end of what is before the cursor stays in view.
    while (displayWidth(before) > room - 1 && !before.empty()) before.erase(0, glia::util::nextCluster(before, 0));
    const std::string after = shownName(m_text.substr(m_cursor));
    const int afterRoom = room - displayWidth(before);
    const std::string tail = after.substr(0, glia::util::byteAtColumn(after, afterRoom));
    body.push_back(link(kFieldLink, "", style.paint(&Theme::header, label) +
                                            style.paint(&Theme::field, padText(" " + before + kCursorMark + tail, room + 1))));

    Popup popup;
    popup.title = m_request.title;
    for (const auto& line : body) popup.body += (line.empty() ? " " : line) + "\n";
    const PopupButton cancel{"Esc", tr("Cancel"), "", false};
    const PopupButton all{"Ctrl+T", m_all ? tr("Show fewer") : tr("Show all"), "", false};
    const PopupButton action{"Enter", m_request.action, "", true};
    int buttons = 4;
    for (const auto* button : {&cancel, &all, &action}) buttons += displayWidth(button->key) + displayWidth(button->label) + 3;
    // Ctrl+T still works where there is no room for its button.
    if (buttons - 2 <= width) popup.buttons = {cancel, all, action};
    else popup.buttons = {cancel, action};
    return popup;
}

std::optional<std::string> browse(Screen& screen, Source& source, Request request) {
    Browser state(source, std::move(request));
    const Style style = screen.style();
    const Frame under = screen.page();
    screen.modal(
        [&] {
            Frame frame = under;
            frame.popup = state.popup(style, screen.popupColumns(), screen.popupRows());
            frame.fields.clear();
            frame.help = state.help();
            return frame;
        },
        [&](const Screen::ModalKey& key) {
            const bool more = state.handle(key);
            return more;
        });
    return state.chosen();
}

}
