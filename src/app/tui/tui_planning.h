#ifndef GLIA_APP_TUI_PLANNING_H
#define GLIA_APP_TUI_PLANNING_H

#include "tui_screen.h"
#include "tui_widgets.h"
#include <cstdint>
#include <filesystem>
#include <ostream>
#include <string>
#include <vector>

namespace glia::app {

enum class LineOrigin { Shared, Human, Agent, ConflictHuman, ConflictAgent };

enum class ConflictChoice { Human, Agent, Both };

struct ConflictHunk {
    size_t startLine = 0;  // 0-based inclusive index in merged lines
    size_t splitLine = 0;  // 0-based boundary between humanLines and agentLines
    size_t endLine = 0;    // 0-based exclusive index in merged lines
    std::vector<std::string> humanLines;
    std::vector<std::string> agentLines;
};

struct MergeOutcome {
    std::vector<std::string> lines;
    std::vector<LineOrigin> origins;
    std::vector<ConflictHunk> conflicts;
    int cursorRowShift = 0;
    bool hadRemoteChanges = false;
    int addedLines = 0;
    int removedLines = 0;
};

struct ActorPresence {
    std::string actor;
    std::string mode;  // "viewing" or "editing"
    int line = 1;      // 1-based line number
    int rev = 0;
    std::string note;
    long long updatedEpochMs = 0;
};

struct PlanOp {
    int rev = 0;
    std::string actor;
    long long timestampEpochMs = 0;
    std::string summary;
};

struct SyncResult {
    bool changed = false;
    bool merged = false;
    bool presenceChanged = false;
    int conflicts = 0;
    std::string summary;
};

// Pure 3-way LCS line merge used by both the TUI editor and the agent CLI.
MergeOutcome threeWayMerge(const std::vector<std::string>& base,
                           const std::vector<std::string>& local,
                           const std::vector<std::string>& remote,
                           int localCursorRow = 0);

// Lock-free shared text editor for real-time human + agent concurrent planning.
class PlanningEditor {
public:
    PlanningEditor();

    // Default shared plan file (~/.glia/workflow/workflow.md, outside the repo).
    static std::string defaultFilePath();
    // Per-file collaboration metadata directory under $GLIA_HOME/collab/<hash>/.
    static std::filesystem::path collabDirFor(const std::filesystem::path& filePath);
    static uint64_t hashLines(const std::vector<std::string>& lines);
    static long long nowEpochMs();
    static bool atomicWriteFile(const std::filesystem::path& target, const std::string& content);
    static bool readLinesFromFile(const std::filesystem::path& target, std::vector<std::string>& out);
    static std::string joinLines(const std::vector<std::string>& lines);
    static std::vector<std::string> splitLines(const std::string& text);

    // Presence, line-origin attribution, and operation journal (lock-free).
    static void writePresence(const std::filesystem::path& filePath, const ActorPresence& presence);
    static std::vector<ActorPresence> readPresences(const std::filesystem::path& filePath);
    static void writeOrigins(const std::filesystem::path& filePath, const std::vector<LineOrigin>& origins);
    static std::vector<LineOrigin> readOrigins(const std::filesystem::path& filePath, size_t expectedLines);
    static void appendOp(const std::filesystem::path& filePath, const PlanOp& op);
    static std::vector<PlanOp> readRecentOps(const std::filesystem::path& filePath, size_t maxEntries = 8);

    // Opens or creates a shared plan file and loads its initial snapshot + presence.
    bool open(const std::string& path, bool publishHuman = true);
    const std::filesystem::path& filePath() const;
    int revision() const;
    bool isDirty() const;
    bool liveSync() const;
    void setLiveSync(bool enabled);

    // Document buffer & cursor accessors.
    const std::vector<std::string>& lines() const;
    const std::vector<LineOrigin>& origins() const;
    const std::vector<ConflictHunk>& conflicts() const;
    const std::vector<ActorPresence>& presences() const;
    const std::vector<PlanOp>& recentOps() const;
    int cursorRow() const;
    int cursorCol() const;     // in bytes
    int cursorColumn() const;  // on the screen
    void setCursor(int row, int col);
    void moveCursor(int dRow, int dCol);
    void moveHome();
    void moveEnd();
    const std::string& statusMessage() const;

