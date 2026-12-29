#include "app/glia_remove_binaries_cmd.h"
#include "app/command_loader.h"
#include "util/fs_utils.h"
#include "util/shell_utils.h"
#include <cassert>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

void writeBytes(const fs::path& filePath, const std::vector<unsigned char>& bytes) {
    fs::create_directories(filePath.parent_path());
    std::ofstream out(filePath, std::ios::binary);
    assert(out.is_open());
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
}

void writeText(const fs::path& filePath, const std::string& content) {
    fs::create_directories(filePath.parent_path());
    std::ofstream out(filePath, std::ios::binary);
    assert(out.is_open());
    out << content;
    out.close();
}

std::vector<unsigned char> makeElfBytes() {
    std::vector<unsigned char> buf(64, 0);
    buf[0] = 0x7F;
    buf[1] = 'E';
    buf[2] = 'L';
    buf[3] = 'F';
    buf[4] = 2;
    buf[5] = 1;
    buf[6] = 1;
    return buf;
}

std::vector<unsigned char> makePeBytes() {
    std::vector<unsigned char> buf(128, 0);
    buf[0] = 'M';
    buf[1] = 'Z';
    buf[60] = 0x40;
    buf[61] = 0x00;
    buf[62] = 0x00;
    buf[63] = 0x00;
    buf[64] = 'P';
    buf[65] = 'E';
    buf[66] = 0x00;
    buf[67] = 0x00;
    return buf;
}

std::vector<unsigned char> makeMachO64Bytes() {
    std::vector<unsigned char> buf = {0xCF, 0xFA, 0xED, 0xFE, 0x07, 0x00, 0x00, 0x01};
    return buf;
}

std::vector<unsigned char> makeArArchiveBytes() {
    std::string header = "!<arch>\nmember.o        0           0     0     100644  0         `\n";
    std::vector<unsigned char> buf(header.begin(), header.end());
    return buf;
}

std::vector<unsigned char> makePngBytes() {
    std::vector<unsigned char> buf = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00};
    return buf;
}

std::vector<unsigned char> makePdfBytes() {
    std::string hdr = "%PDF-1.7\n%\xE2\xE3\xCF\xD3\n";
    std::vector<unsigned char> buf(hdr.begin(), hdr.end());
    return buf;
}

void runGit(const fs::path& dir, const std::string& args) {
    std::string cmd = "git -C " + glia::util::shellQuote(dir.string()) + " " + args;
    auto res = glia::util::exec(cmd.c_str());
    assert(res.exitCode == 0);
}

fs::path createTempDir(const std::string& suffix) {
    auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path dir = fs::temp_directory_path() / ("glia_rmbin_" + suffix + "_" + std::to_string(stamp));
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    return dir;
}

