// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// An independent native monitor. Only a child created by this process can be
// terminated here. The APK never asks Android to stop or start a system service.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum outcome {
    NORMAL_EXIT, RETURN_KEYS, CHILD_FAILED, LOST_KEYS, HEARTBEAT_LOST,
    DEADLINE, MONITOR_ERROR, RESTORE_FAILED
};

typedef struct {
    void *context;
    int (*worker)(int pulse, void *context);
    // 1 to stop, 0 to keep running, -1 for a lost device.
    int (*check)(void *context);
    int (*restore)(void *context);
    int timeout_ms, pulse_ms;
} session_t;

static inline int64_t millis(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return -1;
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static inline enum outcome supervise(const session_t *s) {
    int p[2];
    if (!s || !s->worker || !s->restore || s->timeout_ms <= 0 || s->pulse_ms <= 0 ||
        pipe2(p, O_NONBLOCK | O_CLOEXEC)) return MONITOR_ERROR;
    pid_t owner = getpid();
    pid_t child = fork();
    if (!child) {
        close(p[0]);
        if (prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0) || getppid() != owner) _exit(127);
        int rc = s->worker(p[1], s->context);
        _exit(rc == 0 ? 0 : 1);
    }
    close(p[1]);
    if (child < 0) { close(p[0]); return MONITOR_ERROR; }
    int64_t start = millis(), last = start;
    struct pollfd fd = {.fd=p[0], .events=POLLIN};
    enum outcome result = MONITOR_ERROR;
    int status, reaped = 0;
    for (;;) {
        pid_t ret = waitpid(child, &status, WNOHANG);
        if (ret < 0 && errno == EINTR) continue;
        if (ret == child) {
            reaped = 1;
            result = WIFEXITED(status) && WEXITSTATUS(status) == 0 ? NORMAL_EXIT : CHILD_FAILED;
            break;
        }
        if (ret < 0) { reaped = errno == ECHILD; break; }
        int64_t now = millis();
        if (now < last || start < 0) break;
        if (now - start >= s->timeout_ms) { result = DEADLINE; break; }
        int keys = s->check ? s->check(s->context) : 0;
        if (keys) { result = keys > 0 ? RETURN_KEYS : LOST_KEYS; break; }
        if (now - last >= s->pulse_ms) { result = HEARTBEAT_LOST; break; }
        int n = poll(&fd, 1, 20);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 || (fd.revents & (POLLERR|POLLNVAL))) break;
        if (fd.revents & POLLIN) {
            char buf[64];
            if (read(p[0], buf, sizeof buf) > 0) last = millis();
        }
        if (fd.revents & POLLHUP) usleep(1000);
    }
    close(p[0]);
    if (!reaped) {
        // The worker is still our unreaped child. A detached PID from a file
        // or a service name is never accepted as a kill target.
        kill(child, SIGKILL);
        while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {}
    }
    if (s->restore(s->context)) return RESTORE_FAILED;
    return result;
}

static inline int pulse_worker(int fd, void *unused) {
    (void)unused;
    while (write(fd, ".", 1) == 1) usleep(50000);
    return 1;
}
