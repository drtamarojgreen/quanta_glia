#include "tui_taskbox.h"
#include "../../util/app_files.h"
#include "tui_planning.h"
#include "../glia_workflow_cmds.h"
#include "../../util/i18n.h"
#include "../../util/string_utils.h"
#include "../../util/unicode.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <system_error>

namespace glia::app {

using glia::util::i18n::tr;
using glia::util::trim;

namespace fs = std::filesystem;

namespace {

constexpr long long kMinutesPerHour = 60;
constexpr long long kMinutesPerDay = 24 * 60;
constexpr long long kMostColumnsPerUnit = 8;
constexpr long long kMostColumnsPerStep = 8;   // when zoomed in
constexpr long long kMostUnitsPerColumn = 100000;
constexpr int kMostZoom = 8;
constexpr int kLabelGap = 1;

std::tm brokenDown(long long minutes, bool utc) {
    const std::time_t when = static_cast<std::time_t>(minutes * 60);
    std::tm out{};
#ifdef _WIN32
    if (utc) gmtime_s(&out, &when);
    else localtime_s(&out, &when);
#else
    if (utc) gmtime_r(&when, &out);
    else localtime_r(&when, &out);
#endif
    return out;
}

// Days since 1970-01-01 of a date in the proleptic Gregorian calendar.
long long daysFromCivil(long long year, long long month, long long day) {
    year -= month <= 2 ? 1 : 0;
    const long long era = (year >= 0 ? year : year - 399) / 400;
    const long long yearOfEra = year - era * 400;
    const long long dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const long long dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    const long long days = era * 146097 + dayOfEra - 719468;
    return days;
}

int daysInMonth(int year, int month) {
    static const int lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    const int days = month == 2 && leap ? 29 : lengths[month - 1];
    return days;
}

bool minutesFrom(int year, int month, int day, int hour, int minute, bool utc, long long& out) {
    if (month < 1 || month > 12 || day < 1 || day > daysInMonth(year, month)) return false;
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return false;
    if (utc) {
        out = daysFromCivil(year, month, day) * kMinutesPerDay + hour * kMinutesPerHour + minute;
        return true;
    }
    std::tm local{};
    local.tm_year = year - 1900;
    local.tm_mon = month - 1;
    local.tm_mday = day;
    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_isdst = -1;
    const std::time_t when = std::mktime(&local);
    if (when == static_cast<std::time_t>(-1)) return false;
    out = static_cast<long long>(when) / 60;
    return true;
}

// Whether all of text matches the format, which ends with %n.
template <typename... Values>
bool scansWhole(const std::string& text, const char* format, int count, Values*... values) {
    int used = -1;
    const int found = std::sscanf(text.c_str(), format, values..., &used);
    const bool whole = found == count && used == static_cast<int>(text.size());
    return whole;
}

long long floorDiv(long long a, long long b) {
    long long q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}

long long ceilDiv(long long a, long long b) {
    const long long q = -floorDiv(-a, b);
    return q;
}

long long roundDiv(long long a, long long b) {
    const long long half = b / 2;
    const long long q = a >= 0 ? (a + half) / b : -((-a + half) / b);
    return q;
}

std::string formatTm(const std::tm& when, const char* format) {
    char text[32] = {};
    std::strftime(text, sizeof(text), format, &when);
    return text;
}

std::string withoutControls(const std::string& text) {
    std::string out;
    for (char c : text) out += (c == '\t' || c == '\n' || c == '\r') ? ' ' : c;
    const std::string cleaned = trim(out);
    return cleaned;
}

bool parseId(const std::string& text, int& out) {
    if (text.empty() || text.size() > 9) return false;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
    }
    out = std::stoi(text);
    return out > 0;
}

bool parseNumber(const std::string& text, long long& out) {
    if (text.empty() || text.size() > 18) return false;
    size_t at = text[0] == '-' ? 1 : 0;
    if (at == text.size()) return false;
    for (; at < text.size(); ++at) {
        if (text[at] < '0' || text[at] > '9') return false;
    }
    out = std::stoll(text);
    return true;
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> fields;
    size_t start = 0;
    while (true) {
        const size_t tab = line.find('\t', start);
        fields.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
        if (tab == std::string::npos) break;
        start = tab + 1;
    }
    return fields;
}

// Steps between the labels of the timeline, in minutes, from the finest.
const std::vector<long long>& labelSteps() {
    static const std::vector<long long> steps = {1, 2, 5, 10, 15, 30, 60, 120, 180, 240, 360, 720, 1440, 2880, 10080,
                                                 20160, 40320, 80640, 131040, 262080, 524160};
    return steps;
}

}  // namespace

// ----------------------------------------------------------------- units ---

std::string Taskbox::defaultFilePath() {
    const std::string path = (fs::path(GliaPaths::workflowDir()) / "taskbox.tasks").string();
    return path;
}

long long Taskbox::unitMinutes(TimeUnit unit) {
    const long long minutes = unit == TimeUnit::Minutes ? 1 : unit == TimeUnit::Hours ? kMinutesPerHour : kMinutesPerDay;
    return minutes;
}

std::string Taskbox::unitName(TimeUnit unit) {
    const std::string name = unit == TimeUnit::Minutes ? "minutes" : unit == TimeUnit::Hours ? "hours" : "days";
    return name;
}