void testDetectionClassification() {
    std::cout << "Running testDetectionClassification..." << std::endl;
    fs::path tmp = createTempDir("detect");
    auto exts = glia::app::BinaryDetector::standardExtensions();

    fs::path elfNoExt = tmp / "compiled_tool";
    fs::path peNoExt = tmp / "win_tool";
    fs::path machNoExt = tmp / "mac_tool";
    fs::path arNoExt = tmp / "archive_blob";
    fs::path pycFile = tmp / "module.pyc";
    fs::path objFile = tmp / "main.o";
    fs::path versionedSo = tmp / "libsample.so.1.2";
    fs::path mzText = tmp / "notes.txt";
    fs::path pngFile = tmp / "logo.png";
    fs::path pdfFile = tmp / "manual.pdf";
    fs::path cppFile = tmp / "main.cpp";

    writeBytes(elfNoExt, makeElfBytes());
    writeBytes(peNoExt, makePeBytes());
    writeBytes(machNoExt, makeMachO64Bytes());
    writeBytes(arNoExt, makeArArchiveBytes());
    writeBytes(pycFile, {0x55, 0x0D, 0x0D, 0x0A, 0x00, 0x00, 0x00, 0x00});
    writeBytes(objFile, makeElfBytes());
    writeBytes(versionedSo, makeElfBytes());
    writeText(mzText, "MZ is just a plain text prefix with more than sixty-four bytes of ordinary prose here.");
    writeBytes(pngFile, makePngBytes());
    writeBytes(pdfFile, makePdfBytes());
    writeText(cppFile, "int main() { int code = 0; return code; }\n");

    assert(glia::app::BinaryDetector::classifyFile(elfNoExt, exts) == "ELF binary");
    assert(glia::app::BinaryDetector::classifyFile(peNoExt, exts) == "PE binary");
    assert(glia::app::BinaryDetector::classifyFile(machNoExt, exts) == "Mach-O 64-bit binary");
    assert(glia::app::BinaryDetector::classifyFile(arNoExt, exts) == "static archive");
    assert(glia::app::BinaryDetector::classifyFile(pycFile, exts) == "extension (.pyc)");
    assert(glia::app::BinaryDetector::classifyFile(objFile, exts) == "extension (.o)");
    assert(glia::app::BinaryDetector::classifyFile(versionedSo, exts) == "versioned shared library (.so.*)");

    assert(glia::app::BinaryDetector::classifyFile(mzText, exts).empty());
    assert(glia::app::BinaryDetector::classifyFile(pngFile, exts).empty());
    assert(glia::app::BinaryDetector::classifyFile(pdfFile, exts).empty());
    assert(glia::app::BinaryDetector::classifyFile(cppFile, exts).empty());

    std::error_code ec;
    fs::remove_all(tmp, ec);
    std::cout << "testDetectionClassification passed." << std::endl;
}

void testDryRunAndRemovalInGitRepo() {
    std::cout << "Running testDryRunAndRemovalInGitRepo..." << std::endl;
    fs::path repo = createTempDir("gitrepo");
    runGit(repo, "init");
    runGit(repo, "config user.email unit@quantaglia.local");
    runGit(repo, "config user.name UnitRunner");

    // Tracked source, image, and compiled binaries
    writeText(repo / "src" / "app.cpp", "int main() { int code = 0; return code; }\n");
    writeBytes(repo / "assets" / "icon.png", makePngBytes());
    writeBytes(repo / "bin" / "tracked_elf", makeElfBytes());
    writeBytes(repo / "bin" / "tracked_lib.dll", makePeBytes());

    runGit(repo, "add .");
    runGit(repo, "commit -m \"Initial commit with binaries\"");

    // Untracked compiled binaries
    writeBytes(repo / "build" / "untracked.exe", makePeBytes());
    writeBytes(repo / "__pycache__" / "mod.pyc", {0x55, 0x0D, 0x0D, 0x0A, 0x00});

    // Nested git repository whose binaries must be left untouched
    fs::path nested = repo / "workspace" / "subrepo";
    fs::create_directories(nested);
    runGit(nested, "init");
    writeBytes(nested / "nested_tool.exe", makePeBytes());

    // 1. Dry run with flag-before-path ordering
    std::istringstream emptyIn;
    std::ostringstream dryOut;
    glia::app::RemoveBinariesCommand dryCmd(&emptyIn, &dryOut);
    dryCmd.setOptions({{"--dry-run", repo.string()}});
    auto dryRes = dryCmd.execute({"remove-binaries"});
    assert(dryRes.code == glia::core::ExitCode::Success);
    assert(dryOut.str().find("Dry run") != std::string::npos);
    assert(dryOut.str().find("4 binary file(s)") != std::string::npos);
    assert(fs::exists(repo / "bin" / "tracked_elf"));
    assert(fs::exists(repo / "bin" / "tracked_lib.dll"));
    assert(fs::exists(repo / "build" / "untracked.exe"));
    assert(fs::exists(repo / "__pycache__" / "mod.pyc"));
    assert(fs::exists(nested / "nested_tool.exe"));

    // 2. Interactive mode: skip first, confirm second, then quit
    std::istringstream interactiveIn("n\ny\nq\n");
    std::ostringstream interactiveOut;
    glia::app::RemoveBinariesCommand interCmd(&interactiveIn, &interactiveOut);
    auto interRes = interCmd.execute({"remove-binaries", repo.string()});
    assert(interRes.code == glia::core::ExitCode::Success);
    // Candidates sorted alphabetically:
    // 0: __pycache__/mod.pyc (skipped via 'n')
    // 1: bin/tracked_elf (removed via 'y')
    // 2: bin/tracked_lib.dll (skipped via 'q')
    // 3: build/untracked.exe (skipped via 'q')
    assert(fs::exists(repo / "__pycache__" / "mod.pyc"));
    assert(!fs::exists(repo / "bin" / "tracked_elf"));
    assert(fs::exists(repo / "bin" / "tracked_lib.dll"));
    assert(fs::exists(repo / "build" / "untracked.exe"));

    // Verify tracked_elf was removed from git index too
    std::string lsCmd = "git -C " + glia::util::shellQuote(repo.string()) + " ls-files";
    auto lsAfterInteractive = glia::util::exec(lsCmd.c_str());
    assert(lsAfterInteractive.output.find("tracked_elf") == std::string::npos);
    assert(lsAfterInteractive.output.find("tracked_lib.dll") != std::string::npos);

    // 3. Non-interactive removal with --yes removes remaining 3 binaries
    std::istringstream yesIn;
    std::ostringstream yesOut;
    glia::app::RemoveBinariesCommand yesCmd(&yesIn, &yesOut);
    yesCmd.setOptions({{"--yes", ""}});
    auto yesRes = yesCmd.execute({"remove-binaries", repo.string()});
    assert(yesRes.code == glia::core::ExitCode::Success);
    assert(!fs::exists(repo / "__pycache__" / "mod.pyc"));
    assert(!fs::exists(repo / "bin" / "tracked_lib.dll"));
    assert(!fs::exists(repo / "build" / "untracked.exe"));

    // Non-binaries and nested repo binaries must remain intact
    assert(fs::exists(repo / "src" / "app.cpp"));
    assert(fs::exists(repo / "assets" / "icon.png"));
    assert(fs::exists(nested / "nested_tool.exe"));
    assert(fs::exists(repo / ".git" / "HEAD"));

    // Git history must stay intact (1 commit, no auto-commit)
    std::string countCmd = "git -C " + glia::util::shellQuote(repo.string()) + " rev-list --count HEAD";
    auto commitCount = glia::util::exec(countCmd.c_str());
    assert(commitCount.output.find("1") != std::string::npos);

    std::error_code ec;
    fs::remove_all(repo, ec);
    std::cout << "testDryRunAndRemovalInGitRepo passed." << std::endl;
}

