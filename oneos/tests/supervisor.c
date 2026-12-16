// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include "../src/supervisor.h"
#include <assert.h>
#include <stdio.h>

struct state { int checks, lost, restores, fail; };
static int restore(void *ctx) {
    struct state *s = ctx;
    s->restores++;
    return s->fail;
}
static int keys(void *ctx) {
    struct state *s = ctx;
    return ++s->checks >= 3 ? (s->lost ? -1 : 1) : 0;
}
static int finish(int fd, void *ctx) { (void)fd; (void)ctx; return 0; }
static int crash(int fd, void *ctx) { (void)fd; (void)ctx; raise(SIGKILL); return 1; }
static int stall(int fd, void *ctx) { (void)fd; (void)ctx; sleep(6); return 1; }
int main(void) {
    struct state st = {0};
    session_t s = {&st, finish, NULL, restore, 3000, 900};
    assert(supervise(NULL) == MONITOR_ERROR);
    assert(supervise(&s) == NORMAL_EXIT);
    s.worker = crash;
    assert(supervise(&s) == CHILD_FAILED);
    s.worker = stall; s.pulse_ms = 100;
    assert(supervise(&s) == HEARTBEAT_LOST);
    s.worker = pulse_worker; s.pulse_ms = 900; s.timeout_ms = 150;
    assert(supervise(&s) == DEADLINE);
    s.timeout_ms = 3000; s.check = keys;
    assert(supervise(&s) == RETURN_KEYS);
    st.lost = 1;
    assert(supervise(&s) == LOST_KEYS);
    st.fail = 1;
    assert(supervise(&s) == RESTORE_FAILED);
    assert(st.restores == 7);
    assert(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);
    puts("Supervisor tests passed: normal, crash, stall, deadline, chord, input loss, restore failure");
}
