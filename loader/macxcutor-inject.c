// macxcutor-inject — spawn RobloxPlayer with DYLD_INSERT_LIBRARIES pointing
// at our dylib, and `MACXCUTOR_HOME` pointing at config dir.
//
// Usage:  macxcutor-inject [/path/to/macxcutor.dylib]
// Requires Roblox.app already ad-hoc re-signed via scripts/sign-roblox.sh.

#include <spawn.h>
#include <unistd.h>
#include <sys/wait.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

extern char** environ;

int main(int argc, char** argv) {
    const char* dylib = argc >= 2 ? argv[1]
                                  : "/Users/lollygags/Desktop/secretsauce/macxcutor/build/macxcutor.dylib";
    struct stat st;
    if (stat(dylib, &st) != 0) { fprintf(stderr, "dylib not found: %s\n", dylib); return 1; }

    const char* home = getenv("HOME");
    char xhome[1024];
    snprintf(xhome, sizeof(xhome), "MACXCUTOR_HOME=%s/Library/Application Support/macxcutor", home);
    mkdir(xhome + strlen("MACXCUTOR_HOME="), 0700);

    char dyld[2048];
    snprintf(dyld, sizeof(dyld), "DYLD_INSERT_LIBRARIES=%s", dylib);

    char* envp[128]; int n = 0;
    envp[n++] = dyld;
    envp[n++] = xhome;
    envp[n++] = (char*)"DYLD_PRINT_LIBRARIES=0";
    for (int i = 0; environ[i] && n < 120; i++) {
        if (strncmp(environ[i], "DYLD_", 5) == 0) continue;
        if (strncmp(environ[i], "MACXCUTOR_HOME=", 14) == 0) continue;
        envp[n++] = environ[i];
    }
    envp[n] = NULL;

    const char* roblox = "/Applications/Roblox.app/Contents/MacOS/RobloxPlayer";
    char* const args[] = { (char*)roblox, NULL };

    pid_t pid = 0;
    int r = posix_spawn(&pid, roblox, NULL, NULL, args, envp);
    if (r != 0) { fprintf(stderr, "posix_spawn: %s\n", strerror(r)); return 2; }
    fprintf(stderr, "spawned pid=%d with dylib=%s\n", pid, dylib);
    return 0;
}