void testErrorHandlingAndRulesRegistration() {
    std::cout << "Running testErrorHandlingAndRulesRegistration..." << std::endl;
    fs::path nonRepo = createTempDir("nonrepo");
    writeBytes(nonRepo / "app.exe", makePeBytes());

    std::istringstream in;
    std::ostringstream out;
    glia::app::RemoveBinariesCommand cmd(&in, &out);
    cmd.setOptions({{"--dry-run", ""}});
    auto notRepoRes = cmd.execute({"remove-binaries", nonRepo.string()});
    assert(notRepoRes.code == glia::core::ExitCode::UsageError);
    assert(fs::exists(nonRepo / "app.exe"));

    auto missingRes = cmd.execute({"remove-binaries", (nonRepo / "does_not_exist").string()});
    assert(missingRes.code == glia::core::ExitCode::FilesystemError);

    // Verify rules.xml contains remove-binaries command
    std::string rulesPath = glia::util::findRulesXml();
    auto cmds = glia::app::CommandLoader::loadFromXml(rulesPath);
    bool found = false;
    for (const auto& meta : cmds) {
        if (meta.name == "remove-binaries" && meta.target == "RemoveBinariesCommand") {
            found = true;
            assert(meta.lists.count("extensions") > 0);
            assert(!meta.lists.at("extensions").empty());
            break;
        }
    }
    assert(found);

    std::error_code ec;
    fs::remove_all(nonRepo, ec);
    std::cout << "testErrorHandlingAndRulesRegistration passed." << std::endl;
}

} // namespace

int main() {
    testDetectionClassification();
    testDryRunAndRemovalInGitRepo();
    testErrorHandlingAndRulesRegistration();
    return 0;
}
