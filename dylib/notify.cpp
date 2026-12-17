// notify.cpp — attach-time notifications.
// Three channels, none of which require resolving luau_load/lua_pcall:
//   1. macOS user notification via osascript (in-process fork+exec).
//   2. Roblox log file write — appends into the live client log so it
//      shows in Roblox's Developer Console (F9) and in the Analytics tab.
//   3. stderr — Roblox pipes this into its own logger on debug builds.

#include "macxcutor.hpp"
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <spawn.h>
#include <dirent.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>
#include <algorithm>

extern char** environ;

namespace macxcutor {

static void mac_notify(const char* title, const char* body) {
    // osascript -e 'display notification "<body>" with title "<title>" sound name "Glass"'
    char script[1024];
    snprintf(script, sizeof(script),
             "display notification \"%s\" with title \"%s\" sound name \"Glass\"",
             body, title);
    const char* argv[] = { "/usr/bin/osascript", "-e", script, nullptr };
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    int r = posix_spawn(&pid, argv[0], &fa, nullptr,
                        (char* const*)argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    if (r == 0) waitpid(pid, nullptr, WNOHANG);
    macxcutor_log("[notify] mac_notify r=%d pid=%d", r, (int)pid);
}

static std::string find_live_roblox_log(void) {
    // Pick the most recently modified *_last.log in ~/Library/Logs/Roblox/.
    const char* home = getenv("HOME");
    char dir[1024];
    snprintf(dir, sizeof(dir), "%s/Library/Logs/Roblox", home);
    DIR* d = opendir(dir);
    if (!d) return "";
    struct dirent* e;
    std::string best; time_t best_mtime = 0;
    while ((e = readdir(d)) != nullptr) {
        if (!strstr(e->d_name, "_last.log")) continue;
        if (!strstr(e->d_name, "Player")) continue;
        char full[2048];
        snprintf(full, sizeof(full), "%s/%s", dir, e->d_name);
        struct stat st{};
        if (stat(full, &st) != 0) continue;
        if (st.st_mtime > best_mtime) {
            best_mtime = st.st_mtime;
            best = full;
        }
    }
    closedir(d);
    return best;
}

static void append_roblox_log(const char* msg) {
    std::string path = find_live_roblox_log();
    if (path.empty()) { macxcutor_log("[notify] roblox log not found"); return; }
    FILE* f = fopen(path.c_str(), "a");
    if (!f) return;
    time_t t = time(nullptr);
    struct tm* tm = gmtime(&t);
    char ts[64];
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", tm);
    fprintf(f, "%s,000,  INFO [FLog::macxcutor] %s\n", ts, msg);
    fclose(f);
    macxcutor_log("[notify] wrote to %s", path.c_str());
}

static void stderr_notify(const char* msg) {
    fprintf(stderr, "\n*** [FLog::macxcutor] %s ***\n\n", msg);
    fflush(stderr);
}

void send_attach_notification(void) {
    const char* title = "macxcutor";
    char body[256];
    snprintf(body, sizeof(body),
             "attached to RobloxPlayer pid %d (slide 0x%llx)",
             (int)getpid(), (unsigned long long)g_rt.slide);
    mac_notify(title, body);
    append_roblox_log(body);
    stderr_notify(body);
    macxcutor_log("[notify] attach signal sent");
}

} // namespace macxcutor
