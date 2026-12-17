// Unix domain socket server.
// Protocol: 4-byte LE length | payload bytes of Luau source.
// Response: 4-byte LE length | payload bytes of result text.

#include "macxcutor.hpp"
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <unistd.h>
#include <pthread.h>
#include <cstring>
#include <cstdlib>
#include <cstdio>

namespace macxcutor {

static int g_listen_fd = -1;

static ssize_t full_read(int fd, void* buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = recv(fd, (char*)buf + got, n - got, 0);
        if (r <= 0) return r;
        got += r;
    }
    return (ssize_t)got;
}

static void* conn_thread(void* p) {
    int fd = (int)(intptr_t)p;
    while (true) {
        uint32_t len = 0;
        if (full_read(fd, &len, 4) != 4) break;
        if (len == 0 || len > 1024*1024) { macxcutor_log("[ipc] bad len %u", len); break; }
        std::string src(len, '\0');
        if (full_read(fd, src.data(), len) != (ssize_t)len) break;
        macxcutor_log("[ipc] script enqueued len=%u", len);
        ipc_enqueue(std::move(src));
        const char* ack = "queued";
        uint32_t al = (uint32_t)strlen(ack);
        send(fd, &al, 4, 0);
        send(fd, ack, al, 0);
    }
    close(fd);
    return nullptr;
}

static void* accept_thread(void*) {
    while (true) {
        struct sockaddr_un addr{};
        socklen_t sl = sizeof(addr);
        int cfd = accept(g_listen_fd, (struct sockaddr*)&addr, &sl);
        if (cfd < 0) { if (errno == EINTR) continue; break; }
        macxcutor_log("[ipc] accept fd=%d", cfd);
        pthread_t th;
        pthread_create(&th, nullptr, conn_thread, (void*)(intptr_t)cfd);
        pthread_detach(th);
    }
    return nullptr;
}

bool ipc_start(void) {
    const char* home = getenv("HOME");
    char dir[1024], sock[1024];
    snprintf(dir, sizeof(dir), "%s/Library/Application Support/macxcutor", home);
    mkdir(dir, 0700);
    snprintf(sock, sizeof(sock), "%s/exec.sock", dir);
    unlink(sock);

    g_listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (g_listen_fd < 0) return false;
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, sock, sizeof(addr.sun_path)-1);
    if (bind(g_listen_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        macxcutor_log("[ipc] bind %s failed: %s", sock, strerror(errno));
        return false;
    }
    if (listen(g_listen_fd, 4) < 0) return false;
    chmod(sock, 0600);
    macxcutor_log("[ipc] listening on %s", sock);
    pthread_t th;
    pthread_create(&th, nullptr, accept_thread, nullptr);
    pthread_detach(th);
    g_rt.ipc_fd = g_listen_fd;
    return true;
}

void ipc_enqueue(std::string source) {
    std::lock_guard<std::mutex> lk(g_rt.q_mu);
    g_rt.script_q.emplace_back(std::move(source));
}

} // namespace macxcutor
