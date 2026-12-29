#include "tui_planning.h"
#include "tui_core.h"
#include "tui_screen.h"
#include "../glia_workflow_cmds.h"
#include "../../util/app_files.h"
#include "../../util/i18n.h"
#include "../../util/string_utils.h"
#include "../../util/unicode.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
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
#include <process.h>
#else
#include <unistd.h>
#endif

namespace glia::app {

using glia::util::i18n::tr;
using glia::util::i18n::trCount;
using glia::util::i18n::trText;

namespace {

constexpr size_t kMaxUndoSnapshots = 100;
constexpr size_t kMaxOpsLogLines = 200;
constexpr long long kPresenceActiveMs = 30000;

char originToCode(LineOrigin origin) {
    switch (origin) {
        case LineOrigin::Human: return 'H';
        case LineOrigin::Agent: return 'A';
        case LineOrigin::ConflictHuman: return 'h';
        case LineOrigin::ConflictAgent: return 'a';
        case LineOrigin::Shared: break;
    }
    return 'S';
}

LineOrigin codeToOrigin(char code) {
    if (code == 'H') return LineOrigin::Human;
    if (code == 'A') return LineOrigin::Agent;
    if (code == 'h') return LineOrigin::ConflictHuman;
    if (code == 'a') return LineOrigin::ConflictAgent;
    return LineOrigin::Shared;
}

std::atomic<uint64_t> g_tmpCounter{0};

int currentPid() {
#ifdef _WIN32
    const int pid = static_cast<int>(_getpid());
    return pid;
#else
    const int pid = static_cast<int>(::getpid());
    return pid;
#endif
}

uint64_t fnv1a64(const std::string& data) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : data) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ULL;
    }
    return h;
}

std::string sanitizeActorName(const std::string& actor) {
    std::string clean;
    for (char c : actor) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            clean += c;
        }
    }
    if (clean.empty()) clean = "agent";
    return clean;
}

std::string sanitizeField(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '\t' || c == '\r' || c == '\n') out += ' ';
        else out += c;
    }
    return out;
}

std::vector<std::string> splitTab(const std::string& line) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= line.size()) {
        const size_t pos = line.find('\t', start);
        if (pos == std::string::npos) {
            parts.push_back(line.substr(start));
            break;
        }
        parts.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

// Computes LCS matching pairs (baseIdx, otherIdx) between base and other.
std::vector<std::pair<size_t, size_t>> lcsPairs(const std::vector<std::string>& base,
                                                const std::vector<std::string>& other) {
    const size_t n = base.size();
    const size_t m = other.size();
    std::vector<std::pair<size_t, size_t>> matches;
    if (n == 0 || m == 0) return matches;

    // Trim matching prefix and suffix so large files remain fast.
    size_t prefix = 0;
    while (prefix < n && prefix < m && base[prefix] == other[prefix]) {
        matches.push_back({prefix, prefix});
        ++prefix;
    }
    size_t suffix = 0;
    while (prefix + suffix < n && prefix + suffix < m &&
           base[n - 1 - suffix] == other[m - 1 - suffix]) {
        ++suffix;
    }

    const size_t midN = n - prefix - suffix;
    const size_t midM = m - prefix - suffix;

    // Guard DP memory for very large files (~16M cells max).
    if (midN > 0 && midM > 0 && midN * midM <= 4000000ULL) {
        std::vector<int> dp((midN + 1) * (midM + 1), 0);
        const size_t stride = midM + 1;
        for (size_t i = midN; i-- > 0;) {
            for (size_t j = midM; j-- > 0;) {
                if (base[prefix + i] == other[prefix + j]) {
                    dp[i * stride + j] = dp[(i + 1) * stride + (j + 1)] + 1;
                } else {
                    dp[i * stride + j] = std::max(dp[(i + 1) * stride + j], dp[i * stride + (j + 1)]);
                }
            }
        }
        size_t i = 0;
        size_t j = 0;
        while (i < midN && j < midM) {
            if (base[prefix + i] == other[prefix + j]) {
                matches.push_back({prefix + i, prefix + j});
                ++i;
                ++j;
            } else if (dp[(i + 1) * stride + j] >= dp[i * stride + (j + 1)]) {
                ++i;
            } else {
                ++j;
            }
        }
    }

    for (size_t k = suffix; k-- > 0;) {
        matches.push_back({n - 1 - k, m - 1 - k});
    }
    return matches;
}

struct EditBlock {
    size_t baseStart = 0;
    size_t baseEnd = 0;
    std::vector<std::string> replacement;
};

std::vector<EditBlock> diffAgainstBase(const std::vector<std::string>& base,
                                       const std::vector<std::string>& target) {
    const auto anchors = lcsPairs(base, target);
    std::vector<EditBlock> blocks;
    size_t b = 0;
    size_t t = 0;
    for (const auto& pair : anchors) {
        if (b < pair.first || t < pair.second) {
            EditBlock blk;
            blk.baseStart = b;
            blk.baseEnd = pair.first;
            for (size_t k = t; k < pair.second; ++k) blk.replacement.push_back(target[k]);
            blocks.push_back(std::move(blk));
        }
        b = pair.first + 1;
        t = pair.second + 1;
    }
    if (b < base.size() || t < target.size()) {
        EditBlock blk;
        blk.baseStart = b;
        blk.baseEnd = base.size();
        for (size_t k = t; k < target.size(); ++k) blk.replacement.push_back(target[k]);
        blocks.push_back(std::move(blk));
    }
    return blocks;
}

bool blocksOverlap(const EditBlock& a, const EditBlock& b) {
    if (a.baseStart == a.baseEnd && b.baseStart == b.baseEnd) return a.baseStart == b.baseStart;
    if (a.baseStart == a.baseEnd) return a.baseStart > b.baseStart && a.baseStart < b.baseEnd;
    if (b.baseStart == b.baseEnd) return b.baseStart > a.baseStart && b.baseStart < a.baseEnd;
    return a.baseStart < b.baseEnd && b.baseStart < a.baseEnd;
}

} // namespace

