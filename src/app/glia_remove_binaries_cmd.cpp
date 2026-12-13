#include "glia_remove_binaries_cmd.h"
#include "../util/shell_utils.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_map>

namespace fs = std::filesystem;

namespace glia::app {

namespace {

std::string toLowerCopy(const std::string& text) {
    std::string lowered = text;
    for (char& ch : lowered) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return lowered;
}

std::string trimWhitespace(const std::string& text) {
    size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) {
        ++start;
    }
    size_t end = text.size();
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    std::string trimmed = text.substr(start, end - start);
    return trimmed;
}

std::string stderrRedirect() {
#ifdef _WIN32
    std::string redir = " 2>NUL";
    return redir;
#else
    std::string redir = " 2>/dev/null";
    return redir;
#endif
}

std::vector<std::string> splitNulSeparated(const std::string& text) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\0', start);
        if (end == std::string::npos) {
            std::string tail = text.substr(start);
            if (!tail.empty()) {
                parts.push_back(tail);
            }
            break;
        }
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

std::string lookupKey(const std::string& relPath) {
#ifdef _WIN32
    std::string key = toLowerCopy(relPath);
    return key;
#else
    return relPath;
#endif
}

bool hasVersionedSharedLibSuffix(const std::string& loweredFileName) {
    size_t pos = loweredFileName.find(".so.");
    if (pos == std::string::npos) {
        return false;
    }
    size_t idx = pos + 4;
    if (idx >= loweredFileName.size()) {
        return false;
    }
    bool sawDigit = false;
    while (idx < loweredFileName.size()) {
        char ch = loweredFileName[idx];
        if (std::isdigit(static_cast<unsigned char>(ch))) {
            sawDigit = true;
        } else if (ch != '.') {
            return false;
        }
        ++idx;
    }
    return sawDigit;
}

bool matchBytes4(const std::array<unsigned char, 64>& buf,
                 std::streamsize count,
                 unsigned char b0,
                 unsigned char b1,
                 unsigned char b2,
                 unsigned char b3) {
    if (count < 4) {
        return false;
    }
    bool ok = (buf[0] == b0 && buf[1] == b1 && buf[2] == b2 && buf[3] == b3);
    return ok;
}

std::uint32_t readU32LE(const std::array<unsigned char, 64>& buf, size_t offset) {
    std::uint32_t v0 = static_cast<std::uint32_t>(buf[offset]);
    std::uint32_t v1 = static_cast<std::uint32_t>(buf[offset + 1]) << 8;
    std::uint32_t v2 = static_cast<std::uint32_t>(buf[offset + 2]) << 16;
    std::uint32_t v3 = static_cast<std::uint32_t>(buf[offset + 3]) << 24;
    return v0 | v1 | v2 | v3;
}

std::uint32_t readU32BE(const std::array<unsigned char, 64>& buf, size_t offset) {
    std::uint32_t v0 = static_cast<std::uint32_t>(buf[offset]) << 24;
    std::uint32_t v1 = static_cast<std::uint32_t>(buf[offset + 1]) << 16;
    std::uint32_t v2 = static_cast<std::uint32_t>(buf[offset + 2]) << 8;
    std::uint32_t v3 = static_cast<std::uint32_t>(buf[offset + 3]);
    return v0 | v1 | v2 | v3;
}

std::uint16_t readU16BE(const std::array<unsigned char, 64>& buf, size_t offset) {
    std::uint16_t v0 = static_cast<std::uint16_t>(buf[offset]) << 8;
    std::uint16_t v1 = static_cast<std::uint16_t>(buf[offset + 1]);
    return static_cast<std::uint16_t>(v0 | v1);
}

std::string formatBytes(std::uintmax_t bytes) {
    std::ostringstream oss;
    if (bytes >= 1024ULL * 1024ULL) {
        double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
        oss << std::fixed << std::setprecision(2) << mb << " MB";
    } else if (bytes >= 1024ULL) {
        double kb = static_cast<double>(bytes) / 1024.0;
        oss << std::fixed << std::setprecision(1) << kb << " KB";
    } else {
        oss << bytes << " B";
    }
    return oss.str();
}

std::unordered_map<std::string, std::string> queryTrackedFiles(const fs::path& repoRoot) {
    std::unordered_map<std::string, std::string> tracked;
    std::string cmd = "git -C " + glia::util::shellQuote(repoRoot.string()) +
                      " ls-files -z" + stderrRedirect();
    auto res = glia::util::exec(cmd.c_str());
    if (res.exitCode != 0) {
        return tracked;
    }
    for (const auto& entry : splitNulSeparated(res.output)) {
        if (!entry.empty()) {
            tracked[lookupKey(entry)] = entry;
        }
    }
    return tracked;
}

void printUsage(std::ostream& out) {
    out << "Usage: glia remove-binaries [path] [--dry-run] [--yes|-y]\n"
        << "  path         Target repository directory (uses current directory if omitted)\n"
        << "  --dry-run    List detected binaries without removing any files\n"
        << "  --yes, -y    Remove all detected binaries without prompting\n"
        << "  --help, -h   Show this usage message\n";
}

} // namespace