bool Taskbox::parseUnit(const std::string& text, TimeUnit& out) {
    const std::string name = glia::util::toLower(trim(text));
    if (name == "m" || name == "min" || name == "minute" || name == "minutes") out = TimeUnit::Minutes;
    else if (name == "h" || name == "hour" || name == "hours") out = TimeUnit::Hours;
    else if (name == "d" || name == "day" || name == "days") out = TimeUnit::Days;
    else return false;
    return true;
}

long long Taskbox::nowMinutes() {
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    return static_cast<long long>(seconds) / 60;
}

long long Taskbox::floorToUnit(long long minutes, TimeUnit unit, bool utc) {
    if (unit == TimeUnit::Minutes) return minutes;
    const std::tm when = brokenDown(minutes, utc);
    const long long into = unit == TimeUnit::Hours ? when.tm_min : when.tm_hour * kMinutesPerHour + when.tm_min;
    return minutes - into;
}

// ----------------------------------------------------------------- times ---

bool Taskbox::parseDuration(const std::string& text, TimeUnit unit, long long& outMinutes) {
    const std::string value = glia::util::toLower(trim(text));
    if (value.empty()) return false;
    if (value.find_first_not_of("0123456789.") == std::string::npos) {
        if (std::count(value.begin(), value.end(), '.') > 1 || value == ".") return false;
        const double units = std::stod(value);
        const long long minutes = static_cast<long long>(std::llround(units * static_cast<double>(unitMinutes(unit))));
        if (minutes <= 0) return false;
        outMinutes = minutes;
        return true;
    }
    long long total = 0;
    size_t at = 0;
    while (at < value.size()) {
        while (at < value.size() && value[at] == ' ') ++at;
        if (at == value.size()) break;
        const size_t digits = value.find_first_not_of("0123456789", at);
        if (digits == at || digits == std::string::npos) return false;
        const long long amount = std::stoll(value.substr(at, std::min<size_t>(digits - at, 9)));
        const char suffix = value[digits];
        if (suffix == 'm') total += amount;
        else if (suffix == 'h') total += amount * kMinutesPerHour;
        else if (suffix == 'd') total += amount * kMinutesPerDay;
        else if (suffix == 'w') total += amount * 7 * kMinutesPerDay;
        else return false;
        at = digits + 1;
        // "min", "hr" and the like are read as their first letter.
        while (at < value.size() && value[at] >= 'a' && value[at] <= 'z') ++at;
    }
    if (total <= 0) return false;
    outMinutes = total;
    return true;
}

bool Taskbox::parseStart(const std::string& text, TimeUnit unit, bool utc, long long now, long long& out) {
    const std::string value = glia::util::toLower(trim(text));
    if (value.empty()) return false;
    if (value == "now") {
        out = now;
        return true;
    }
    if (value[0] == '+' || value[0] == '-') {
        long long minutes = 0;
        if (!parseDuration(value.substr(1), unit, minutes)) return false;
        out = floorToUnit(now, unit, utc) + (value[0] == '+' ? minutes : -minutes);
        return true;
    }
    const std::tm today = brokenDown(now, utc);
    const int thisYear = today.tm_year + 1900;
    int a = 0, b = 0, c = 0, d = 0, e = 0;
    if (scansWhole(value, "%d-%d-%d %d:%d%n", 5, &a, &b, &c, &d, &e)) return minutesFrom(a, b, c, d, e, utc, out);
    if (scansWhole(value, "%d-%d-%d%n", 3, &a, &b, &c)) return minutesFrom(a, b, c, 0, 0, utc, out);
    if (scansWhole(value, "%d-%d %d:%d%n", 4, &a, &b, &c, &d)) return minutesFrom(thisYear, a, b, c, d, utc, out);
    if (scansWhole(value, "%d-%d%n", 2, &a, &b)) return minutesFrom(thisYear, a, b, 0, 0, utc, out);
    const bool timeToday = scansWhole(value, "%d:%d%n", 2, &a, &b);
    return timeToday && minutesFrom(thisYear, today.tm_mon + 1, today.tm_mday, a, b, utc, out);
}

std::string Taskbox::formatTime(long long minutes, TimeUnit unit, bool utc) {
    const std::tm when = brokenDown(minutes, utc);
    const std::tm now = brokenDown(nowMinutes(), utc);
    const bool thisYear = when.tm_year == now.tm_year;
    const char* format = unit == TimeUnit::Days ? (thisYear ? "%m-%d" : "%Y-%m-%d")
                                                : (thisYear ? "%m-%d %H:%M" : "%Y-%m-%d %H:%M");
    return formatTm(when, format);
}

std::string Taskbox::formatDuration(long long minutes) {
    if (minutes <= 0) return "0m";
    const long long days = minutes / kMinutesPerDay;
    const long long hours = (minutes % kMinutesPerDay) / kMinutesPerHour;
    const long long rest = minutes % kMinutesPerHour;
    std::string text;
    if (days > 0) text += std::to_string(days) + "d";
    if (hours > 0) text += (text.empty() ? "" : " ") + std::to_string(hours) + "h";
    if (rest > 0) text += (text.empty() ? "" : " ") + std::to_string(rest) + "m";
    return text;
}

