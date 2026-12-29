#ifndef GLIA_UTIL_LOCAL_UPDATE_H
#define GLIA_UTIL_LOCAL_UPDATE_H

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Makes the tracked files of a local repository those of a source directory, which needn't be a
// repository: what changed is replaced, what is absent from the source is removed, and what the
// source adds is added.
//
// What the source's ignore rules match is neither copied nor removed, and nor are compiled files
// that the local repository doesn't track, or what is in a submodule. A file with uncommitted
// changes in the local repository is left and listed, as it couldn't be got back. Nor are links
// changed in a repository that checks them out as files (core.symlinks=false, as on Windows), nor
// files renamed only in letter case in one that ignores case (core.ignorecase=true).
//
// Nothing is written to the source, nor anywhere before apply. Nothing is fetched or pushed.
namespace glia::util::update {

enum class Action { Add, Replace, Remove, Ready };
enum class Reason { Uncommitted, Blocked, Ignored, Artifact, Submodule, Hidden, Link, Case };

struct Change {
    Action action;
    std::string path;
    std::string mode;  // and content that the file is to have, both empty for one that is removed
    std::string blob;
    bool removes() const;
};

struct Left {
    Reason reason;
    std::string path;
};

// Whether a file of the source is a build's output, such as a program or an object file.
using ArtifactCheck = std::function<bool(const std::filesystem::path&)>;

struct Plan {
    std::string problem;  // why nothing can be done, or ""
    std::filesystem::path source;
    std::filesystem::path local;
    std::string branch;
    std::string localHead;
    std::string upstream;  // empty without one
    int ahead = 0;         // of it, and behind it, as of the last fetch
    int behind = 0;
    int tracked = 0;       // files in the local repository
    std::vector<Change> changes;   // removals first, as they are what to look at
    std::vector<Left> skipped;     // to look at: it should have changed and couldn't
    std::vector<Left> excluded;    // left on purpose, as ignored files are
    std::vector<std::string> ignoredInSource;  // not copied. A directory is one entry

    int count(Action action) const;
    // Removing most of the repository is more often the wrong source directory than a change.
    bool removesMost() const;
};

char letter(Action action);
const char* describe(Action action);  // in English
const char* describe(Reason reason);

Plan prepare(const std::string& source, const std::string& local, const ArtifactCheck& isArtifact);
// Writes the changes to the working tree, all of them or none. Returns what went wrong, or "".
std::string apply(const Plan& shown, const ArtifactCheck& isArtifact);
std::string suggestedMessage(const Plan& plan);
// Commits those files and no others. Returns what went wrong, or "".
std::string commit(const Plan& applied, const std::string& message, const ArtifactCheck& isArtifact);

}

#endif
