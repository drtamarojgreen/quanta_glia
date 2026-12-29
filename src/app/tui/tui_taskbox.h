#ifndef GLIA_APP_TUI_TASKBOX_H
#define GLIA_APP_TUI_TASKBOX_H

#include "tui_screen.h"
#include "tui_widgets.h"
#include <filesystem>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace glia::app {

// What time frames are counted, moved and drawn in.
enum class TimeUnit { Minutes, Hours, Days };

struct TimedTask {
    int id = 0;
    bool done = false;
    std::string text;
    long long start = 0;  // minutes since 1970-01-01 UTC
    long long end = 0;    // the minute after the task, after start
    std::string source;   // where it was taken from, such as "plan L3-5"
};

// The part of a bar on the timeline that is moved: one of its handles, or all of it.
enum class Handle { Start, End, Both };

// What the mouse is doing to a bar, to show before it is let go.
struct BarPreview {
    int id = 0;
    Handle handle = Handle::Both;
    int columns = 0;  // how far the mouse has moved
};

// The tasks of the Taskbox, with their time frames, kept in <GLIA_HOME>/workflow/taskbox.tasks.
class Taskbox {
public:
    static std::string defaultFilePath();
    static long long unitMinutes(TimeUnit unit);
    static std::string unitName(TimeUnit unit);  // "minutes", "hours" or "days"
    static bool parseUnit(const std::string& text, TimeUnit& out);
    static long long nowMinutes();

    // A missing file is an empty Taskbox. False, with the reason in statusMessage, if it can't be read.
    bool load(const std::string& path = "");
    bool save();
    // Reads the file again if something else changed it. True if it did.
    bool reloadIfChanged();
    const std::filesystem::path& filePath() const;
    const std::string& statusMessage() const;

    const std::vector<TimedTask>& tasks() const;
    const TimedTask* find(int id) const;
    TimeUnit unit() const;
    void setUnit(TimeUnit unit);
    void nextUnit();
    // Whether days start at midnight UTC rather than local midnight, for the tasks that are added.
    void setUtc(bool utc);
    int selected() const;  // the id, or 0
    bool select(int id);
    void selectNext(int step);

    // Added after the last task, one unit long. Returns the id.
    int add(const std::string& text, const std::string& source = "", long long now = nowMinutes());
    bool remove(int id);
    bool toggle(int id);
    bool rename(int id, const std::string& text);
    bool setFrame(int id, long long start, long long end);
    // Moves a handle by whole units. A task that is a unit long or less is made shorter by steps
    // instead, so that an hour can become 45 minutes.
    bool adjust(int id, Handle handle, long long units);
    // Moves a handle by minutes. A task keeps at least one step, or what it had if that is less.
    bool moveHandle(int id, Handle handle, long long minutes);
    // What a drag snaps to, and the shortest a task is made: a minute, 15 minutes or an hour.
    static long long stepMinutes(TimeUnit unit);
    // Open, and past the end of its time frame.
    static bool overdue(const TimedTask& task, long long now);

    // How much time the timeline shows: 0 fits the tasks, and each step in or out halves or
    // doubles the time a column stands for.
    int zoom() const;
    void zoomBy(int steps);
    void zoomFit();

    // "now", "+3" or "-1" units from now, "+2h", "09:30" today, "12-28", "12-28 09:30",
    // "2026-12-28" or "2026-12-28 09:30".
    static bool parseStart(const std::string& text, TimeUnit unit, bool utc, long long now, long long& out);
    // "3" units, "1.5" units, or "90m", "2h", "1d", "1h30m".
    static bool parseDuration(const std::string& text, TimeUnit unit, long long& outMinutes);
    static std::string formatTime(long long minutes, TimeUnit unit, bool utc);
    static std::string formatDuration(long long minutes);
    static std::string frameText(const TimedTask& task, TimeUnit unit, bool utc);
    // The start of the unit that the time is in.
    static long long floorToUnit(long long minutes, TimeUnit unit, bool utc);
    // A line of a plan as a task: without list marks, check boxes and heading marks.
    static std::string taskText(const std::string& line);

    // How the timeline fits the tasks into a width: each column is unitsPerColumn units, or each
    // unit is columnsPerUnit columns.
    struct Scale {
        long long origin = 0;
        long long unitsPerColumn = 1;
        long long columnsPerUnit = 1;
        long long unitMinutes = 60;
        int columns = 0;
        int columnOf(long long minutes) const;  // rounded down
        long long minutesAt(int column) const;
        long long unitsFor(int columns) const;  // a move of the mouse, rounded to whole units
        long long minutesFor(int columns, long long step) const;  // the same, rounded to steps
    };
    Scale scale(int columns, bool utc) const;
    // The columns of the timeline in a pane of the width, beside the names of the tasks.
    static int chartColumns(int width);
    // The scale of the timeline in a page of the panel's width, for turning a drag into units.
    Scale panelScale(int panelWidth, bool utc) const;
    // Which task and handle a link of the timeline is for.
    static bool parseHandle(const std::string& input, int& id, Handle& handle);

    // The page in a terminal: the list of tasks above, and their timeline below.
    Panel panel(const PanelSpace& space, const Style& style, bool utc, long long now,
                const std::optional<BarPreview>& preview = std::nullopt) const;
    // The same as text, for plain output.
    void render(std::ostream& out, int width, const Style& style, bool utc, long long now) const;

    // The rows of each pane, for a width.
    std::vector<std::string> listRows(const Style& style, int width, bool utc, long long now) const;
    std::vector<std::string> timelineRows(const Style& style, int width, bool utc, long long now) const;

private:
    TimedTask* findTask(int id);
    std::string modified() const;  // the revision of the file

    std::filesystem::path m_path;
    std::vector<TimedTask> m_tasks;
    TimeUnit m_unit = TimeUnit::Hours;
    int m_selected = 0;
    int m_zoom = 0;
    bool m_utc = false;
    std::string m_status;
    std::string m_loadedAt;  // the file's revision when it was read
    std::optional<Scale> m_fixedScale;  // while a bar is dragged, so that the columns stay where they are
};

// The inputs of the links on the Taskbox page.
namespace taskbox {
inline const std::string kDone = "done:";    // and the id
inline const std::string kSelect = "sel:";   // and the id
inline const std::string kStart = "hs:";     // the start handle of the id's bar
inline const std::string kEnd = "he:";       // the end handle
inline const std::string kBar = "bar:";      // the rest of the bar
inline const std::string kUnit = "unit:";    // and the unit's name
}

}

#endif