std::string Taskbox::frameText(const TimedTask& task, TimeUnit unit, bool utc) {
    const std::string arrow = " .. ";
    const std::string from = formatTime(task.start, unit, utc);
    if (unit == TimeUnit::Days) {
        // The last day that the task takes, rather than the one after it.
        const std::string last = formatTime(std::max(task.start, task.end - 1), unit, utc);
        const std::string frame = last == from ? from : from + arrow + last;
        return frame;
    }
    const std::tm start = brokenDown(task.start, utc);
    const std::tm end = brokenDown(task.end, utc);
    const bool sameDay = start.tm_year == end.tm_year && start.tm_yday == end.tm_yday;
    const std::string frame = from + arrow + (sameDay ? formatTm(end, "%H:%M") : formatTime(task.end, unit, utc));
    return frame;
}

std::string Taskbox::taskText(const std::string& line) {
    std::string text = withoutControls(line);
    while (!text.empty() && text[0] == '#') text.erase(0, 1);
    text = trim(text);
    if (text.size() >= 2 && (text[0] == '-' || text[0] == '*' || text[0] == '+') && text[1] == ' ') text = trim(text.substr(2));
    size_t digits = 0;
    while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') ++digits;
    if (digits > 0 && digits + 1 < text.size() && (text[digits] == '.' || text[digits] == ')') && text[digits + 1] == ' ') {
        text = trim(text.substr(digits + 2));
    }
    if (text.size() >= 3 && text[0] == '[' && text[2] == ']' && (text[1] == ' ' || text[1] == 'x' || text[1] == 'X')) {
        text = trim(text.substr(3));
    }
    return text;
}

// ----------------------------------------------------------------- store ---

bool Taskbox::load(const std::string& path) {
    m_path = path.empty() ? fs::path(defaultFilePath()) : fs::path(path);
    m_tasks.clear();
    m_status.clear();
    // From TissDB while its plugin keeps glia's own files.
    std::string content;
    bool exists = false;
    const std::string problem = glia::util::appfiles::read(m_path, content, exists);
    if (!problem.empty()) {
        m_status = problem;
        return false;
    }
    if (!exists) {
        m_loadedAt.clear();
        m_selected = 0;
        return true;
    }
    std::istringstream in(content);
    int skipped = 0;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const auto fields = splitTabs(line);
        TimeUnit unit = m_unit;
        if (fields.size() == 2 && fields[0] == "unit" && parseUnit(fields[1], unit)) {
            m_unit = unit;
            continue;
        }
        TimedTask task;
        const bool read = fields.size() == 7 && fields[0] == "task" && parseId(fields[1], task.id) &&
                          (fields[2] == "0" || fields[2] == "1") && parseNumber(fields[3], task.start) &&
                          parseNumber(fields[4], task.end) && task.end > task.start && !find(task.id);
        if (!read) {
            ++skipped;
            continue;
        }
        task.done = fields[2] == "1";
        task.source = withoutControls(fields[5]);
        task.text = withoutControls(fields[6]);
        m_tasks.push_back(task);
    }
    if (skipped > 0) m_status = "Skipped " + std::to_string(skipped) + " unreadable lines in " + m_path.filename().string();
    if (!find(m_selected)) m_selected = m_tasks.empty() ? 0 : m_tasks.front().id;
    m_loadedAt = modified();
    return true;
}

bool Taskbox::save() {
    if (m_path.empty()) m_path = defaultFilePath();
    std::ostringstream out;
    out << "# glia Taskbox. Fields are separated by tabs: task, id, done (0 or 1), start and end in minutes\n"
        << "# since 1970-01-01 UTC (the end is the minute after the task), where it came from, and its text.\n";
    out << "unit\t" << unitName(m_unit) << "\n";
    for (const auto& task : m_tasks) {
        out << "task\t" << task.id << "\t" << (task.done ? 1 : 0) << "\t" << task.start << "\t" << task.end << "\t"
            << withoutControls(task.source) << "\t" << withoutControls(task.text) << "\n";
    }
    std::error_code ec;
    fs::create_directories(m_path.parent_path(), ec);
    if (!PlanningEditor::atomicWriteFile(m_path, out.str())) {
        m_status = "Unable to save " + m_path.string();
        return false;
    }
    m_loadedAt = modified();  // the status is still what was changed
    return true;
}

bool Taskbox::reloadIfChanged() {
    if (m_path.empty()) return false;
    const auto now = modified();
    if (now == m_loadedAt) return false;
    const int selected = m_selected;
    load(m_path.string());
    if (find(selected)) m_selected = selected;
    return true;
}

std::string Taskbox::modified() const {
    const std::string revision = glia::util::appfiles::revision(m_path);
    return revision;
}

const fs::path& Taskbox::filePath() const {
    const fs::path& path = m_path;
    return path;
}

const std::string& Taskbox::statusMessage() const {
    const std::string& status = m_status;
    return status;
}

// ----------------------------------------------------------------- tasks ---

const std::vector<TimedTask>& Taskbox::tasks() const {
    const std::vector<TimedTask>& all = m_tasks;
    return all;
}

const TimedTask* Taskbox::find(int id) const {
    for (const auto& task : m_tasks) {
        if (task.id == id) return &task;
    }
    return nullptr;
}

TimedTask* Taskbox::findTask(int id) {
    for (auto& task : m_tasks) {
        if (task.id == id) return &task;
    }
    return nullptr;
}