std::vector<std::string> BinaryDetector::standardExtensions() {
    std::vector<std::string> exts = {
        ".exe", ".dll", ".so", ".dylib",
        ".o", ".obj", ".a", ".lib",
        ".pyc", ".class"
    };
    return exts;
}

std::string BinaryDetector::classifyExtension(const fs::path& filePath,
                                              const std::vector<std::string>& extensions) {
    std::string loweredExt = toLowerCopy(filePath.extension().string());
    if (!loweredExt.empty()) {
        for (const auto& configured : extensions) {
            std::string normalized = toLowerCopy(configured);
            if (!normalized.empty() && normalized[0] != '.') {
                normalized = "." + normalized;
            }
            if (loweredExt == normalized) {
                std::string label = "extension (" + loweredExt + ")";
                return label;
            }
        }
    }

    std::string loweredName = toLowerCopy(filePath.filename().string());
    if (hasVersionedSharedLibSuffix(loweredName)) {
        std::string label = "versioned shared library (.so.*)";
        return label;
    }
    std::string none;
    return none;
}

std::string BinaryDetector::classifyMagicBytes(const fs::path& filePath) {
    std::ifstream file(filePath, std::ios::binary);
    if (!file.is_open()) {
        std::string none;
        return none;
    }

    std::array<unsigned char, 64> header{};
    file.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
    std::streamsize bytesRead = file.gcount();
    if (bytesRead < 4) {
        std::string none;
        return none;
    }

    // ELF executable, shared library, or relocatable object
    if (matchBytes4(header, bytesRead, 0x7F, 'E', 'L', 'F')) {
        std::string label = "ELF binary";
        return label;
    }

    // PE/COFF binary: require DOS MZ header plus valid PE\0\0 signature at e_lfanew
    if (bytesRead >= 64 && header[0] == 'M' && header[1] == 'Z') {
        std::uint32_t peOffset = readU32LE(header, 60);
        if (peOffset >= 64 && peOffset < 1048576U) {
            file.clear();
            file.seekg(static_cast<std::streamoff>(peOffset), std::ios::beg);
            std::array<unsigned char, 4> peSig{};
            file.read(reinterpret_cast<char*>(peSig.data()), 4);
            if (file.gcount() == 4 &&
                peSig[0] == 'P' && peSig[1] == 'E' && peSig[2] == 0 && peSig[3] == 0) {
                std::string label = "PE binary";
                return label;
            }
        }
    }

    // Mach-O 32-bit and 64-bit (big-endian and little-endian)
    if (matchBytes4(header, bytesRead, 0xFE, 0xED, 0xFA, 0xCE) ||
        matchBytes4(header, bytesRead, 0xCE, 0xFA, 0xED, 0xFE)) {
        std::string label = "Mach-O 32-bit binary";
        return label;
    }
    if (matchBytes4(header, bytesRead, 0xFE, 0xED, 0xFA, 0xCF) ||
        matchBytes4(header, bytesRead, 0xCF, 0xFA, 0xED, 0xFE)) {
        std::string label = "Mach-O 64-bit binary";
        return label;
    }

    // Universal Mach-O fat binary or Java class bytecode
    if (matchBytes4(header, bytesRead, 0xCA, 0xFE, 0xBA, 0xBE) && bytesRead >= 8) {
        std::uint32_t nfatArch = readU32BE(header, 4);
        std::uint16_t javaMajor = readU16BE(header, 6);
        if (nfatArch >= 1 && nfatArch <= 32) {
            std::string label = "Mach-O universal binary";
            return label;
        }
        if (javaMajor >= 45 && javaMajor <= 90) {
            std::string label = "Java class binary";
            return label;
        }
    }
    if (matchBytes4(header, bytesRead, 0xBE, 0xBA, 0xFE, 0xCA) ||
        matchBytes4(header, bytesRead, 0xCA, 0xFE, 0xBA, 0xBF) ||
        matchBytes4(header, bytesRead, 0xBF, 0xBA, 0xFE, 0xCA)) {
        std::string label = "Mach-O universal binary";
        return label;
    }

    // Unix static archive / COFF import archive ("!<arch>\n")
    if (bytesRead >= 8 && std::memcmp(header.data(), "!<arch>\n", 8) == 0) {
        std::string label = "static archive";
        return label;
    }

    std::string none;
    return none;
}

