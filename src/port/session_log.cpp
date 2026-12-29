// Backstreet Billiards PC port by djultra64.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {
namespace fs = std::filesystem;

constexpr std::string_view sessionName = "backstreet-billiards-";
constexpr std::string_view freezeName = "psx_freeze_dump_";
constexpr size_t keptSessions = 10;
constexpr size_t keptFreezes = 1; // One dump can take 78 MB.

// The crash handler reads these, so they never allocate after the start.
char folder[1024];
char reportName[64] = "psx_last_run_report.json";

bool hasTerminal() {
#ifdef _WIN32
    const int file = _fileno(stderr);
    return file >= 0 && _isatty(file);
#else
    return isatty(STDERR_FILENO);
#endif
}

// The names carry the date, so their order is the order of the sessions.
void prune(const fs::path& logs, std::string_view prefix, std::string_view extension, size_t kept) {
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::directory_iterator it(logs, error), end; !error && it != end; it.increment(error))
        if (it->path().filename().string().starts_with(prefix) && it->path().extension() == extension)
            files.push_back(it->path());
    if (files.size() <= kept) return;
    std::sort(files.begin(), files.end());
    files.resize(files.size() - kept);
    for (const auto& file : files) fs::remove(file, error);
}

std::string sessionStamp() {
    const std::time_t now = std::time(nullptr);
    char text[32] = "session";
    if (const std::tm* local = std::localtime(&now))
        std::strftime(text, sizeof text, "%Y%m%d-%H%M%S", local);
    return text;
}

void redirectOutput(const std::string& file) {
    if (!std::freopen(file.c_str(), "a", stderr)) return;
    std::freopen(file.c_str(), "a", stdout);
#ifdef _WIN32
    // Windows has no line buffering.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
#else
    std::setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
    std::setvbuf(stderr, nullptr, _IOLBF, BUFSIZ);
#endif
}
} // namespace

extern "C" const char* bb_log_path(const char* name) {
    thread_local char path[1100];
    std::snprintf(path, sizeof path, "%s%s", folder, name);
    return path;
}

extern "C" const char* bb_report_path() { return bb_log_path(reportName); }

extern "C" void bb_start_log(const char* player_directory) {
    const fs::path logs = fs::path(player_directory) / "logs";
    std::error_code error;
    fs::create_directories(logs, error);
    if (error) return;
    // Room for this session's own files.
    prune(logs, sessionName, ".log", keptSessions - 1);
    prune(logs, sessionName, ".json", keptSessions - 1);
    prune(logs, freezeName, ".json", keptFreezes);

    const std::string session = std::string(sessionName) + sessionStamp();
    std::snprintf(folder, sizeof folder, "%s/", logs.string().c_str());
    std::snprintf(reportName, sizeof reportName, "%s.json", session.c_str());
    if (!hasTerminal()) redirectOutput(bb_log_path((session + ".log").c_str()));
    std::fprintf(stderr, "Backstreet Billiards Recompiled %s on %s (%s)\n",
                 BB_VERSION, SDL_GetPlatform(), session.c_str());
}