TimeUnit Taskbox::unit() const {
    const TimeUnit unit = m_unit;
    return unit;
}

void Taskbox::setUnit(TimeUnit unit) {
    m_unit = unit;
    m_status = "Time unit: " + unitName(unit);
}

void Taskbox::setUtc(bool utc) {
    m_utc = utc;
}

void Taskbox::nextUnit() {
    setUnit(m_unit == TimeUnit::Minutes ? TimeUnit::Hours : m_unit == TimeUnit::Hours ? TimeUnit::Days : TimeUnit::Minutes);
}

int Taskbox::selected() const {
    const int id = m_selected;
    return id;
}

bool Taskbox::select(int id) {
    if (!find(id)) return false;
    m_selected = id;
    return true;
}

void Taskbox::selectNext(int step) {
    if (m_tasks.empty()) return;
    int at = 0;
    for (size_t i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks[i].id == m_selected) at = static_cast<int>(i);
    }
    const int count = static_cast<int>(m_tasks.size());
    at = std::max(0, std::min(count - 1, at + step));
    m_selected = m_tasks[static_cast<size_t>(at)].id;
}

int Taskbox::add(const std::string& text, const std::string& source, long long now) {
    const std::string cleaned = withoutControls(text);
    if (cleaned.empty()) {
        m_status = "A task needs text";
        return 0;
    }
    TimedTask task;
    task.text = cleaned;
    task.source = withoutControls(source);
    // After the tasks that are planned, and not before the current unit.
    task.start = floorToUnit(now, m_unit, m_utc);
    int last = 0;
    for (const auto& other : m_tasks) {
        task.start = std::max(task.start, other.end);
        last = std::max(last, other.id);
    }
    task.end = task.start + unitMinutes(m_unit);
    task.id = last + 1;
    m_tasks.push_back(task);
    m_selected = task.id;
    m_status = "Added task " + std::to_string(task.id);
    return task.id;
}

bool Taskbox::remove(int id) {
    for (size_t i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks[i].id != id) continue;
        m_tasks.erase(m_tasks.begin() + static_cast<long>(i));
        if (m_selected == id) {
            m_selected = m_tasks.empty() ? 0 : m_tasks[std::min(i, m_tasks.size() - 1)].id;
        }
        m_status = "Removed task " + std::to_string(id);
        return true;
    }
    return false;
}

bool Taskbox::toggle(int id) {
    TimedTask* task = findTask(id);
    if (!task) return false;
    task->done = !task->done;
    m_status = "Task " + std::to_string(id) + (task->done ? " done" : " not done");
    return true;
}

bool Taskbox::rename(int id, const std::string& text) {
    TimedTask* task = findTask(id);
    const std::string cleaned = withoutControls(text);
    if (!task || cleaned.empty()) return false;
    task->text = cleaned;
    m_status = "Renamed task " + std::to_string(id);
    return true;
}

bool Taskbox::setFrame(int id, long long start, long long end) {
    TimedTask* task = findTask(id);
    if (!task || end <= start || start < 0) return false;
    task->start = start;
    task->end = end;
    m_status = "Task " + std::to_string(id) + ": " + formatDuration(end - start);
    return true;
}

long long Taskbox::stepMinutes(TimeUnit unit) {
    const long long step = unit == TimeUnit::Minutes ? 1 : unit == TimeUnit::Hours ? 15 : kMinutesPerHour;
    return step;
}

bool Taskbox::overdue(const TimedTask& task, long long now) {
    const bool late = !task.done && now >= task.end;
    return late;
}

int Taskbox::zoom() const {
    const int level = m_zoom;
    return level;
}

void Taskbox::zoomBy(int steps) {
    m_zoom = std::max(-kMostZoom, std::min(kMostZoom, m_zoom + steps));
    m_status = m_zoom == 0 ? "The timeline fits the tasks" : "Zoom " + std::string(m_zoom > 0 ? "+" : "") + std::to_string(m_zoom);
}

void Taskbox::zoomFit() {
    m_zoom = 0;
    m_status = "The timeline fits the tasks";
}

bool Taskbox::adjust(int id, Handle handle, long long units) {
    const TimedTask* task = find(id);
    if (!task || units == 0) return false;
    const bool shrinks = (handle == Handle::Start && units > 0) || (handle == Handle::End && units < 0);
    const bool short_ = task->end - task->start <= unitMinutes(m_unit);
    const long long size = shrinks && short_ ? stepMinutes(m_unit) : unitMinutes(m_unit);
    return moveHandle(id, handle, units * size);
}

bool Taskbox::moveHandle(int id, Handle handle, long long minutes) {
    TimedTask* task = findTask(id);
    if (!task || minutes == 0) return false;
    const long long delta = minutes;
    const long long least = std::min(stepMinutes(m_unit), task->end - task->start);
    long long start = task->start;
    long long end = task->end;
    if (handle == Handle::Start) start = std::min(start + delta, end - least);
    else if (handle == Handle::End) end = std::max(end + delta, start + least);
    else {
        start += delta;
        end += delta;
    }
    if (start < 0 || (start == task->start && end == task->end)) return false;
    task->start = start;
    task->end = end;
    m_status = "Task " + std::to_string(id) + ": " + formatDuration(end - start);
    return true;
}

// ----------------------------------------------------------------- scale ---