MergeOutcome threeWayMerge(const std::vector<std::string>& base,
                           const std::vector<std::string>& local,
                           const std::vector<std::string>& remote,
                           int localCursorRow) {
    MergeOutcome outcome;
    if (local == remote) {
        outcome.lines = local;
        outcome.origins.assign(local.size(), LineOrigin::Shared);
        outcome.hadRemoteChanges = (remote != base);
        return outcome;
    }
    if (local == base) {
        const auto remoteEdits = diffAgainstBase(base, remote);
        outcome.lines = remote;
        outcome.origins.assign(remote.size(), LineOrigin::Shared);
        outcome.hadRemoteChanges = !remoteEdits.empty();
        int shift = 0;
        size_t outPos = 0;
        size_t basePos = 0;
        for (const auto& blk : remoteEdits) {
            const size_t unchanged = blk.baseStart - basePos;
            outPos += unchanged;
            for (size_t k = 0; k < blk.replacement.size(); ++k) {
                if (outPos + k < outcome.origins.size()) outcome.origins[outPos + k] = LineOrigin::Agent;
            }
            const int removed = static_cast<int>(blk.baseEnd - blk.baseStart);
            const int added = static_cast<int>(blk.replacement.size());
            outcome.addedLines += added;
            outcome.removedLines += removed;
            if (static_cast<int>(blk.baseStart) <= localCursorRow) shift += (added - removed);
            outPos += blk.replacement.size();
            basePos = blk.baseEnd;
        }
        outcome.cursorRowShift = shift;
        return outcome;
    }
    if (remote == base) {
        const auto localEdits = diffAgainstBase(base, local);
        outcome.lines = local;
        outcome.origins.assign(local.size(), LineOrigin::Shared);
        size_t outPos = 0;
        size_t basePos = 0;
        for (const auto& blk : localEdits) {
            outPos += (blk.baseStart - basePos);
            for (size_t k = 0; k < blk.replacement.size(); ++k) {
                if (outPos + k < outcome.origins.size()) outcome.origins[outPos + k] = LineOrigin::Human;
            }
            outPos += blk.replacement.size();
            basePos = blk.baseEnd;
        }
        return outcome;
    }

    outcome.hadRemoteChanges = true;
    const auto localBlocks = diffAgainstBase(base, local);
    const auto remoteBlocks = diffAgainstBase(base, remote);

    size_t li = 0;
    size_t ri = 0;
    size_t basePos = 0;
    int localRowPos = 0;
    int cursorShift = 0;

    auto emitBaseUpTo = [&](size_t targetBase) {
        while (basePos < targetBase && basePos < base.size()) {
            outcome.lines.push_back(base[basePos]);
            outcome.origins.push_back(LineOrigin::Shared);
            ++basePos;
            ++localRowPos;
        }
    };

    while (li < localBlocks.size() || ri < remoteBlocks.size()) {
        if (li < localBlocks.size() && ri < remoteBlocks.size() &&
            blocksOverlap(localBlocks[li], remoteBlocks[ri])) {
            size_t regionStart = std::min(localBlocks[li].baseStart, remoteBlocks[ri].baseStart);
            size_t regionEnd = std::max(localBlocks[li].baseEnd, remoteBlocks[ri].baseEnd);
            size_t liEnd = li + 1;
            size_t riEnd = ri + 1;
            bool grew = true;
            while (grew) {
                grew = false;
                while (liEnd < localBlocks.size() && localBlocks[liEnd].baseStart <= regionEnd) {
                    if (localBlocks[liEnd].baseStart < regionEnd ||
                        (localBlocks[liEnd].baseStart == regionEnd && localBlocks[liEnd].baseEnd == regionEnd)) {
                        regionEnd = std::max(regionEnd, localBlocks[liEnd].baseEnd);
                        ++liEnd;
                        grew = true;
                    } else {
                        break;
                    }
                }
                while (riEnd < remoteBlocks.size() && remoteBlocks[riEnd].baseStart <= regionEnd) {
                    if (remoteBlocks[riEnd].baseStart < regionEnd ||
                        (remoteBlocks[riEnd].baseStart == regionEnd && remoteBlocks[riEnd].baseEnd == regionEnd)) {
                        regionEnd = std::max(regionEnd, remoteBlocks[riEnd].baseEnd);
                        ++riEnd;
                        grew = true;
                    } else {
                        break;
                    }
                }
            }

            emitBaseUpTo(regionStart);

            auto materialize = [&](const std::vector<EditBlock>& list, size_t from, size_t to) {
                std::vector<std::string> out;
                size_t cur = regionStart;
                for (size_t idx = from; idx < to; ++idx) {
                    while (cur < list[idx].baseStart && cur < base.size()) out.push_back(base[cur++]);
                    for (const auto& s : list[idx].replacement) out.push_back(s);
                    cur = list[idx].baseEnd;
                }
                while (cur < regionEnd && cur < base.size()) out.push_back(base[cur++]);
                return out;
            };

            const auto humanChunk = materialize(localBlocks, li, liEnd);
            const auto agentChunk = materialize(remoteBlocks, ri, riEnd);

            if (humanChunk == agentChunk) {
                for (const auto& s : humanChunk) {
                    outcome.lines.push_back(s);
                    outcome.origins.push_back(LineOrigin::Shared);
                }
            } else {
                ConflictHunk hunk;
                hunk.startLine = outcome.lines.size();
                hunk.humanLines = humanChunk;
                hunk.agentLines = agentChunk;

                for (const auto& s : humanChunk) {
                    outcome.lines.push_back(s);
                    outcome.origins.push_back(LineOrigin::ConflictHuman);
                }
                hunk.splitLine = outcome.lines.size();
                for (const auto& s : agentChunk) {
                    outcome.lines.push_back(s);
                    outcome.origins.push_back(LineOrigin::ConflictAgent);
                }

                hunk.endLine = outcome.lines.size();
                const int extraRows = static_cast<int>(hunk.endLine - hunk.startLine) - static_cast<int>(humanChunk.size());
                if (localRowPos <= localCursorRow) cursorShift += extraRows;
                outcome.addedLines += static_cast<int>(agentChunk.size());
                outcome.conflicts.push_back(std::move(hunk));
            }

            localRowPos += static_cast<int>(humanChunk.size());
            basePos = regionEnd;
            li = liEnd;
            ri = riEnd;
        } else {
            const bool takeLocal =
                (ri >= remoteBlocks.size()) ||
                (li < localBlocks.size() &&
                 (localBlocks[li].baseStart < remoteBlocks[ri].baseStart ||
                  (localBlocks[li].baseStart == remoteBlocks[ri].baseStart &&
                   localBlocks[li].baseEnd <= remoteBlocks[ri].baseEnd)));
            if (takeLocal) {
                const auto& blk = localBlocks[li++];
                emitBaseUpTo(blk.baseStart);
                for (const auto& s : blk.replacement) {
                    outcome.lines.push_back(s);
                    outcome.origins.push_back(LineOrigin::Human);
                }
                localRowPos += static_cast<int>(blk.replacement.size());
                basePos = blk.baseEnd;
            } else {
                const auto& blk = remoteBlocks[ri++];
                emitBaseUpTo(blk.baseStart);
                for (const auto& s : blk.replacement) {
                    outcome.lines.push_back(s);
                    outcome.origins.push_back(LineOrigin::Agent);
                }
                const int removed = static_cast<int>(blk.baseEnd - blk.baseStart);
                const int added = static_cast<int>(blk.replacement.size());
                outcome.addedLines += added;
                outcome.removedLines += removed;
                if (localRowPos <= localCursorRow) cursorShift += (added - removed);
                localRowPos += removed;
                basePos = blk.baseEnd;
            }
        }
    }

    emitBaseUpTo(base.size());
    outcome.cursorRowShift = cursorShift;
    return outcome;
}

PlanningEditor::PlanningEditor() {
    m_lines.push_back("");
    m_origins.push_back(LineOrigin::Shared);
}

std::string PlanningEditor::defaultFilePath() {
    const std::string path = GliaPaths::workflowFile();
    return path;
}

std::filesystem::path PlanningEditor::collabDirFor(const std::filesystem::path& filePath) {
    std::error_code ec;
    const auto absPath = std::filesystem::weakly_canonical(filePath, ec);
    const std::string key = ec ? filePath.string() : absPath.string();
    std::ostringstream hex;
    hex << std::hex << std::setw(16) << std::setfill('0') << fnv1a64(key);
    return std::filesystem::path(GliaPaths::home()) / "collab" / hex.str();
}

uint64_t PlanningEditor::hashLines(const std::vector<std::string>& lines) {
    const std::string joined = joinLines(lines);
    return fnv1a64(joined);
}

long long PlanningEditor::nowEpochMs() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

std::string PlanningEditor::joinLines(const std::vector<std::string>& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        out += lines[i];
        out += '\n';
    }
    return out;
}

std::vector<std::string> PlanningEditor::splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    if (lines.empty()) lines.push_back("");
    return lines;
}