    // A selection runs from an anchor to the cursor, in bytes. Moving the cursor keeps it, so the
    // page clears it for the keys that don't select.
    struct Range {
        int firstRow = 0;
        int firstCol = 0;
        int lastRow = 0;
        int lastCol = 0;  // the byte after the selection, in lastRow
    };
    bool hasSelection() const;
    void clearSelection();
    void setSelection(int anchorRow, int anchorCol, int row, int col);
    // Move the cursor as with Shift: the selection starts where the cursor was.
    void extendSelection(int dRow, int dCol);
    void extendSelectionHome();
    void extendSelectionEnd();
    Range selectionRange() const;
    // The selected part of each line it covers.
    std::vector<std::string> selectedLines() const;
    bool deleteSelection();

    // Interactive character/line editing operations (record undo snapshots).
    void insertChar(char ch);
    void insertText(const std::string& text);
    void splitLine();
    void backspace();
    void deleteChar();

    // Scriptable / line-level editing operations (1-based line numbers).
    bool setLine(int oneBasedLine, const std::string& text);
    bool insertLine(int oneBasedLine, const std::string& text);
    void appendLine(const std::string& text);
    bool removeLine(int oneBasedLine);

    bool undo();
    bool redo();

    // Real-time lock-free sync & atomic flush with 3-way merge.
    SyncResult syncFromDisk();
    bool flushToDisk(const std::string& actor = "human", const std::string& summary = "human edit");
    bool resolveConflict(size_t conflictIndex, ConflictChoice choice);
    void publishHumanPresence(const std::string& mode, const std::string& note = "");

    // Renders the shared planning panel body (supports both terminal links and plain text).
    void render(std::ostream& out, int width, const Style& style, bool editing,
                bool absoluteTime, bool useUtc) const;
    // The same for a terminal, where the details are beside the document.
    Panel panel(const PanelSpace& space, const Style& style, bool editing, bool absoluteTime, bool useUtc) const;

private:
    struct Agent {
        const ActorPresence* presence = nullptr;
        bool active = false;
        long long seconds = 0;
    };
    Agent agentShown() const;
    // Rows are padded to padTo columns, so that the whole row can be clicked and dragged over.
    std::vector<std::string> documentRows(int textW, const Style& style, bool editing, int agentCursorLine, int padTo = 0) const;
    std::string paintSegment(size_t lineIndex, const std::string& text, size_t segStart, size_t segLen, bool lastSegment,
                             long long cursorAt, const std::string Theme::*textColor, const Style& style) const;
    struct Snapshot {
        std::vector<std::string> lines;
        int cursorRow = 0;
        int cursorCol = 0;
    };

    void pushUndo();
    void clampCursor();
    void anchorAtCursor();
    void ensureNonEmpty();
    void refreshMetadata();
    void recomputeConflictsFromOrigins();

    std::filesystem::path m_path;
    std::vector<std::string> m_baseLines;
    uint64_t m_baseHash = 0;
    std::vector<std::string> m_lines;
    std::vector<LineOrigin> m_origins;
    std::vector<ConflictHunk> m_conflicts;
    std::vector<ActorPresence> m_presences;
    std::vector<PlanOp> m_ops;
    std::vector<Snapshot> m_undoStack;
    std::vector<Snapshot> m_redoStack;
    int m_revision = 1;
    int m_cursorRow = 0;
    int m_cursorCol = 0;
    int m_anchorRow = -1;  // of the selection, or -1 without one
    int m_anchorCol = 0;
    bool m_dirty = false;
    bool m_liveSync = true;
    std::string m_status;
    std::string m_lastPresenceSig;
    size_t m_lastOpsCount = 0;
};

} // namespace glia::app

#endif