std::string BinaryDetector::classifyFile(const fs::path& filePath,
                                         const std::vector<std::string>& extensions) {
    std::string extReason = classifyExtension(filePath, extensions);
    if (!extReason.empty()) {
        return extReason;
    }
    std::string magicReason = classifyMagicBytes(filePath);
    return magicReason;
}

RemoveBinariesCommand::RemoveBinariesCommand(std::istream* inStream, std::ostream* outStream)
    : m_in(inStream), m_out(outStream) {}

std::istream& RemoveBinariesCommand::inputStream() const {
    if (m_in != nullptr) {
        return *m_in;
    }
    return std::cin;
}

std::ostream& RemoveBinariesCommand::outputStream() const {
    if (m_out != nullptr) {
        return *m_out;
    }
    return std::cout;
}

std::vector<std::string> RemoveBinariesCommand::configuredExtensions() const {
    auto it = m_meta.lists.find("extensions");
    if (it != m_meta.lists.end() && !it->second.empty()) {
        return it->second;
    }
    std::vector<std::string> standard = BinaryDetector::standardExtensions();
    return standard;
}

bool RemoveBinariesCommand::resolveGitRepoRoot(const fs::path& targetDir,
                                               fs::path& outRepoRoot) {
    std::string cmd = "git -C " + glia::util::shellQuote(targetDir.string()) +
                      " rev-parse --show-toplevel" + stderrRedirect();
    auto res = glia::util::exec(cmd.c_str());
    if (res.exitCode != 0) {
        return false;
    }
    std::string rootText = trimWhitespace(res.output);
    if (rootText.empty()) {
        return false;
    }
    std::error_code ec;
    fs::path canonicalRoot = fs::weakly_canonical(fs::path(rootText), ec);
    if (ec) {
        outRepoRoot = fs::path(rootText);
    } else {
        outRepoRoot = canonicalRoot;
    }
    return true;
}

std::vector<BinaryCandidate> RemoveBinariesCommand::scanRepository(
    const fs::path& repoRoot,
    const fs::path& scanRoot,
    const std::vector<std::string>& extensions) {
    std::vector<BinaryCandidate> results;
    std::unordered_map<std::string, std::string> trackedMap = queryTrackedFiles(repoRoot);

    std::error_code iterEc;
    fs::recursive_directory_iterator it(
        scanRoot,
        fs::directory_options::skip_permission_denied,
        iterEc);
    fs::recursive_directory_iterator end;

    while (!iterEc && it != end) {
        const fs::directory_entry& entry = *it;
        fs::path currentPath = entry.path();
        std::string fileName = currentPath.filename().string();

        std::error_code statusEc;
        bool isSym = entry.is_symlink(statusEc);
        if (statusEc || isSym) {
            if (!statusEc && entry.is_directory(statusEc)) {
                it.disable_recursion_pending();
            }
            it.increment(iterEc);
            continue;
        }

        bool isDir = entry.is_directory(statusEc);
        if (!statusEc && isDir) {
            // Never inspect .git internals or descend into nested git repositories.
            if (fileName == ".git") {
                it.disable_recursion_pending();
                it.increment(iterEc);
                continue;
            }
            std::error_code nestedEc;
            if (fs::exists(currentPath / ".git", nestedEc) && !nestedEc) {
                it.disable_recursion_pending();
                it.increment(iterEc);
                continue;
            }
            it.increment(iterEc);
            continue;
        }

        bool isReg = entry.is_regular_file(statusEc);
        if (!statusEc && isReg) {
            std::string reason = BinaryDetector::classifyFile(currentPath, extensions);
            if (!reason.empty()) {
                std::error_code relEc;
                fs::path relPath = fs::relative(currentPath, repoRoot, relEc);
                std::string relStr = relEc ? currentPath.generic_string() : relPath.generic_string();

                BinaryCandidate cand;
                cand.fullPath = currentPath;
                cand.repoRelativePath = relStr;
                cand.reason = reason;

                auto trackedIt = trackedMap.find(lookupKey(relStr));
                if (trackedIt != trackedMap.end()) {
                    cand.tracked = true;
                    cand.repoRelativePath = trackedIt->second;
                }

                std::error_code sizeEc;
                std::uintmax_t sz = entry.file_size(sizeEc);
                cand.sizeBytes = sizeEc ? 0 : sz;
                results.push_back(std::move(cand));
            }
        }

        it.increment(iterEc);
    }

    std::sort(results.begin(), results.end(),
              [](const BinaryCandidate& a, const BinaryCandidate& b) {
                  bool less = a.repoRelativePath < b.repoRelativePath;
                  return less;
              });
    return results;
}