int Taskbox::Scale::columnOf(long long minutes) const {
    const long long column = floorDiv((minutes - origin) * columnsPerUnit, unitMinutes * unitsPerColumn);
    return static_cast<int>(std::max<long long>(-1, std::min<long long>(column, columns + 1)));
}

long long Taskbox::Scale::minutesAt(int column) const {
    const long long minutes = origin + column * unitMinutes * unitsPerColumn / columnsPerUnit;
    return minutes;
}

long long Taskbox::Scale::unitsFor(int moved) const {
    const long long units = roundDiv(static_cast<long long>(moved) * unitsPerColumn, columnsPerUnit);
    return units;
}

long long Taskbox::Scale::minutesFor(int moved, long long step) const {
    const long long steps = roundDiv(static_cast<long long>(moved) * unitMinutes * unitsPerColumn, columnsPerUnit * step);
    return steps * step;
}

int Taskbox::chartColumns(int width) {
    const int labelWidth = std::max(6, std::min(22, width / 4));
    const int columns = std::max(4, width - labelWidth - 1);
    return columns;
}

Taskbox::Scale Taskbox::panelScale(int panelWidth, bool utc) const {
    const Scale fit = scale(chartColumns(std::max(8, panelWidth - 4)), utc);
    return fit;
}

bool Taskbox::parseHandle(const std::string& input, int& id, Handle& handle) {
    const std::string* start = glia::util::startsWith(input, taskbox::kStart) ? &taskbox::kStart
                               : glia::util::startsWith(input, taskbox::kEnd) ? &taskbox::kEnd
                               : glia::util::startsWith(input, taskbox::kBar)  ? &taskbox::kBar
                                                                               : nullptr;
    if (!start) return false;
    handle = start == &taskbox::kStart ? Handle::Start : start == &taskbox::kEnd ? Handle::End : Handle::Both;
    return parseId(input.substr(start->size()), id);
}

Taskbox::Scale Taskbox::scale(int columns, bool utc) const {
    if (m_fixedScale) return *m_fixedScale;
    Scale fit;
    fit.columns = std::max(1, columns);
    fit.unitMinutes = unitMinutes(m_unit);
    long long first = floorToUnit(nowMinutes(), m_unit, utc);
    long long last = first + fit.unitMinutes;
    if (!m_tasks.empty()) {
        first = m_tasks.front().start;
        last = m_tasks.front().end;
        for (const auto& task : m_tasks) {
            first = std::min(first, task.start);
            last = std::max(last, task.end);
        }
    }
    fit.origin = floorToUnit(first, m_unit, utc);
    // A quarter more than the tasks take, and at least a unit, so that the last can be made longer.
    const long long taken = ceilDiv(last - fit.origin, fit.unitMinutes);
    const long long span = taken + std::max<long long>(1, taken / 4);
    if (span <= fit.columns) {
        fit.columnsPerUnit = std::max<long long>(1, std::min<long long>(kMostColumnsPerUnit, fit.columns / span));
    } else {
        fit.unitsPerColumn = ceilDiv(span, fit.columns);
    }
    // Zooming in halves the time of a column, down to a few columns a step; out doubles it.
    const long long mostPerUnit = kMostColumnsPerStep * fit.unitMinutes / stepMinutes(m_unit);
    for (int i = 0; i < m_zoom; ++i) {
        if (fit.unitsPerColumn > 1) fit.unitsPerColumn = ceilDiv(fit.unitsPerColumn, 2);
        else fit.columnsPerUnit = std::min(std::max(mostPerUnit, fit.columnsPerUnit), fit.columnsPerUnit * 2);
    }
    for (int i = 0; i > m_zoom; --i) {
        if (fit.columnsPerUnit > 1) fit.columnsPerUnit /= 2;
        else if (fit.unitsPerColumn * 2 <= kMostUnitsPerColumn) fit.unitsPerColumn *= 2;
    }
    // Zoomed in, the timeline starts a little before the selected task, so that it can be seen.
    const TimedTask* chosen = find(m_selected);
    if (m_zoom > 0 && chosen) {
        const int startColumn = fit.columnOf(chosen->start);
        const int endColumn = fit.columnOf(chosen->end - 1);
        if (startColumn < 0 || endColumn >= fit.columns - 1) {
            fit.origin = floorToUnit(std::max(0LL, chosen->start - fit.unitMinutes * fit.unitsPerColumn * 2 / fit.columnsPerUnit), m_unit, utc);
        }
    }
    return fit;
}

// ------------------------------------------------------------------ draw ---