bool PlanningEditor::atomicWriteFile(const std::filesystem::path& target, const std::string& content) {
    // Kept in TissDB while its plugin is on.
    if (glia::util::appfiles::held(target)) return glia::util::appfiles::write(target, content).empty();
    std::error_code ec;
    if (target.has_parent_path()) std::filesystem::create_directories(target.parent_path(), ec);
    const uint64_t seq = ++g_tmpCounter;
    const std::filesystem::path tmp =
        target.parent_path() / (target.filename().string() + ".glia.tmp." +
                                std::to_string(currentPid()) + "." + std::to_string(seq));
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
#ifdef _WIN32
    const std::wstring wTmp = tmp.wstring();
    const std::wstring wDst = target.wstring();
    if (MoveFileExW(wTmp.c_str(), wDst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) return true;
    std::filesystem::remove(tmp, ec);
    return false;
#else
    std::filesystem::rename(tmp, target, ec);
    if (!ec) return true;
    std::filesystem::remove(tmp, ec);
    return false;
#endif
}

bool PlanningEditor::readLinesFromFile(const std::filesystem::path& target, std::vector<std::string>& out) {
    if (glia::util::appfiles::held(target)) {
        std::string content;
        bool exists = false;
        if (!glia::util::appfiles::read(target, content, exists).empty() || !exists) return false;
        out = splitLines(content);
        return true;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(target, ec)) return false;
    std::ifstream in(target, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream buf;
    buf << in.rdbuf();
    out = splitLines(buf.str());
    return true;
}

void PlanningEditor::writePresence(const std::filesystem::path& filePath, const ActorPresence& presence) {
    const auto dir = collabDirFor(filePath);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::string safeActor = sanitizeActorName(presence.actor);
    const auto target = dir / ("presence." + safeActor + ".dat");
    std::ostringstream out;
    out << sanitizeField(presence.actor) << '\t'
        << sanitizeField(presence.mode) << '\t'
        << presence.line << '\t'
        << presence.rev << '\t'
        << presence.updatedEpochMs << '\t'
        << sanitizeField(presence.note) << '\n';
    atomicWriteFile(target, out.str());
}

std::vector<ActorPresence> PlanningEditor::readPresences(const std::filesystem::path& filePath) {
    std::vector<ActorPresence> list;
    const auto dir = collabDirFor(filePath);
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return list;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string name = entry.path().filename().string();
        if (name.rfind("presence.", 0) != 0 || name.size() < 14 ||
            name.compare(name.size() - 4, 4, ".dat") != 0) {
            continue;
        }
        std::ifstream in(entry.path());
        std::string line;
        if (!std::getline(in, line)) continue;
        const auto parts = splitTab(line);
        if (parts.size() < 5) continue;
        ActorPresence p;
        p.actor = parts[0];
        p.mode = parts[1];
        try {
            p.line = std::stoi(parts[2]);
            p.rev = std::stoi(parts[3]);
            p.updatedEpochMs = std::stoll(parts[4]);
        } catch (const std::exception&) {
            continue;
        }
        if (parts.size() >= 6) p.note = parts[5];
        list.push_back(std::move(p));
    }
    std::sort(list.begin(), list.end(), [](const ActorPresence& a, const ActorPresence& b) {
        const bool cmp = a.actor < b.actor;
        return cmp;
    });
    return list;
}

void PlanningEditor::writeOrigins(const std::filesystem::path& filePath, const std::vector<LineOrigin>& origins) {
    const auto dir = collabDirFor(filePath);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::string encoded;
    encoded.reserve(origins.size() + 1);
    for (const auto origin : origins) encoded += originToCode(origin);
    encoded += '\n';
    atomicWriteFile(dir / "origins.dat", encoded);
}

std::vector<LineOrigin> PlanningEditor::readOrigins(const std::filesystem::path& filePath, size_t expectedLines) {
    std::vector<LineOrigin> origins(expectedLines, LineOrigin::Shared);
    const auto path = collabDirFor(filePath) / "origins.dat";
    std::ifstream in(path);
    std::string line;
    if (!in.is_open() || !std::getline(in, line)) return origins;
    if (line.size() != expectedLines) return origins;
    for (size_t i = 0; i < expectedLines; ++i) origins[i] = codeToOrigin(line[i]);
    return origins;
}

void PlanningEditor::appendOp(const std::filesystem::path& filePath, const PlanOp& op) {
    const auto dir = collabDirFor(filePath);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto logPath = dir / "ops.log";
    {
        std::ofstream out(logPath, std::ios::app);
        if (!out.is_open()) return;
        out << op.rev << '\t'
            << sanitizeField(op.actor) << '\t'
            << op.timestampEpochMs << '\t'
            << sanitizeField(op.summary) << '\n';
    }
    // Keep ops.log bounded cleanly when it grows beyond 2x cap.
    std::ifstream check(logPath);
    std::vector<std::string> all;
    std::string line;
    while (std::getline(check, line)) {
        if (!line.empty()) all.push_back(line);
    }
    check.close();
    if (all.size() > kMaxOpsLogLines * 2) {
        std::ostringstream trimmed;
        for (size_t i = all.size() - kMaxOpsLogLines; i < all.size(); ++i) trimmed << all[i] << '\n';
        atomicWriteFile(logPath, trimmed.str());
    }
}

std::vector<PlanOp> PlanningEditor::readRecentOps(const std::filesystem::path& filePath, size_t maxEntries) {
    std::vector<PlanOp> ops;
    const auto logPath = collabDirFor(filePath) / "ops.log";
    std::ifstream in(logPath);
    if (!in.is_open()) return ops;
    std::string line;
    while (std::getline(in, line)) {
        const auto parts = splitTab(line);
        if (parts.size() < 4) continue;
        PlanOp op;
        try {
            op.rev = std::stoi(parts[0]);
            op.actor = parts[1];
            op.timestampEpochMs = std::stoll(parts[2]);
            op.summary = parts[3];
            ops.push_back(std::move(op));
        } catch (const std::exception&) {
            continue;
        }
    }
    if (ops.size() > maxEntries) {
        ops.erase(ops.begin(), ops.end() - static_cast<std::ptrdiff_t>(maxEntries));
    }
    return ops;
}

bool PlanningEditor::open(const std::string& path, bool publishHuman) {
    const std::string resolved = path.empty() ? defaultFilePath() : GliaPaths::expandUser(path);
    m_path = std::filesystem::path(resolved);
    std::vector<std::string> disk;
    if (!readLinesFromFile(m_path, disk)) {
        disk = {"# Shared Plan", "", "- [ ] Goal", ""};
        if (!atomicWriteFile(m_path, joinLines(disk))) {
            m_status = "Unable to create " + m_path.string();
            return false;
        }
    }
    m_baseLines = disk;
    m_baseHash = hashLines(m_baseLines);
    m_lines = disk;
    m_origins = readOrigins(m_path, m_lines.size());
    m_conflicts.clear();
    m_undoStack.clear();
    m_redoStack.clear();
    m_cursorRow = 0;
    m_cursorCol = 0;
    clearSelection();
    m_dirty = false;
    m_revision = 1;
    refreshMetadata();
    for (const auto& op : m_ops) {
        if (op.rev >= m_revision) m_revision = op.rev;
    }
    recomputeConflictsFromOrigins();
    if (publishHuman) publishHumanPresence("viewing");
    m_status = "Opened " + m_path.string() + " (" + std::to_string(m_lines.size()) + " lines)";
    return true;
}

const std::filesystem::path& PlanningEditor::filePath() const {
    const auto& ref = m_path;
    return ref;
}

int PlanningEditor::revision() const {
    const int rev = m_revision;
    return rev;
}

bool PlanningEditor::isDirty() const {
    const bool dirty = m_dirty;
    return dirty;
}

bool PlanningEditor::liveSync() const {
    const bool enabled = m_liveSync;
    return enabled;
}

void PlanningEditor::setLiveSync(bool enabled) {
    m_liveSync = enabled;
    m_status = m_liveSync ? "Live concurrent sync ON" : "Live concurrent sync OFF";
}

const std::vector<std::string>& PlanningEditor::lines() const {
    const auto& ref = m_lines;
    return ref;
}

const std::vector<LineOrigin>& PlanningEditor::origins() const {
    const auto& ref = m_origins;
    return ref;
}

const std::vector<ConflictHunk>& PlanningEditor::conflicts() const {
    const auto& ref = m_conflicts;
    return ref;
}

const std::vector<ActorPresence>& PlanningEditor::presences() const {
    const auto& ref = m_presences;
    return ref;
}

const std::vector<PlanOp>& PlanningEditor::recentOps() const {
    const auto& ref = m_ops;
    return ref;
}

int PlanningEditor::cursorRow() const {
    const int row = m_cursorRow;
    return row;
}

int PlanningEditor::cursorCol() const {
    const int col = m_cursorCol;
    return col;
}

const std::string& PlanningEditor::statusMessage() const {
    const auto& ref = m_status;
    return ref;
}

void PlanningEditor::ensureNonEmpty() {
    if (m_lines.empty()) {
        m_lines.push_back("");
        m_origins.push_back(LineOrigin::Shared);
    }
    if (m_origins.size() != m_lines.size()) m_origins.resize(m_lines.size(), LineOrigin::Shared);
}

void PlanningEditor::clampCursor() {
    ensureNonEmpty();
    m_cursorRow = std::max(0, std::min(m_cursorRow, static_cast<int>(m_lines.size()) - 1));
    const std::string& line = m_lines[m_cursorRow];
    const size_t column = static_cast<size_t>(std::max(0, std::min(m_cursorCol, static_cast<int>(line.size()))));
    m_cursorCol = static_cast<int>(glia::util::clusterStart(line, column));
    if (m_anchorRow >= static_cast<int>(m_lines.size())) {
        clearSelection();
    } else if (m_anchorRow >= 0) {
        const std::string& anchored = m_lines[m_anchorRow];
        const size_t at = static_cast<size_t>(std::max(0, std::min(m_anchorCol, static_cast<int>(anchored.size()))));
        m_anchorCol = static_cast<int>(glia::util::clusterStart(anchored, at));
    }
}

bool PlanningEditor::hasSelection() const {
    const bool selected = m_anchorRow >= 0 && (m_anchorRow != m_cursorRow || m_anchorCol != m_cursorCol);
    return selected;
}

void PlanningEditor::clearSelection() {
    m_anchorRow = -1;
    m_anchorCol = 0;
}

void PlanningEditor::setSelection(int anchorRow, int anchorCol, int row, int col) {
    setCursor(anchorRow, anchorCol);
    m_anchorRow = m_cursorRow;
    m_anchorCol = m_cursorCol;
    setCursor(row, col);
}

void PlanningEditor::anchorAtCursor() {
    clampCursor();
    if (m_anchorRow >= 0) return;
    m_anchorRow = m_cursorRow;
    m_anchorCol = m_cursorCol;
}

void PlanningEditor::extendSelection(int dRow, int dCol) {
    anchorAtCursor();
    moveCursor(dRow, dCol);
}

void PlanningEditor::extendSelectionHome() {
    anchorAtCursor();
    moveHome();
}

void PlanningEditor::extendSelectionEnd() {
    anchorAtCursor();
    moveEnd();
}

PlanningEditor::Range PlanningEditor::selectionRange() const {
    Range range{m_cursorRow, m_cursorCol, m_cursorRow, m_cursorCol};
    if (!hasSelection()) return range;
    const bool anchorFirst = m_anchorRow < m_cursorRow || (m_anchorRow == m_cursorRow && m_anchorCol < m_cursorCol);
    if (anchorFirst) range = {m_anchorRow, m_anchorCol, m_cursorRow, m_cursorCol};
    else range = {m_cursorRow, m_cursorCol, m_anchorRow, m_anchorCol};
    return range;
}

std::vector<std::string> PlanningEditor::selectedLines() const {
    std::vector<std::string> selected;
    if (!hasSelection()) return selected;
    const Range range = selectionRange();
    for (int row = range.firstRow; row <= range.lastRow && row < static_cast<int>(m_lines.size()); ++row) {
        const std::string& line = m_lines[static_cast<size_t>(row)];
        const size_t from = row == range.firstRow ? std::min(line.size(), static_cast<size_t>(range.firstCol)) : 0;
        const size_t to = row == range.lastRow ? std::min(line.size(), static_cast<size_t>(range.lastCol)) : line.size();
        selected.push_back(to > from ? line.substr(from, to - from) : "");
    }
    return selected;
}

bool PlanningEditor::deleteSelection() {
    if (!hasSelection()) return false;
    clampCursor();
    const Range range = selectionRange();
    pushUndo();
    const std::string& last = m_lines[static_cast<size_t>(range.lastRow)];
    const std::string tail = last.substr(std::min(last.size(), static_cast<size_t>(range.lastCol)));
    std::string& first = m_lines[static_cast<size_t>(range.firstRow)];
    first = first.substr(0, std::min(first.size(), static_cast<size_t>(range.firstCol))) + tail;
    m_origins[static_cast<size_t>(range.firstRow)] = LineOrigin::Human;
    m_lines.erase(m_lines.begin() + range.firstRow + 1, m_lines.begin() + range.lastRow + 1);
    m_origins.erase(m_origins.begin() + range.firstRow + 1, m_origins.begin() + range.lastRow + 1);
    m_cursorRow = range.firstRow;
    m_cursorCol = range.firstCol;
    clearSelection();
    m_dirty = true;
    m_status = "Removed the selection";
    return true;
}

void PlanningEditor::setCursor(int row, int col) {
    m_cursorRow = row;
    m_cursorCol = col;
    clampCursor();
}

void PlanningEditor::moveCursor(int dRow, int dCol) {
    clampCursor();
    if (dRow == 0 && dCol < 0 && m_cursorCol == 0 && m_cursorRow > 0) {
        --m_cursorRow;
        m_cursorCol = static_cast<int>(m_lines[m_cursorRow].size());
        return;
    }
    if (dRow == 0 && dCol > 0 && m_cursorCol >= static_cast<int>(m_lines[m_cursorRow].size()) &&
        m_cursorRow + 1 < static_cast<int>(m_lines.size())) {
        ++m_cursorRow;
        m_cursorCol = 0;
        return;
    }
    const std::string& from = m_lines[m_cursorRow];
    size_t col = static_cast<size_t>(m_cursorCol);
    for (int i = 0; i < dCol && col < from.size(); ++i) col = glia::util::nextCluster(from, col);
    for (int i = 0; i > dCol && col > 0; --i) col = glia::util::previousCluster(from, col);
    if (dRow != 0) {  // up and down keep to the column on the screen
        const int shown = glia::util::textWidth(from.substr(0, col));
        m_cursorRow = std::max(0, std::min(m_cursorRow + dRow, static_cast<int>(m_lines.size()) - 1));
        col = glia::util::byteAtColumn(m_lines[m_cursorRow], shown);
    }
    m_cursorCol = static_cast<int>(col);
    clampCursor();
}

void PlanningEditor::moveHome() {
    m_cursorCol = 0;
}

void PlanningEditor::moveEnd() {
    clampCursor();
    m_cursorCol = static_cast<int>(m_lines[m_cursorRow].size());
}

void PlanningEditor::pushUndo() {
    m_undoStack.push_back({m_lines, m_cursorRow, m_cursorCol});
    if (m_undoStack.size() > kMaxUndoSnapshots) m_undoStack.erase(m_undoStack.begin());
    m_redoStack.clear();
}

void PlanningEditor::insertChar(char ch) {
    const std::string text(1, ch);
    insertText(text);
}

void PlanningEditor::insertText(const std::string& text) {
    if (text.empty()) return;
    clampCursor();
    pushUndo();
    m_lines[m_cursorRow].insert(static_cast<size_t>(m_cursorCol), text);
    m_origins[m_cursorRow] = LineOrigin::Human;
    // A combining mark is part of the character before it, so the cursor isn't clamped here.
    m_cursorCol += static_cast<int>(text.size());
    m_dirty = true;
}

int PlanningEditor::cursorColumn() const {
    if (m_cursorRow >= static_cast<int>(m_lines.size())) return 0;
    const std::string& line = m_lines[m_cursorRow];
    return glia::util::textWidth(line.substr(0, static_cast<size_t>(m_cursorCol)));
}

void PlanningEditor::splitLine() {
    clampCursor();
    pushUndo();
    const std::string tail = m_lines[m_cursorRow].substr(static_cast<size_t>(m_cursorCol));
    m_lines[m_cursorRow].erase(static_cast<size_t>(m_cursorCol));
    m_origins[m_cursorRow] = LineOrigin::Human;
    m_lines.insert(m_lines.begin() + m_cursorRow + 1, tail);
    m_origins.insert(m_origins.begin() + m_cursorRow + 1, LineOrigin::Human);
    ++m_cursorRow;
    m_cursorCol = 0;
    m_dirty = true;
}

void PlanningEditor::backspace() {
    clampCursor();
    if (m_cursorCol > 0) {
        pushUndo();
        std::string& line = m_lines[m_cursorRow];
        const size_t end = static_cast<size_t>(m_cursorCol);
        const size_t start = glia::util::previousCluster(line, end);
        line.erase(start, end - start);
        m_origins[m_cursorRow] = LineOrigin::Human;
        m_cursorCol = static_cast<int>(start);
        m_dirty = true;
    } else if (m_cursorRow > 0) {
        pushUndo();
        const int prevLen = static_cast<int>(m_lines[m_cursorRow - 1].size());
        m_lines[m_cursorRow - 1] += m_lines[m_cursorRow];
        m_origins[m_cursorRow - 1] = LineOrigin::Human;
        m_lines.erase(m_lines.begin() + m_cursorRow);
        m_origins.erase(m_origins.begin() + m_cursorRow);
        --m_cursorRow;
        m_cursorCol = prevLen;
        m_dirty = true;
    }
}

void PlanningEditor::deleteChar() {
    clampCursor();
    if (m_cursorCol < static_cast<int>(m_lines[m_cursorRow].size())) {
        pushUndo();
        std::string& line = m_lines[m_cursorRow];
        const size_t start = static_cast<size_t>(m_cursorCol);
        line.erase(start, glia::util::nextCluster(line, start) - start);
        m_origins[m_cursorRow] = LineOrigin::Human;
        m_dirty = true;
    } else if (m_cursorRow + 1 < static_cast<int>(m_lines.size())) {
        pushUndo();
        m_lines[m_cursorRow] += m_lines[m_cursorRow + 1];
        m_origins[m_cursorRow] = LineOrigin::Human;
        m_lines.erase(m_lines.begin() + m_cursorRow + 1);
        m_origins.erase(m_origins.begin() + m_cursorRow + 1);
        m_dirty = true;
    }
}

bool PlanningEditor::setLine(int oneBasedLine, const std::string& text) {
    ensureNonEmpty();
    if (oneBasedLine < 1 || oneBasedLine > static_cast<int>(m_lines.size())) {
        m_status = "Line out of range: " + std::to_string(oneBasedLine);
        return false;
    }
    pushUndo();
    const int idx = oneBasedLine - 1;
    m_lines[idx] = text;
    m_origins[idx] = LineOrigin::Human;
    m_cursorRow = idx;
    m_cursorCol = static_cast<int>(text.size());
    m_dirty = true;
    m_status = "Updated line " + std::to_string(oneBasedLine);
    return true;
}

bool PlanningEditor::insertLine(int oneBasedLine, const std::string& text) {
    ensureNonEmpty();
    if (oneBasedLine < 1 || oneBasedLine > static_cast<int>(m_lines.size()) + 1) {
        m_status = "Insert line out of range: " + std::to_string(oneBasedLine);
        return false;
    }
    pushUndo();
    const int idx = oneBasedLine - 1;
    m_lines.insert(m_lines.begin() + idx, text);
    m_origins.insert(m_origins.begin() + idx, LineOrigin::Human);
    m_cursorRow = idx;
    m_cursorCol = static_cast<int>(text.size());
    m_dirty = true;
    m_status = "Inserted line " + std::to_string(oneBasedLine);
    return true;
}

void PlanningEditor::appendLine(const std::string& text) {
    ensureNonEmpty();
    pushUndo();
    if (m_lines.size() == 1 && m_lines[0].empty()) {
        m_lines[0] = text;
        m_origins[0] = LineOrigin::Human;
        m_cursorRow = 0;
    } else {
        m_lines.push_back(text);
        m_origins.push_back(LineOrigin::Human);
        m_cursorRow = static_cast<int>(m_lines.size()) - 1;
    }
    m_cursorCol = static_cast<int>(text.size());
    m_dirty = true;
    m_status = "Appended line " + std::to_string(m_cursorRow + 1);
}

bool PlanningEditor::removeLine(int oneBasedLine) {
    ensureNonEmpty();
    if (oneBasedLine < 1 || oneBasedLine > static_cast<int>(m_lines.size())) {
        m_status = "Remove line out of range: " + std::to_string(oneBasedLine);
        return false;
    }
    pushUndo();
    const int idx = oneBasedLine - 1;
    m_lines.erase(m_lines.begin() + idx);
    m_origins.erase(m_origins.begin() + idx);
    ensureNonEmpty();
    m_cursorRow = std::min(idx, static_cast<int>(m_lines.size()) - 1);
    m_cursorCol = 0;
    m_dirty = true;
    m_status = "Removed line " + std::to_string(oneBasedLine);
    return true;
}

bool PlanningEditor::undo() {
    if (m_undoStack.empty()) {
        m_status = "Nothing to undo";
        return false;
    }
    m_redoStack.push_back({m_lines, m_cursorRow, m_cursorCol});
    const Snapshot snap = m_undoStack.back();
    m_undoStack.pop_back();
    m_lines = snap.lines;
    m_origins.assign(m_lines.size(), LineOrigin::Human);
    m_cursorRow = snap.cursorRow;
    m_cursorCol = snap.cursorCol;
    clearSelection();
    clampCursor();
    recomputeConflictsFromOrigins();
    m_dirty = (hashLines(m_lines) != m_baseHash);
    m_status = "Undid edit";
    return true;
}

bool PlanningEditor::redo() {
    if (m_redoStack.empty()) {
        m_status = "Nothing to redo";
        return false;
    }
    m_undoStack.push_back({m_lines, m_cursorRow, m_cursorCol});
    const Snapshot snap = m_redoStack.back();
    m_redoStack.pop_back();
    m_lines = snap.lines;
    m_origins.assign(m_lines.size(), LineOrigin::Human);
    m_cursorRow = snap.cursorRow;
    m_cursorCol = snap.cursorCol;
    clearSelection();
    clampCursor();
    recomputeConflictsFromOrigins();
    m_dirty = (hashLines(m_lines) != m_baseHash);
    m_status = "Redid edit";
    return true;
}

void PlanningEditor::recomputeConflictsFromOrigins() {
    m_conflicts.clear();
    size_t i = 0;
    while (i < m_lines.size() && i < m_origins.size()) {
        if (m_origins[i] != LineOrigin::ConflictHuman && m_origins[i] != LineOrigin::ConflictAgent) {
            ++i;
            continue;
        }
        ConflictHunk hunk;
        hunk.startLine = i;
        while (i < m_lines.size() && i < m_origins.size() && m_origins[i] == LineOrigin::ConflictHuman) {
            hunk.humanLines.push_back(m_lines[i]);
            ++i;
        }
        hunk.splitLine = i;
        while (i < m_lines.size() && i < m_origins.size() && m_origins[i] == LineOrigin::ConflictAgent) {
            hunk.agentLines.push_back(m_lines[i]);
            ++i;
        }
        hunk.endLine = i;
        if (hunk.endLine > hunk.startLine) m_conflicts.push_back(std::move(hunk));
    }
}

void PlanningEditor::refreshMetadata() {
    m_presences = readPresences(m_path);
    m_ops = readRecentOps(m_path, 8);
    std::ostringstream sig;
    for (const auto& p : m_presences) {
        sig << p.actor << ':' << p.mode << ':' << p.line << ':' << p.rev << ':' << p.note << '|';
    }
    m_lastPresenceSig = sig.str();
    m_lastOpsCount = m_ops.size();
}

SyncResult PlanningEditor::syncFromDisk() {
    SyncResult result;
    if (m_path.empty()) return result;

    const std::string prevPresenceSig = m_lastPresenceSig;
    const size_t prevOpsCount = m_lastOpsCount;
    refreshMetadata();
    result.presenceChanged = (m_lastPresenceSig != prevPresenceSig || m_lastOpsCount != prevOpsCount);
    for (const auto& op : m_ops) {
        if (op.rev > m_revision) m_revision = op.rev;
    }

    std::vector<std::string> diskLines;
    if (!readLinesFromFile(m_path, diskLines)) return result;
    const uint64_t diskHash = hashLines(diskLines);
    if (diskHash == m_baseHash) return result;

    const bool hadLocalEdits = m_dirty && (hashLines(m_lines) != m_baseHash);
    const MergeOutcome merged = threeWayMerge(m_baseLines, m_lines, diskLines, m_cursorRow);
    m_baseLines = diskLines;
    m_baseHash = diskHash;
    m_lines = merged.lines;
    m_origins = merged.origins;
    if (!hadLocalEdits) {
        const auto savedOrigins = readOrigins(m_path, m_lines.size());
        for (size_t i = 0; i < m_origins.size() && i < savedOrigins.size(); ++i) {
            if (savedOrigins[i] != LineOrigin::Shared) m_origins[i] = savedOrigins[i];
        }
    }
    m_conflicts = merged.conflicts;
    ensureNonEmpty();
    if (m_conflicts.empty()) recomputeConflictsFromOrigins();
    m_cursorRow += merged.cursorRowShift;
    if (m_anchorRow >= 0) m_anchorRow += merged.cursorRowShift;
    clampCursor();
    m_dirty = (hashLines(m_lines) != m_baseHash);
    ++m_revision;

    result.changed = true;
    result.merged = hadLocalEdits;
    result.conflicts = static_cast<int>(m_conflicts.size());
    if (!m_conflicts.empty()) {
        result.summary = "Overlapping edit (" + std::to_string(m_conflicts.size()) + " region(s)) color-coded: c:human, c:agent, or c:both";
    } else if (hadLocalEdits) {
        result.summary = "Merged concurrent agent edits (+" + std::to_string(merged.addedLines) + "/-" +
                         std::to_string(merged.removedLines) + " lines)";
    } else {
        result.summary = "Synced agent update (rev " + std::to_string(m_revision) + ")";
    }
    m_status = result.summary;
    return result;
}

bool PlanningEditor::flushToDisk(const std::string& actor, const std::string& summary) {
    if (m_path.empty()) return false;
    // Optimistic lock-free retry loop: merge any concurrent external edit before atomic swap.
    for (int attempt = 0; attempt < 5; ++attempt) {
        std::vector<std::string> diskLines;
        if (readLinesFromFile(m_path, diskLines)) {
            const uint64_t diskHash = hashLines(diskLines);
            if (diskHash != m_baseHash) {
                const MergeOutcome merged = threeWayMerge(m_baseLines, m_lines, diskLines, m_cursorRow);
                m_baseLines = diskLines;
                m_baseHash = diskHash;
                m_lines = merged.lines;
                m_origins = merged.origins;
                m_conflicts = merged.conflicts;
                ensureNonEmpty();
                m_cursorRow += merged.cursorRowShift;
                if (m_anchorRow >= 0) m_anchorRow += merged.cursorRowShift;
                clampCursor();
            }
        }
        const std::vector<std::string> onDisk = m_baseLines;  // what this save changes
        const std::string serialized = joinLines(m_lines);
        const uint64_t targetHash = hashLines(m_lines);
        if (!atomicWriteFile(m_path, serialized)) {
            m_status = "Failed to save " + m_path.string();
            return false;
        }
        // Verify another writer did not simultaneously replace with a different snapshot.
        std::vector<std::string> verifyLines;
        if (!readLinesFromFile(m_path, verifyLines) || hashLines(verifyLines) == targetHash) {
            // An agent's save is the agent's only in the lines it changes. The others keep whose
            // they were, so that a human's earlier edit isn't shown as the agent's.
            if (actor != "human") {
                size_t outPos = 0;
                size_t basePos = 0;
                for (const auto& blk : diffAgainstBase(onDisk, m_lines)) {
                    outPos += blk.baseStart - basePos;
                    for (size_t k = 0; k < blk.replacement.size() && outPos + k < m_origins.size(); ++k) {
                        m_origins[outPos + k] = LineOrigin::Agent;
                    }
                    outPos += blk.replacement.size();
                    basePos = blk.baseEnd;
                }
            }
            writeOrigins(m_path, m_origins);
            m_baseLines = m_lines;
            m_baseHash = targetHash;
            m_dirty = false;
            ++m_revision;
            appendOp(m_path, {m_revision, actor, nowEpochMs(), summary});
            if (actor == "human") publishHumanPresence("viewing");
            refreshMetadata();
            if (!m_conflicts.empty()) {
                m_status = "Saved with " + std::to_string(m_conflicts.size()) + " overlapping edit(s) (rev " +
                           std::to_string(m_revision) + ")";
            } else {
                const std::string savedAt = formatTimestamp(std::chrono::system_clock::now(), true, false);
                m_status = "Saved rev " + std::to_string(m_revision) + " (" +
                           std::to_string(m_lines.size()) + " lines) at " + savedAt;
            }
            return true;
        }
    }
    m_status = "Concurrent write contention; run Sync (r)";
    return false;
}

bool PlanningEditor::resolveConflict(size_t conflictIndex, ConflictChoice choice) {
    recomputeConflictsFromOrigins();
    if (conflictIndex >= m_conflicts.size()) {
        m_status = "No overlapping edit to resolve";
        return false;
    }
    pushUndo();
    const ConflictHunk hunk = m_conflicts[conflictIndex];
    std::vector<std::string> chosen;
    std::vector<LineOrigin> chosenOrigins;
    if (choice == ConflictChoice::Human) {
        chosen = hunk.humanLines;
        chosenOrigins.assign(chosen.size(), LineOrigin::Human);
    } else if (choice == ConflictChoice::Agent) {
        chosen = hunk.agentLines;
        chosenOrigins.assign(chosen.size(), LineOrigin::Agent);
    } else {
        chosen = hunk.humanLines;
        chosenOrigins.assign(hunk.humanLines.size(), LineOrigin::Human);
        chosen.insert(chosen.end(), hunk.agentLines.begin(), hunk.agentLines.end());
        chosenOrigins.insert(chosenOrigins.end(), hunk.agentLines.size(), LineOrigin::Agent);
    }
    m_lines.erase(m_lines.begin() + static_cast<std::ptrdiff_t>(hunk.startLine),
                  m_lines.begin() + static_cast<std::ptrdiff_t>(hunk.endLine));
    m_origins.erase(m_origins.begin() + static_cast<std::ptrdiff_t>(hunk.startLine),
                    m_origins.begin() + static_cast<std::ptrdiff_t>(hunk.endLine));
    m_lines.insert(m_lines.begin() + static_cast<std::ptrdiff_t>(hunk.startLine), chosen.begin(), chosen.end());
    m_origins.insert(m_origins.begin() + static_cast<std::ptrdiff_t>(hunk.startLine), chosenOrigins.begin(), chosenOrigins.end());
    ensureNonEmpty();
    m_cursorRow = static_cast<int>(std::min(hunk.startLine, m_lines.size() - 1));
    m_cursorCol = 0;
    recomputeConflictsFromOrigins();
    m_dirty = true;
    m_status = "Resolved overlap (" + std::to_string(m_conflicts.size()) + " remaining)";
    return true;
}

void PlanningEditor::publishHumanPresence(const std::string& mode, const std::string& note) {
    if (m_path.empty()) return;
    ActorPresence p;
    p.actor = "human";
    p.mode = mode;
    p.line = m_cursorRow + 1;
    p.rev = m_revision;
    p.note = note;
    p.updatedEpochMs = nowEpochMs();
    writePresence(m_path, p);
}

PlanningEditor::Agent PlanningEditor::agentShown() const {
    Agent shown;
    const long long nowMs = nowEpochMs();
    for (const auto& p : m_presences) {
        if (p.actor == "human") continue;
        const long long ageMs = std::max(0LL, nowMs - p.updatedEpochMs);
        const bool active = ageMs <= kPresenceActiveMs;
        if (!shown.presence || shown.presence->line < 0 || active) shown = {&p, active, ageMs / 1000};
    }
    return shown;
}

void PlanningEditor::render(std::ostream& out, int width, const Style& style, bool editing,
                            bool absoluteTime, bool useUtc) const {
    int agentCursorLine = -1;
    std::string agentSummary = "none active";
    if (const Agent agent = agentShown(); agent.presence) {
        const ActorPresence& p = *agent.presence;
        agentCursorLine = p.line;
        agentSummary = p.actor + " L" + std::to_string(p.line) + " (" +
                       (agent.active ? p.mode : "idle") +
                       (p.note.empty() ? "" : ": " + p.note) + ", " + std::to_string(agent.seconds) + "s ago)";
    }

    const std::string syncBadge = !m_conflicts.empty()
                                      ? style.paint(&Theme::warning, "OVERLAP (" + std::to_string(m_conflicts.size()) + ")")
                                      : (m_dirty ? style.paint(&Theme::warning, "MODIFIED")
                                                 : style.paint(&Theme::success, "SYNCED"));
    const std::string modeBadge = editing ? style.paint(&Theme::highlight, "EDITING")
                                          : style.paint(&Theme::header, "VIEW");

    out << "--- Shared Planning Editor ---\n";
    const std::string rawPath = m_path.string();
    const size_t maxNarrowPath = static_cast<size_t>(std::max(24, width - 10));
    const std::string shownPath = (width < 96 && rawPath.size() > maxNarrowPath)
                                      ? ("..." + rawPath.substr(rawPath.size() - (maxNarrowPath - 3)))
                                      : rawPath;
    if (width >= 96) {
        out << " File: " << rawPath << "  |  Rev: " << m_revision
            << "  |  State: " << syncBadge << "  |  Mode: " << modeBadge
            << "  |  Live Sync: " << (m_liveSync ? "ON" : "OFF") << "\n";
    } else {
        out << " File: " << shownPath << "\n";
        out << " Rev: " << m_revision << "  |  State: " << syncBadge
            << "  |  Mode: " << modeBadge << "  |  Live Sync: " << (m_liveSync ? "ON" : "OFF") << "\n";
    }
    out << " Collaborators: " << style.paint(&Theme::header, "Human L" + std::to_string(m_cursorRow + 1) + ":" + std::to_string(m_cursorCol + 1))
        << "  |  Agent: " << style.paint(&Theme::warning, agentSummary) << "\n";
    if (!m_status.empty()) out << " Status: " << m_status << "\n";

    out << " "
        << link("i", "Enter live multi-line editor (Esc exits, Ctrl+S flushes).", "[i] Edit") << "  "
        << link("w", "Merge and save immediately.", "[w] Save") << "  "
        << link("r", "Pull and 3-way merge external agent edits.", "[r] Sync") << "  "
        << link("a", "Toggle real-time concurrent auto-sync and auto-flush.", "[a] Live:" + std::string(m_liveSync ? "ON" : "OFF")) << "  "
        << link("f", "Open or create a different plan file.", "[f] File") << "  "
        << link("u", "Undo last buffer edit.", "[u] Undo") << "  "
        << link("y", "Redo buffer edit.", "[y] Redo");
    if (width >= 96) {
        out << "   " << style.paint(&Theme::header, "[H] Human") << "  "
            << style.paint(&Theme::warning, "[A] Agent") << "\n";
    } else {
        out << "\n Colors: " << style.paint(&Theme::header, "[H] Human") << "  "
            << style.paint(&Theme::warning, "[A] Agent") << "\n";
    }

    if (!m_conflicts.empty()) {
        out << " " << style.paint(&Theme::warning, "Overlapping edit:") << " "
            << link("c:human", "Keep human lines (blue) for the first overlapping edit.", "[c:human] Keep Human") << "  "
            << link("c:agent", "Keep agent lines (orange) for the first overlapping edit.", "[c:agent] Keep Agent") << "  "
            << link("c:both", "Keep both human and agent lines.", "[c:both] Keep Both") << "\n";
    }

    const int ruleW = std::max(40, width - 2);
    const int textW = std::max(20, width - 12);
    out << std::string(static_cast<size_t>(ruleW), '-') << "\n";
    for (const auto& row : documentRows(textW, style, editing, agentCursorLine)) out << row << "\n";
    out << std::string(static_cast<size_t>(ruleW), '-') << "\n";
    out << " Recent Activity:\n";
    if (m_ops.empty()) {
        out << "  (No collaborative edits recorded yet. Agents can edit " << m_path.string()
            << " directly or via `glia plan`.)\n";
    } else {
        const size_t start = m_ops.size() > 5 ? m_ops.size() - 5 : 0;
        for (size_t i = m_ops.size(); i-- > start;) {
            const auto& op = m_ops[i];
            const auto tp = std::chrono::system_clock::time_point(std::chrono::milliseconds(op.timestampEpochMs));
            out << "  [rev " << op.rev << "] " << formatTimestamp(tp, absoluteTime, useUtc)
                << " (" << op.actor << ") " << op.summary << "\n";
        }
    }
}

// A segment of a line, with what is selected in it highlighted, and the cursor if it is in it.
std::string PlanningEditor::paintSegment(size_t lineIndex, const std::string& text, size_t segStart, size_t segLen, bool lastSegment,
                                         long long cursorAt, const std::string Theme::*textColor, const Style& style) const {
    const std::string chunk = text.substr(segStart, segLen);
    const long long length = static_cast<long long>(chunk.size());
    long long from = 0;
    long long to = 0;
    bool lineBreak = false;  // the end of the line is selected too
    if (hasSelection()) {
        const Range range = selectionRange();
        const int row = static_cast<int>(lineIndex);
        if (row >= range.firstRow && row <= range.lastRow) {
            const long long lineFrom = row == range.firstRow ? range.firstCol : 0;
            const long long lineTo = row == range.lastRow ? range.lastCol : static_cast<long long>(text.size());
            from = std::max(0LL, std::min(length, lineFrom - static_cast<long long>(segStart)));
            to = std::max(0LL, std::min(length, lineTo - static_cast<long long>(segStart)));
            lineBreak = row < range.lastRow && lastSegment;
        }
    }
    std::vector<long long> cuts = {0, from, to, length};
    if (cursorAt >= 0) cuts.push_back(std::min(cursorAt, length));
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    std::string out;
    for (size_t k = 0; k + 1 < cuts.size(); ++k) {
        if (cuts[k] == cursorAt) out += kCursorMark;
        const std::string piece = chunk.substr(static_cast<size_t>(cuts[k]), static_cast<size_t>(cuts[k + 1] - cuts[k]));
        const bool selected = from < to && cuts[k] >= from && cuts[k + 1] <= to;
        out += selected ? style.paint(&Theme::navActive, piece) : textColor ? style.paint(textColor, piece) : piece;
    }
    const bool cursorAtEnd = cursorAt >= 0 && std::min(cursorAt, length) == length;
    if (cursorAtEnd) out += kCursorMark;
    if (lineBreak) out += style.paint(&Theme::navActive, " ");
    else if (cursorAtEnd || out.empty()) out += " ";  // room for the cursor, and something to click on
    return out;
}

std::vector<std::string> PlanningEditor::documentRows(int textW, const Style& style, bool editing, int agentCursorLine, int padTo) const {
    std::vector<std::string> rows;
    // Soft-wraps a printable line into (startOffset, length) segments at word boundaries.
    auto wrapSpans = [&](const std::string& text) {
        std::vector<std::pair<size_t, size_t>> spans;
        if (text.empty()) {
            spans.push_back({0, 0});
            return spans;
        }
        size_t pos = 0;
        while (pos < text.size()) {
            size_t len = 0;
            int used = 0;
            while (pos + len < text.size()) {
                const size_t next = glia::util::nextCluster(text, pos + len);
                const int columns = glia::util::textWidth(text.substr(pos + len, next - pos - len));
                if (len > 0 && used + columns > textW) break;
                used += columns;
                len = next - pos;
            }
            if (pos + len < text.size()) {
                const size_t breakAt = text.rfind(' ', pos + len);
                if (breakAt != std::string::npos && breakAt > pos + (len / 2)) {
                    len = (breakAt - pos) + 1;  // keep trailing space on the wrapped segment for lossless cursor mapping
                }
            }
            spans.push_back({pos, len});
            pos += len;
        }
        return spans;
    };

    const std::string contGutter = style.paint(&Theme::dim, "        | ");

    for (size_t i = 0; i < m_lines.size(); ++i) {
        const int lineNo = static_cast<int>(i) + 1;
        const LineOrigin orig = (i < m_origins.size()) ? m_origins[i] : LineOrigin::Shared;
        std::string badge = "  ";
        const std::string Theme::*gutterColor = &Theme::dim;
        const std::string Theme::*textColor = nullptr;
        if (orig == LineOrigin::ConflictHuman) {
            badge = "H!";
            gutterColor = &Theme::header;
            textColor = &Theme::header;
        } else if (orig == LineOrigin::ConflictAgent) {
            badge = "A!";
            gutterColor = &Theme::error;
            textColor = &Theme::error;
        } else if (lineNo == agentCursorLine) {
            badge = ">A";
            gutterColor = &Theme::warning;
            textColor = &Theme::warning;
        } else if (orig == LineOrigin::Agent) {
            badge = "A ";
            gutterColor = &Theme::warning;
            textColor = &Theme::warning;
        } else if (orig == LineOrigin::Human) {
            badge = "H ";
            gutterColor = &Theme::header;
            textColor = &Theme::header;
        }

        std::ostringstream num;
        num << std::setw(4) << lineNo << ' ' << badge << " | ";
        const std::string gutter = style.paint(gutterColor, num.str());
        const std::string text = glia::util::printable(m_lines[i]);
        const auto spans = wrapSpans(text);

        // The segment with the cursor, while editing.
        size_t cursorSeg = spans.size();
        size_t col = 0;
        if (editing && static_cast<int>(i) == m_cursorRow) {
            col = static_cast<size_t>(std::min(m_cursorCol, static_cast<int>(text.size())));
            cursorSeg = spans.size() - 1;
            for (size_t s = 0; s < spans.size(); ++s) {
                const size_t segEnd = spans[s].first + spans[s].second;
                if (col < segEnd || (col == segEnd && s + 1 == spans.size())) {
                    cursorSeg = s;
                    break;
                }
            }
        }
        for (size_t s = 0; s < spans.size(); ++s) {
            const size_t segStart = spans[s].first;
            const long long cursorAt = s == cursorSeg ? static_cast<long long>(col - segStart) : -1;
            std::string shown = paintSegment(i, text, segStart, spans[s].second, s + 1 == spans.size(), cursorAt, textColor, style);
            if (padTo > 0) shown = padText(shown, padTo);
            const std::string help = s == cursorSeg ? tr("Click to reposition cursor on line {0}.", {std::to_string(lineNo)})
                                     : editing     ? tr("Click to place cursor on line {0}.", {std::to_string(lineNo)})
                                                   : tr("Click or enter line:{0} to edit line {0}. Drag to select, right-click to add to the Taskbox.",
                                                        {std::to_string(lineNo)});
            rows.push_back((s == 0 ? gutter : contGutter) + link("line:" + std::to_string(lineNo) + ":" + std::to_string(segStart), help, shown));
        }
    }

    return rows;
}

Panel PlanningEditor::panel(const PanelSpace& space, const Style& style, bool editing, bool absoluteTime, bool useUtc) const {
    Panel panel;
    panel.title = tr("Shared Planning Editor");
    const auto button = [&](const std::string& key, const std::string& label, const std::string& help) {
        const std::string shown = " " + key + " " + label + " ";
        return link(key, help, style.paint(&Theme::button, fitText(shown, space.text)));
    };
    std::vector<std::string> buttons = {
        button("i", tr("Edit"), tr("Enter live multi-line editor (Esc exits, Ctrl+S flushes).")),
        button("w", tr("Save"), tr("Merge and save immediately.")),
        button("r", tr("Sync"), tr("Pull and 3-way merge external agent edits.")),
        button("a", m_liveSync ? tr("Live: on") : tr("Live: off"), tr("Toggle real-time concurrent auto-sync and auto-flush.")),
        button("f", tr("File"), tr("Open or create a different plan file.")),
        button("u", tr("Undo"), tr("Undo last buffer edit.")),
        button("y", tr("Redo"), tr("Redo buffer edit.")),
        button("t", tr("To Taskbox"), tr("Add the selected text, or the line at the cursor, to the Taskbox. Right-click does it too.")),
    };
    panel.pinned = flow(buttons, space.text);
    if (!m_conflicts.empty()) {
        const std::vector<std::string> choices = {
            style.paint(&Theme::warning, tr("Overlapping edit:")),
            link("c:human", tr("Keep human lines (blue) for the first overlapping edit."), style.paint(&Theme::button, " c:human " + tr("Keep Human") + " ")),
            link("c:agent", tr("Keep agent lines (orange) for the first overlapping edit."), style.paint(&Theme::button, " c:agent " + tr("Keep Agent") + " ")),
            link("c:both", tr("Keep both human and agent lines."), style.paint(&Theme::button, " c:both " + tr("Keep Both") + " ")),
        };
        for (const auto& row : flow(choices, space.text)) panel.pinned.push_back(row);
    }
    panel.pinned.emplace_back();

    const Agent agent = agentShown();
    // The number, the badge and the rule take 10 columns, and the cursor one after the text.
    const int textWidth = std::max(4, space.text - 11);
    panel.lines = documentRows(textWidth, style, editing, agent.presence ? agent.presence->line : -1, textWidth + 1);

    const int width = space.side;
    const auto wrapped = [&](std::vector<std::string>& to, const std::string& text, const std::string Theme::*color) {
        for (const auto& row : wrapWords(text, width)) to.push_back(color ? style.paint(color, row) : row);
    };
    std::vector<std::string> document;
    document.push_back(style.bold(fitText(glia::util::printable(m_path.filename().string()), width)));
    document.push_back(style.paint(&Theme::dim, fitStart(glia::util::printable(m_path.parent_path().string()), width)));
    const std::string state = !m_conflicts.empty()
                                  ? style.paint(&Theme::warning, tr("OVERLAP ({0})", {std::to_string(m_conflicts.size())}))
                              : m_dirty ? style.paint(&Theme::warning, tr("MODIFIED"))
                                        : style.paint(&Theme::success, tr("SYNCED"));
    const std::vector<std::pair<std::string, std::string>> facts = {
        {tr("State"), state},
        {tr("Mode"), editing ? style.paint(&Theme::highlight, tr("EDITING")) : style.paint(&Theme::header, tr("VIEW"))},
        {tr("Revision"), std::to_string(m_revision)},
        {tr("Live sync"), m_liveSync ? tr("ON") : tr("OFF")},
    };
    std::vector<std::pair<std::string, std::string>> shownFacts = facts;
    if (hasSelection()) {
        const auto selected = selectedLines();
        size_t bytes = 0;
        for (const auto& line : selected) bytes += line.size();
        const std::string size = selected.size() > 1 ? trCount("{0} line", "{0} lines", static_cast<long long>(selected.size()))
                                                     : trCount("{0} character", "{0} characters", static_cast<long long>(bytes));
        shownFacts.push_back({tr("Selection"), style.paint(&Theme::navActive, " " + size + " ")});
    }
    for (const auto& row : factRows(style, shownFacts, width)) document.push_back(row);
    panel.side.push_back({tr("Document"), document});

    std::vector<std::string> people;
    people.push_back(style.paint(&Theme::header, fitText("H " + tr("Human") + " L" + std::to_string(m_cursorRow + 1) + ":" +
                                                             std::to_string(cursorColumn() + 1), width)));
    if (agent.presence) {
        const ActorPresence& p = *agent.presence;
        wrapped(people, "A " + glia::util::printable(p.actor) + " L" + std::to_string(p.line) + " " +
                            (agent.active ? tr(glia::util::printable(p.mode)) : tr("idle")) + ", " +
                            tr("{0}s ago", {std::to_string(agent.seconds)}), &Theme::warning);
        if (!p.note.empty()) wrapped(people, glia::util::printable(p.note), &Theme::dim);
    } else {
        people.push_back(style.paint(&Theme::warning, fitText("A " + tr("Agent") + ": " + tr("none active"), width)));
    }
    panel.side.push_back({tr("Collaborators"), people});

    std::vector<std::string> activity;
    if (m_ops.empty()) {
        wrapped(activity, tr("No edits yet. Agents can edit the file or use glia plan."), &Theme::dim);
    }
    for (size_t i = m_ops.size(); i-- > 0;) {
        const auto& op = m_ops[i];
        const auto when = std::chrono::system_clock::time_point(std::chrono::milliseconds(op.timestampEpochMs));
        const std::string who = op.actor == "human" ? tr("Human") : glia::util::printable(op.actor);
        wrapped(activity, "r" + std::to_string(op.rev) + " " + who + ": " +
                              trText(glia::util::printable(op.summary)), nullptr);
        activity.push_back(style.paint(&Theme::dim, fitText("  " + trText(formatTimestamp(when, absoluteTime, useUtc)), width)));
    }
    panel.side.push_back({tr("Recent Activity"), activity, true});
    return panel;
}

} // namespace glia::app
