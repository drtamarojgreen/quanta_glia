#include "../util/shell_utils.h"
#include "environment.h"
#include <filesystem>
#include <cstdlib>
#include <chrono>

namespace fs = std::filesystem;

Environment::Environment(const std::string& tempBaseDir) : tempBaseDir(tempBaseDir) {
    createNewRunDirectory();
}

void Environment::createNewRunDirectory() {
    static int counter = 0;
    auto ts = std::chrono::system_clock::now().time_since_epoch().count();
    // Create the run directory within tempBaseDir
    fs::path newWorkingDir = fs::path(tempBaseDir) / ("run_" + std::to_string(ts) + "_" + std::to_string(counter++));
    fs::create_directories(newWorkingDir); // Use create_directories to ensure parent exists
    workingDir = newWorkingDir.string();
}

// Whole but for .git. A link to a file is copied as the file, so that make can't write through it
// to the original. A link to a directory is kept only if it points inside the project.
static void copyProject(const fs::path& root, const fs::path& from, const fs::path& to) {
    fs::create_directories(to);
    for (const auto& entry : fs::directory_iterator(from)) {
        const fs::path name = entry.path().filename();
        if (name == ".git") continue;
        std::error_code error;
        if (fs::is_symlink(entry.symlink_status())) {
            const auto target = fs::status(entry.path(), error);
            if (error) continue; // It points nowhere
            if (fs::is_regular_file(target)) {
                fs::copy_file(entry.path(), to / name, fs::copy_options::overwrite_existing);
            } else if (fs::is_directory(target)) {
                const fs::path link = fs::read_symlink(entry.path());
                const fs::path inRoot = (from / link).lexically_normal().lexically_relative(root.lexically_normal());
                if (link.is_absolute() || inRoot.empty() || *inRoot.begin() == "..") continue;
                fs::create_directory_symlink(link, to / name, error);
            }
        } else if (entry.is_directory()) {
            copyProject(root, entry.path(), to / name);
        } else if (entry.is_regular_file()) {
            fs::copy_file(entry.path(), to / name, fs::copy_options::overwrite_existing);
        }
    }
}

void Environment::copySource(const std::string& srcDir) {
    const fs::path root = fs::canonical(srcDir);
    copyProject(root, root, workingDir);
}

int Environment::runCommand(const std::string& command) {
#ifdef _WIN32
    const std::string changeDirectory = "cd /d "; // Otherwise the drive stays, and make builds what is there
#else
    const std::string changeDirectory = "cd ";
#endif
    std::string fullCommand = changeDirectory + glia::util::shellQuote(workingDir) + " && " + command;
    return std::system(fullCommand.c_str());
}