std::vector<std::string> Taskbox::listRows(const Style& style, int width, bool utc, long long now) const {
    std::vector<std::string> rows;
    if (m_tasks.empty()) {
        const std::string empty = tr("No tasks yet. Press a to add one, or select text in the Plan, right-click it and pick Add to Taskbox.");
        for (const auto& row : wrapWords(empty, width)) {
            rows.push_back(style.paint(&Theme::dim, row));
        }
        return rows;
    }
    int idWidth = 1;
    for (const auto& task : m_tasks) idWidth = std::max(idWidth, static_cast<int>(std::to_string(task.id).size()));
    for (const auto& task : m_tasks) {
        const bool chosen = task.id == m_selected;
        const bool late = overdue(task, now);
        const std::string overTag = late ? " " + tr("over {0}", {formatDuration(std::max(1LL, now - task.end))}) + " " : "";
        const std::string frameOnly = frameText(task, m_unit, utc) + "  " + formatDuration(task.end - task.start);
        const std::string frame = frameOnly + (late ? " " + overTag : "");
        const std::string box = link(taskbox::kDone + std::to_string(task.id),
                                     task.done ? tr("Done. Select to mark it not done.") : tr("Select to mark it done."),
                                     task.done ? "[x]" : "[ ]");
        const std::string marker = chosen ? style.paint(&Theme::header, style.lines ? "›" : ">") : " ";
        std::string id = std::to_string(task.id);
        id.insert(0, static_cast<size_t>(std::max(0, idWidth - static_cast<int>(id.size()))), ' ');
        const std::string lead = marker + " " + box + " " + style.paint(&Theme::dim, id) + " ";
        const int leadWidth = displayWidth(lead);
        const int frameWidth = displayWidth(frame);
        const bool oneRow = width - leadWidth - frameWidth - 2 >= 12;
        const int textWidth = oneRow ? width - leadWidth - frameWidth - 2 : width - leadWidth;
        std::string shown = padText(fitText(glia::util::printable(task.text), textWidth), textWidth);
        shown = task.done ? style.paint(&Theme::dim, shown) : chosen ? style.bold(shown) : shown;
        const std::string text = link(taskbox::kSelect + std::to_string(task.id),
                                      tr("Select task {0}. Right-click for more.", {std::to_string(task.id)}), shown);
        const std::string shownFrame = style.paint(&Theme::dim, frameOnly) + (late ? " " + style.paint(&Theme::overdue, overTag) : "");
        if (oneRow) {
            rows.push_back(lead + text + "  " + shownFrame);
        } else {
            rows.push_back(lead + text);
            const bool fits = displayWidth(frame) <= width - leadWidth;
            rows.push_back(std::string(static_cast<size_t>(leadWidth), ' ') +
                           (fits ? shownFrame : style.paint(&Theme::dim, fitText(frame, width - leadWidth))));
        }
    }
    return rows;
}