glia::core::CommandResult RemoveBinariesCommand::execute(const std::vector<std::string>& args) {
    std::ostream& out = outputStream();
    std::istream& in = inputStream();

    bool dryRun = false;
    bool assumeYes = false;
    bool showHelp = false;
    std::string targetArg;

    for (const auto& [opt, val] : m_options) {
        if (opt == "--dry-run" || opt == "-n") {
            dryRun = true;
            if (!val.empty() && targetArg.empty()) {
                targetArg = val;
            }
        } else if (opt == "--yes" || opt == "-y") {
            assumeYes = true;
            if (!val.empty() && targetArg.empty()) {
                targetArg = val;
            }
        } else if (opt == "--help" || opt == "-h") {
            showHelp = true;
        } else {
            out << "Unknown option: " << opt << "\n";
            printUsage(out);
            glia::core::CommandResult usageErr{
                glia::core::ExitCode::UsageError,
                "Unknown option: " + opt
            };
            return usageErr;
        }
    }

    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--dry-run" || arg == "-n") {
            dryRun = true;
        } else if (arg == "--yes" || arg == "-y") {
            assumeYes = true;
        } else if (arg == "--help" || arg == "-h" || arg == "help") {
            showHelp = true;
        } else if (targetArg.empty()) {
            targetArg = arg;
        } else {
            printUsage(out);
            glia::core::CommandResult usageErr{
                glia::core::ExitCode::UsageError,
                "Unexpected extra argument: " + arg
            };
            return usageErr;
        }
    }

    if (showHelp) {
        printUsage(out);
        glia::core::CommandResult ok{glia::core::ExitCode::Success, ""};
        return ok;
    }

    std::error_code ec;
    fs::path rawTarget = targetArg.empty() ? fs::current_path(ec) : fs::path(targetArg);
    if (ec) {
        glia::core::CommandResult fsErr{
            glia::core::ExitCode::FilesystemError,
            "Unable to resolve target directory"
        };
        return fsErr;
    }

    if (!fs::exists(rawTarget, ec) || ec) {
        glia::core::CommandResult fsErr{
            glia::core::ExitCode::FilesystemError,
            "Path does not exist: " + rawTarget.string()
        };
        return fsErr;
    }
    if (!fs::is_directory(rawTarget, ec) || ec) {
        glia::core::CommandResult fsErr{
            glia::core::ExitCode::FilesystemError,
            "Path is not a directory: " + rawTarget.string()
        };
        return fsErr;
    }

    fs::path scanRoot = fs::weakly_canonical(rawTarget, ec);
    if (ec) {
        scanRoot = rawTarget;
    }

    fs::path repoRoot;
    if (!resolveGitRepoRoot(scanRoot, repoRoot)) {
        glia::core::CommandResult notRepo{
            glia::core::ExitCode::UsageError,
            "Target path is not inside a Git repository: " + scanRoot.string()
        };
        return notRepo;
    }

    std::vector<std::string> extensions = configuredExtensions();
    std::vector<BinaryCandidate> candidates = scanRepository(repoRoot, scanRoot, extensions);

    if (candidates.empty()) {
        out << "No compiled binaries found in " << scanRoot.string() << "\n";
        glia::core::CommandResult noneResult{
            glia::core::ExitCode::Success,
            "0 binaries found"
        };
        return noneResult;
    }

    size_t trackedCount = 0;
    std::uintmax_t totalBytes = 0;
    for (const auto& cand : candidates) {
        if (cand.tracked) {
            ++trackedCount;
        }
        totalBytes += cand.sizeBytes;
    }
    size_t untrackedCount = candidates.size() - trackedCount;

    if (dryRun) {
        out << "Dry run for repository: " << repoRoot.string() << "\n";
        for (const auto& cand : candidates) {
            out << "  [" << (cand.tracked ? "tracked" : "untracked") << "] "
                << cand.repoRelativePath
                << " (" << cand.reason << ", " << formatBytes(cand.sizeBytes) << ")\n";
        }
        out << "Found " << candidates.size() << " binary file(s) ("
            << trackedCount << " tracked, " << untrackedCount << " untracked, "
            << formatBytes(totalBytes) << " total). Dry run: no files removed.\n";
        glia::core::CommandResult dryResult{
            glia::core::ExitCode::Success,
            "Dry run complete: " + std::to_string(candidates.size()) + " binary file(s) found"
        };
        return dryResult;
    }

    size_t removedCount = 0;
    size_t skippedCount = 0;
    size_t failedCount = 0;
    bool removeAll = assumeYes;
    bool aborted = false;

    for (const auto& cand : candidates) {
        bool shouldRemove = removeAll;
        if (!removeAll && !aborted) {
            out << "Remove [" << (cand.tracked ? "tracked" : "untracked") << "] "
                << cand.repoRelativePath
                << " (" << cand.reason << ", " << formatBytes(cand.sizeBytes)
                << ")? [y/N/a/q]: ";
            out.flush();
            std::string answer;
            if (!std::getline(in, answer)) {
                aborted = true;
            } else {
                std::string trimmed = trimWhitespace(answer);
                if (!trimmed.empty()) {
                    char c = static_cast<char>(std::tolower(static_cast<unsigned char>(trimmed[0])));
                    if (c == 'y') {
                        shouldRemove = true;
                    } else if (c == 'a') {
                        removeAll = true;
                        shouldRemove = true;
                    } else if (c == 'q') {
                        aborted = true;
                    }
                }
            }
        }

        if (aborted || !shouldRemove) {
            ++skippedCount;
            continue;
        }

        bool ok = false;
        if (cand.tracked) {
            std::string rmCmd = "git -C " + glia::util::shellQuote(repoRoot.string()) +
                                " rm -f -- " + glia::util::shellQuote(cand.repoRelativePath) +
                                stderrRedirect();
            auto res = glia::util::exec(rmCmd.c_str());
            ok = (res.exitCode == 0);
        } else {
            std::error_code rmEc;
            ok = fs::remove(cand.fullPath, rmEc) && !rmEc;
        }

        if (ok) {
            ++removedCount;
            out << "Removed [" << (cand.tracked ? "tracked" : "untracked") << "] "
                << cand.repoRelativePath << "\n";
        } else {
            ++failedCount;
            out << "Failed to remove [" << (cand.tracked ? "tracked" : "untracked") << "] "
                << cand.repoRelativePath << "\n";
        }
    }

    std::ostringstream summary;
    summary << "Removed " << removedCount << " binary file(s)";
    if (skippedCount > 0) {
        summary << ", skipped " << skippedCount;
    }
    if (failedCount > 0) {
        summary << ", failed " << failedCount;
    }

    if (failedCount > 0 && removedCount > 0) {
        glia::core::CommandResult partial{glia::core::ExitCode::PartialSuccess, summary.str()};
        return partial;
    }
    if (failedCount > 0 && removedCount == 0) {
        glia::core::CommandResult fail{glia::core::ExitCode::InternalFailure, summary.str()};
        return fail;
    }
    glia::core::CommandResult okResult{glia::core::ExitCode::Success, summary.str()};
    return okResult;
}

} // namespace glia::app
