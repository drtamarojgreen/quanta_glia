#ifndef GLIA_APP_GLIA_REMOVE_BINARIES_CMD_H
#define GLIA_APP_GLIA_REMOVE_BINARIES_CMD_H

#include "command.h"
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace glia::app {

struct BinaryCandidate {
    std::filesystem::path fullPath;
    std::string repoRelativePath;
    std::string reason;
    bool tracked = false;
    std::uintmax_t sizeBytes = 0;
};

struct BinaryRemovalSummary {
    std::filesystem::path repoRoot;
    std::filesystem::path scanRoot;
    std::vector<BinaryCandidate> candidates;
    std::vector<BinaryCandidate> removed;
    std::vector<BinaryCandidate> skipped;
    std::vector<std::string> errors;
};

class BinaryDetector {
public:
    static std::vector<std::string> standardExtensions();
    static std::string classifyMagicBytes(const std::filesystem::path& filePath);
    static std::string classifyExtension(const std::filesystem::path& filePath,
                                         const std::vector<std::string>& extensions);
    static std::string classifyFile(const std::filesystem::path& filePath,
                                    const std::vector<std::string>& extensions);
};

class RemoveBinariesCommand : public Command {
public:
    RemoveBinariesCommand() = default;
    RemoveBinariesCommand(std::istream* inStream, std::ostream* outStream);

    glia::core::CommandResult execute(const std::vector<std::string>& args) override;

    static bool resolveGitRepoRoot(const std::filesystem::path& targetDir,
                                   std::filesystem::path& outRepoRoot);
    static std::vector<BinaryCandidate> scanRepository(
        const std::filesystem::path& repoRoot,
        const std::filesystem::path& scanRoot,
        const std::vector<std::string>& extensions);

private:
    std::istream* m_in = nullptr;
    std::ostream* m_out = nullptr;

    std::istream& inputStream() const;
    std::ostream& outputStream() const;
    std::vector<std::string> configuredExtensions() const;
};

} // namespace glia::app

#endif