std::vector<std::string> Taskbox::timelineRows(const Style& style, int width, bool utc, long long now) const {
    std::vector<std::string> rows;
    const int labelWidth = std::max(6, std::min(22, width / 4));
    const int columns = chartColumns(width);
    const Scale fit = scale(columns, utc);
    const std::string bar = style.lines ? "│" : "|";

    // Where the labels of the time go: as often as they fit.
    const int labelColumns = 5 + kLabelGap;  // 09:30 or 12-28
    long long step = labelSteps().back();
    for (long long candidate : labelSteps()) {
        if (candidate * fit.columnsPerUnit >= labelColumns * fit.unitMinutes * fit.unitsPerColumn) {
            step = candidate;
            break;
        }
    }
    long long first = fit.origin;
    if (step <= kMinutesPerDay && kMinutesPerDay % step == 0) {
        const std::tm origin = brokenDown(fit.origin, utc);
        const long long intoDay = origin.tm_hour * kMinutesPerHour + origin.tm_min;
        first = fit.origin + (step - intoDay % step) % step;
    }
    std::vector<int> ticks;
    std::string labels(static_cast<size_t>(columns), ' ');
    int free = 0;
    for (long long at = first; ; at += step) {
        const int column = fit.columnOf(at);
        if (column >= columns) break;
        if (column < 0) continue;
        const std::tm when = brokenDown(at, utc);
        const bool dayStarts = when.tm_hour == 0 && when.tm_min == 0;
        const std::string text = step >= kMinutesPerDay || dayStarts ? formatTm(when, "%m-%d") : formatTm(when, "%H:%M");
        ticks.push_back(column);
        if (column >= free && column + static_cast<int>(text.size()) <= columns) {
            labels.replace(static_cast<size_t>(column), text.size(), text);
            free = column + static_cast<int>(text.size()) + kLabelGap;
        }
    }
    const int nowColumn = fit.columnOf(now);
    const bool nowShown = nowColumn >= 0 && nowColumn < columns;

    const std::string scaleNote = fit.columnsPerUnit > 1
                                      ? tr("{0} = {1} cols", {formatDuration(fit.unitMinutes), std::to_string(fit.columnsPerUnit)})
                                      : tr("1 col = {0}", {formatDuration(fit.unitMinutes * fit.unitsPerColumn)});
    rows.push_back(style.paint(&Theme::dim, padText(fitText(scaleNote, labelWidth), labelWidth)) + style.paint(&Theme::border, bar) +
                   style.paint(&Theme::dim, labels));
    std::string rule;
    for (int column = 0; column < columns; ++column) {
        const bool tick = std::find(ticks.begin(), ticks.end(), column) != ticks.end();
        if (nowShown && column == nowColumn) rule += style.paint(&Theme::error, style.lines ? "▼" : "v");
        else if (tick) rule += style.paint(&Theme::border, style.lines ? "┼" : "+");
        else rule += style.paint(&Theme::border, style.lines ? "─" : "-");
    }
    rows.push_back(style.paint(&Theme::border, std::string(static_cast<size_t>(labelWidth), ' ') + (style.lines ? "┼" : "+")) + rule);

    if (m_tasks.empty()) {
        rows.push_back(std::string(static_cast<size_t>(labelWidth), ' ') + style.paint(&Theme::border, bar));
    }
    // The grid is dotted where the labels are, and the current time is a line.
    const auto background = [&](int column) {
        std::string cell = " ";
        if (nowShown && column == nowColumn) cell = style.paint(&Theme::error, style.lines ? "│" : "|");
        else if (std::find(ticks.begin(), ticks.end(), column) != ticks.end()) cell = style.paint(&Theme::border, style.lines ? "·" : ".");
        return cell;
    };
    for (const auto& task : m_tasks) {
        const std::string id = std::to_string(task.id);
        const bool chosen = task.id == m_selected;
        std::string name = fitText(id + " " + glia::util::printable(task.text), labelWidth - 1);
        name = padText(name, labelWidth - 1) + " ";
        name = task.done ? style.paint(&Theme::dim, name) : chosen ? style.bold(name) : name;
        std::string row = link(taskbox::kSelect + id, tr("Select task {0}.", {id}), name) + style.paint(&Theme::border, bar);

        int start = fit.columnOf(task.start);
        int end = std::max(start + 2, fit.columnOf(task.end - 1) + 1);
        start = std::max(0, std::min(start, columns - 2));
        end = std::max(start + 2, std::min(end, columns));
        for (int column = 0; column < start; ++column) row += background(column);

        // A task past its time frame is red, and shaded too where there are no colors to tell it by.
        const bool late = overdue(task, now);
        const bool shaded = !style.theme || style.theme->overdue.find("48;") == std::string::npos;
        const std::string hatch = style.lines ? "\u2592" : "!";
        const std::string Theme::*body = late ? &Theme::overdue : task.done ? &Theme::bar : chosen ? &Theme::navActive : &Theme::button;
        const int inside = end - start - 2;
        std::string label = formatDuration(task.end - task.start);
        if (task.done) label = (style.lines ? "\u2713 " : "done ") + label;
        const std::string glyph = late && shaded ? hatch : style.theme ? " " : "=";
        const int labelSize = displayWidth(label);
        const bool labelled = inside >= labelSize + 2;
        const int before = labelled ? (inside - labelSize) / 2 : std::max(0, inside);
        std::string fill;
        for (int i = 0; i < before; ++i) fill += glyph;
        if (labelled) {
            fill += label;
            for (int i = before + labelSize; i < inside; ++i) fill += glyph;
        }
        const std::string handleGlyph = style.lines ? "┃" : "";
        const std::string Theme::*handle = &Theme::highlight;
        row += link(taskbox::kStart + id, tr("The start of task {0}. Drag it, or use [ and ], to change when it starts.", {id}),
                    style.paint(handle, handleGlyph.empty() ? "[" : handleGlyph));
        if (inside > 0) {
            row += link(taskbox::kBar + id, tr("Task {0}. Drag it, or use { and }, to move it in time.", {id}), style.paint(body, fill));
        }
        row += link(taskbox::kEnd + id, tr("The end of task {0}. Drag it, or use < and >, to change when it ends.", {id}),
                    style.paint(handle, handleGlyph.empty() ? "]" : handleGlyph));
        // How long it has run over, up to now.
        const int over = late ? std::min(columns, std::max(end, nowColumn + 1)) : end;
        for (int column = end; column < over; ++column) row += style.paint(&Theme::overdue, hatch);
        for (int column = over; column < columns; ++column) row += background(column);
        rows.push_back(row);
    }
    return rows;
}

