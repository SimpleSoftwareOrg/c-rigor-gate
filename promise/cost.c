#define _GNU_SOURCE
#include "cost.h"

#include <errno.h>
#include <linux/perf_event.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

static const char *g_cost_path;
static uint64_t g_cost_total;
static uint32_t g_cost_samples;
static bool g_cost_failed;

void promise_cost_begin(const char *path) {
    g_cost_path = path;
    g_cost_total = 0U;
    g_cost_samples = 0U;
    g_cost_failed = false;
}

bool promise_cost_enabled(void) {
    return g_cost_path != NULL;
}

void promise_cost_fail(void) {
    if (g_cost_path != NULL) {
        g_cost_failed = true;
    }
}

int promise_cost_open(pid_t pid) {
    if (g_cost_path == NULL) {
        return -1;
    }
    struct perf_event_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.type = (uint32_t)PERF_TYPE_HARDWARE;
    attr.size = (uint32_t)sizeof attr;
    attr.config = (uint64_t)PERF_COUNT_HW_INSTRUCTIONS;
    attr.disabled = 1U;
    attr.exclude_kernel = 1U;
    attr.exclude_hv = 1U;
    attr.inherit = 1U;
    attr.enable_on_exec = 1U;
    attr.read_format = PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING;
    int fd = (int)syscall(SYS_perf_event_open, &attr, pid, -1, -1, PERF_FLAG_FD_CLOEXEC);
    if (fd < 0) {
        g_cost_failed = true;
    }
    return fd;
}

void promise_cost_read(int fd) {
    if (g_cost_path == NULL) {
        return;
    }
    if (fd < 0) {
        g_cost_failed = true;
        return;
    }
    uint64_t values[3] = {0U, 0U, 0U};
    size_t done = 0U;
    while (done < sizeof values) {
        ssize_t got = read(fd, (unsigned char *)values + done, sizeof values - done);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            g_cost_failed = true;
            return;
        }
        done += (size_t)got;
    }
    if (values[1] == 0U || values[2] == 0U || values[1] != values[2] || values[0] == 0U) {
        g_cost_failed = true;
        return;
    }
    if (UINT64_MAX - g_cost_total < values[0]) {
        g_cost_failed = true;
        return;
    }
    g_cost_total += values[0];
    g_cost_samples++;
}

bool promise_cost_write(void) {
    if (g_cost_path == NULL) {
        return true;
    }
    FILE *out = fopen(g_cost_path, "w");
    if (out == NULL) {
        return false;
    }
    bool ok;
    if (!g_cost_failed && g_cost_samples > 0U && g_cost_total > 0U) {
        ok = fprintf(out, "{\"counter\":\"perf_event_open\",\"instructions\":%llu,\"schema\":\"promise-cost/1\"}\n",
                     (unsigned long long)g_cost_total) > 0;
    } else {
        ok = fputs("{\"counter\":\"unavailable\",\"instructions\":null,\"schema\":\"promise-cost/1\"}\n", out) >= 0;
    }
    if (ferror(out) != 0) {
        ok = false;
    }
    if (fclose(out) != 0) {
        ok = false;
    }
    return ok;
}
