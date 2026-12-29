#define _POSIX_C_SOURCE 200809L

#include "isolate.h"
#include "objection.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

enum { RUNNER_TIME_S = 120, RUNNER_WALL_MS = 120000, RUNNER_RESULT_MAX = 512 };
static char runner_result[RUNNER_RESULT_MAX];

static bool write_token(const char *path, const char *word)
{
    int descriptor = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (descriptor < 0) {
        return false;
    }
    char line[32];
    size_t length = strlen(word);
    bool okay = length + 1 <= sizeof line;
    if (okay) {
        memcpy(line, word, length);
        line[length] = '\n';
        okay = write(descriptor, line, length + 1) == (ssize_t)(length + 1);
    }
    close(descriptor);
    return okay;
}

static bool set_limit(int resource, rlim_t value)
{
    struct rlimit limit = {value, value};
    return setrlimit(resource, &limit) == 0;
}

static bool set_limits(void)
{
    return set_limit(RLIMIT_CPU, RUNNER_TIME_S) && set_limit(RLIMIT_AS, 2147483648UL) &&
           set_limit(RLIMIT_FSIZE, 67108864UL) && set_limit(RLIMIT_NOFILE, 256) && set_limit(RLIMIT_CORE, 0);
}

static size_t read_result(int descriptor)
{
    size_t have = 0;
    while (have < sizeof runner_result) {
        ssize_t got = read(descriptor, runner_result + have, sizeof runner_result - have);
        if (got > 0) {
            have += (size_t)got;
        } else if (!(got < 0 && errno == EINTR)) {
            return got < 0 ? sizeof runner_result + 1 : have;
        }
    }
    char extra = 0;
    return read(descriptor, &extra, 1) <= 0 ? have : sizeof runner_result + 1;
}

static const char *word_of(struct text bytes, const char *nonce)
{
    enum objection_outcome outcome = OBJECTION_ERROR;
    struct objection_problem problem;
    if (bytes.length > sizeof runner_result || !objection_result_read(bytes, text_of(nonce), &outcome, &problem)) {
        return "error";
    }
    return outcome == OBJECTION_ERROR ? "error" : objection_outcome_word(outcome);
}

struct child_start {
    int *ends;
    const char *scratch;
    const char *nonce;
    const char *program;
};

static bool start_child(const struct child_start *start, struct isolate_child *child)
{
    const char *const arguments[] = {start->program, "3", start->nonce, NULL};
    static char *const environment[] = {"LC_ALL=C", "PATH=/usr/bin:/bin", NULL};
    const struct isolate_plan plan = {arguments, environment, start->scratch, {-1, -1, start->ends[1]}, NULL, false};
    if (!isolate_start(&plan, child)) {
        close(start->ends[1]);
        start->ends[1] = -1;
        return false;
    }
    close(start->ends[1]);
    start->ends[1] = -1;
    return isolate_go(child);
}

static const char *child_outcome(struct isolate_child *child, int read_end, const char *nonce)
{
    struct isolate_fate fate = isolate_finish(child, RUNNER_WALL_MS, NULL);
    size_t have = read_result(read_end);
    close(read_end);
    if (fate.kind != isolate_exited || fate.code != 0 || have > sizeof runner_result) {
        return "error";
    }
    return word_of((struct text){runner_result, have}, nonce);
}

static const char *run_child(const char *scratch, const char *nonce, const char *program)
{
    int ends[2];
    if (pipe(ends) != 0) {
        return "error";
    }
    struct isolate_child child;
    const struct child_start start = {ends, scratch, nonce, program};
    if (!start_child(&start, &child)) {
        close(ends[0]);
        close(ends[1]);
        return "error";
    }
    return child_outcome(&child, ends[0], nonce);
}

int main(int count, char **words)
{
    if (count != 6) {
        return 2;
    }
    const char *answer = set_limits() ? run_child(words[2], words[3], words[5]) : "error";
    return write_token(words[1], answer) ? 0 : 2;
}