Panel Taskbox::panel(const PanelSpace& space, const Style& style, bool utc, long long now,
                     const std::optional<BarPreview>& preview) const {
    if (preview && find(preview->id)) {
        // Drawn on the scale it had when the drag started.
        const Scale fit = panelScale(space.text, utc);
        Taskbox moved = *this;
        moved.m_fixedScale = fit;
        moved.moveHandle(preview->id, preview->handle, fit.minutesFor(preview->columns, stepMinutes(m_unit)));
        moved.m_selected = preview->id;
        Panel shown = moved.panel(space, style, utc, now);
        return shown;
    }
    Panel panel;
    int done = 0;
    for (const auto& task : m_tasks) done += task.done ? 1 : 0;
    panel.title = tr("Taskbox");
    const auto button = [&](const std::string& key, const std::string& label, const std::string& help, bool on = false) {
        const std::string shown = " " + key + " " + label + " ";
        return link(key, help, style.paint(on ? &Theme::navActive : &Theme::button, fitText(shown, space.text)));
    };
    std::vector<std::string> tools = {
        button("a", tr("Add"), tr("Add a task after the last one, one unit long.")),
        button("e", tr("Edit"), tr("Change the text, start and length of the selected task.")),
        button("x", tr("Done"), tr("Mark the selected task done, or not done.")),
        button("r", tr("Remove"), tr("Remove the selected task. Asks first.")),
        button("f", tr("From Workflows"), tr("Open the Workflows, where + adds a task or a stage of a template here.")),
    };
    tools.push_back(style.paint(&Theme::dim, tr("Unit:")));
    for (TimeUnit unit : {TimeUnit::Minutes, TimeUnit::Hours, TimeUnit::Days}) {
        const std::string name = unitName(unit);
        const bool on = unit == m_unit;
        const std::string label = (on ? (style.lines ? "● " : "(*) ") : (style.lines ? "○ " : "( ) ")) + tr(name);
        tools.push_back(link(taskbox::kUnit + name, tr("Count, move and draw time frames in {0}. u cycles.", {tr(name)}),
                             style.paint(on ? &Theme::navActive : &Theme::button, " " + label + " ")));
    }
    tools.push_back(button("-", tr("Zoom Out"), tr("Show more time on the timeline.")));
    tools.push_back(button("+", tr("Zoom In"), tr("Show less time on the timeline, in more detail.")));
    tools.push_back(button("0", tr("Fit"), tr("Fit the timeline to the tasks again.")));
    panel.pinned = flow(tools, space.text);
    panel.pinned.emplace_back();

    const int inner = std::max(8, space.text - 4);
    const std::string listTitle = tr("Tasks") + "  " + tr("{0} of {1} done", {std::to_string(done), std::to_string(m_tasks.size())});
    for (const auto& row : card(style, listTitle, listRows(style, inner, utc, now), space.text)) panel.lines.push_back(row);
    panel.lines.emplace_back();
    const std::string timelineTitle = tr("Timeline") + "  " + tr("in {0}", {tr(unitName(m_unit))}) +
                                      (m_zoom == 0 ? "" : "  " + tr("zoom {0}", {(m_zoom > 0 ? "+" : "") + std::to_string(m_zoom)}));
    for (const auto& row : card(style, timelineTitle, timelineRows(style, inner, utc, now), space.text)) panel.lines.push_back(row);

    const int width = space.side;
    std::vector<std::string> details;
    if (const TimedTask* task = find(m_selected)) {
        const std::string unitShort = formatDuration(unitMinutes(m_unit));
        for (const auto& row : wrapWords(glia::util::printable(task->text), width)) details.push_back(style.bold(row));
        std::vector<std::pair<std::string, std::string>> facts = {
            {tr("Task"), std::to_string(task->id)},
            {tr("State"), task->done           ? style.paint(&Theme::success, tr("Done"))
                          : overdue(*task, now) ? style.paint(&Theme::overdue, " " + tr("over {0}", {formatDuration(std::max(1LL, now - task->end))}) + " ")
                                                : style.paint(&Theme::warning, tr("Open"))},
            {tr("Starts"), formatTime(task->start, TimeUnit::Minutes, utc)},
            {tr("Ends"), formatTime(task->end, TimeUnit::Minutes, utc)},
            {tr("Length"), formatDuration(task->end - task->start)},
        };
        if (!task->source.empty()) facts.push_back({tr("From"), glia::util::printable(task->source)});
        for (const auto& row : factRows(style, facts, width)) details.push_back(row);
        details.emplace_back();
        const std::vector<std::string> handles = {
            button("[", tr("Start -{0}", {unitShort}), tr("Start one unit earlier, which makes the task longer.")),
            button("]", tr("Start +{0}", {unitShort}), tr("Start one unit later, which makes the task shorter.")),
            button("<", tr("End -{0}", {unitShort}), tr("End one unit earlier, which makes the task shorter.")),
            button(">", tr("End +{0}", {unitShort}), tr("End one unit later, which makes the task longer.")),
            button("{", tr("Earlier"), tr("Move the whole task one unit earlier.")),
            button("}", tr("Later"), tr("Move the whole task one unit later.")),
        };
        for (const auto& row : flow(handles, width)) details.push_back(row);
    } else {
        for (const auto& row : wrapWords(tr("Select a task to see its time frame here."), width)) details.push_back(style.paint(&Theme::dim, row));
    }
    panel.side.push_back({tr("Selected Task"), details});

    std::vector<std::string> hints;
    for (const auto& text : {tr("Drag the ends of a bar to make it shorter or longer, or the bar to move it."),
                             tr("j and k select, x marks done, Enter edits."),
                             tr("+ and - zoom the timeline, and 0 fits it to the tasks again."),
                             tr("In the Plan, select text, right-click it and pick Add to Taskbox.")}) {
        for (const auto& row : wrapWords(text, width)) hints.push_back(style.paint(&Theme::dim, row));
    }
    panel.side.push_back({tr("How To"), hints, true});
    return panel;
}

void Taskbox::render(std::ostream& out, int width, const Style& style, bool utc, long long now) const {
    int done = 0;
    for (const auto& task : m_tasks) done += task.done ? 1 : 0;
    out << "--- Taskbox ---\n";
    out << " File: " << m_path.string() << "\n";
    out << " Unit: " << unitName(m_unit) << "  |  " << done << " of " << m_tasks.size() << " done";
    if (const TimedTask* task = find(m_selected)) out << "  |  Selected: " << task->id;
    out << "\n";
    if (!m_status.empty()) out << " Status: " << m_status << "\n";
    out << "\n";
    for (const auto& row : listRows(style, std::max(20, width - 2), utc, now)) out << " " << row << "\n";
    out << "\n--- Timeline ---\n";
    for (const auto& row : timelineRows(style, std::max(30, width - 2), utc, now)) out << " " << row << "\n";
    out << "\n Commands: add:TEXT  done:ID  sel:ID  del:ID  text:ID:TEXT  at:ID:WHEN  len:ID:LENGTH\n"
        << "           start:ID:+N  end:ID:-N  move:ID:+N (in units)  unit:minutes|hours|days  q\n";
}

}  // namespace glia::app
