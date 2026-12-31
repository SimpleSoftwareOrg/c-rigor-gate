#define _POSIX_C_SOURCE 200809L

#include "objection_probe.h"

#include "buffer.h"
#include "child.h"
#include "cli.h"
#include "command.h"
#include "file_io.h"
#include "objection.h"
#include "objection_package.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/timerfd.h>
#include <sys/wait.h>
#include <unistd.h>

long syscall(long number, ...);

enum { OBJECTION_FILE, OBJECTION_PROMISE, OBJECTION_INCLUDE, OBJECTION_WORK, OBJECTION_OUT, OBJECTION_OPTIONS };
enum { HARNESS_TIMEOUT_MS = 2000, HARNESS_RESULT_MAX = 512 };

static const struct option_spec objection_options[] = {{"--file", OPTION_VALUE, 1, true},
                                                       {"--promise", OPTION_VALUE, 1, true},
                                                       {"--include", OPTION_VALUE, 1, false},
                                                       {"--work", OPTION_VALUE, 1, true},
                                                       {"--out", OPTION_VALUE, 1, true}};
const struct option_parser objection_probe_parser = {"probe objection",
                                                       "usage: probe objection --file FILE --promise FILE --work DIR --out FILE [--include DIR]\n",
                                                       objection_options, OBJECTION_OPTIONS};
static char objection_nonce[] = "0123456789abcdef0123456789abcdef";

struct objection_job {
    struct command *command;
    const char *file;
    const char *promise;
    const char *include;
    const char *work;
    const char *out;
};

struct objection_paths {
    char *wrapper;
    char *empty;
    char *promise;
    char *program;
};

static char *make_path(struct arena *arena, const char *work, const char *tag, const char *suffix)
{
    struct buffer path;
    buffer_start(&path, arena);
    buffer_add_string(&path, work);
    buffer_add_string(&path, "/objection");
    buffer_add_string(&path, tag);
    buffer_add_byte(&path, '-');
    buffer_add_signed(&path, (long long)getpid());
    buffer_add_string(&path, suffix);
    return path.bytes;
}

static struct objection_paths make_paths(struct arena *arena, const char *work)
{
    struct objection_paths paths;
    paths.wrapper = make_path(arena, work, "", ".c");
    paths.empty = make_path(arena, work, "-empty", ".c");
    paths.promise = make_path(arena, work, "-promise", ".c");
    paths.program = make_path(arena, work, "", ".bin");
    return paths;
}

static void remove_paths(const struct objection_paths *paths)
{
    if (paths == NULL) {
        return;
    }
    unlink(paths->wrapper);
    unlink(paths->empty);
    unlink(paths->promise);
    unlink(paths->program);
}

static bool answer_job(struct objection_job *job, int *exit_code, const char *word, const struct objection_paths *paths)
{
    remove_paths(paths);
    *exit_code = EXIT_PASS;
    return objection_answer_write(command_arena(job->command), job->out, word, command_failure(job->command));
}

struct compile_target {
    const struct objection_paths *paths;
    const char *include;
    struct text source;
    bool link;
};

static size_t compiler_arguments(struct text *arguments, const struct compile_target *target)
{
    size_t count = 0;
    arguments[count++] = text_of("cc");
    arguments[count++] = text_of("-std=c17");
    arguments[count++] = text_of("-Wall");
    arguments[count++] = text_of("-Wextra");
    arguments[count++] = text_of("-Werror");
    if (!target->link) {
        arguments[count++] = text_of("-fsyntax-only");
    }
    if (target->include != NULL) {
        arguments[count++] = text_of("-I");
        arguments[count++] = text_of(target->include);
    }
    if (target->link) {
        arguments[count++] = text_of("-o");
        arguments[count++] = text_of(target->paths->program);
    }
    arguments[count++] = target->source;
    return count;
}

static __attribute__((noinline)) bool compile_source(struct command *command, const struct compile_target *target,
                                                     bool *compiled)
{
    struct text arguments[16];
    size_t count = compiler_arguments(arguments, target);
    struct child_call call = {arguments, count, NULL, NULL, 20, NULL, 0};
    struct child_result result;
    *compiled = false;
    if (!child_run_or_refuse(command_arena(command), &call, &result, command_failure(command))) {
        return false;
    }
    *compiled = result.code == 0;
    return true;
}

static int harness_deadline(void)
{
    int timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (timer_fd < 0) {
        return -1;
    }
    struct itimerspec spec = {{0, 0}, {HARNESS_TIMEOUT_MS / 1000, (HARNESS_TIMEOUT_MS % 1000) * 1000000L}};
    if (timerfd_settime(timer_fd, 0, &spec, NULL) != 0) {
        close(timer_fd);
        return -1;
    }
    return timer_fd;
}

static int harness_poll(int descriptor, int timer_fd)
{
    struct pollfd watched[2] = {{descriptor, POLLIN, 0}, {timer_fd, POLLIN, 0}};
    int ready = poll(watched, 2, -1);
    while (ready < 0 && errno == EINTR) {
        ready = poll(watched, 2, -1);
    }
    if (ready < 0) {
        return -1;
    }
    if ((watched[1].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
        return 0;
    }
    return (watched[0].revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL)) != 0 ? 1 : 0;
}

static bool harness_read(int descriptor, struct buffer *out, int timer_fd)
{
    for (;;) {
        if (harness_poll(descriptor, timer_fd) <= 0) {
            return false;
        }
        char chunk[128];
        ssize_t got = read(descriptor, chunk, sizeof chunk);
        if (got == 0) {
            return true;
        }
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got < 0 || out->length + (size_t)got > HARNESS_RESULT_MAX) {
            return false;
        }
        buffer_add(out, chunk, (size_t)got);
    }
}

static bool harness_wait(pid_t pid, int timer_fd, bool *collected)
{
    *collected = false;
    int pidfd = (int)syscall(__NR_pidfd_open, (long)pid, 0L);
    if (pidfd < 0) {
        return false;
    }
    int ready = harness_poll(pidfd, timer_fd);
    close(pidfd);
    if (ready <= 0) {
        return false;
    }
    int status = 0;
    *collected = waitpid(pid, &status, 0) == pid;
    return *collected && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static void harness_stop(pid_t pid, bool collected)
{
    if (collected || pid <= 1) {
        return;
    }
    int status = 0;
    kill(-pid, SIGKILL);
    waitpid(pid, &status, 0);
}

static bool harness_result_fd(int read_end, int write_end)
{
    if (read_end != 3) {
        close(read_end);
    }
    if (dup2(write_end, 3) < 0) {
        return false;
    }
    if (write_end != 3) {
        close(write_end);
    }
    return true;
}

static bool harness_null(void)
{
    int null_fd = open("/dev/null", O_RDWR);
    bool opened = null_fd >= 0 && dup2(null_fd, STDIN_FILENO) >= 0 && dup2(null_fd, STDOUT_FILENO) >= 0 &&
                  dup2(null_fd, STDERR_FILENO) >= 0;
    if (!opened) {
        return false;
    }
    if (null_fd > STDERR_FILENO) {
        close(null_fd);
    }
    return true;
}

static void harness_child(int read_end, int write_end, char *program, char *nonce)
{
    if (!harness_result_fd(read_end, write_end) || !harness_null()) {
        _exit(127);
    }
    setpgid(0, 0);
    char *const arguments[] = {program, "3", nonce, NULL};
    execv(program, arguments);
    _exit(127);
}

static pid_t harness_start(int ends[2], char *program, char *nonce)
{
    if (pipe(ends) != 0) {
        return -1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(ends[0]);
        close(ends[1]);
        return -1;
    }
    if (pid == 0) {
        harness_child(ends[0], ends[1], program, nonce);
    }
    close(ends[1]);
    return pid;
}

static bool harness_collect(pid_t pid, int read_end, struct buffer *out)
{
    int timer_fd = harness_deadline();
    bool collected = false;
    bool finished = timer_fd >= 0 && harness_read(read_end, out, timer_fd) && harness_wait(pid, timer_fd, &collected);
    if (timer_fd >= 0) {
        close(timer_fd);
    }
    close(read_end);
    if (!finished) {
        harness_stop(pid, collected);
    }
    return finished;
}

static bool run_harness(struct arena *arena, char *program, char *nonce, struct text *bytes)
{
    int ends[2];
    pid_t pid = harness_start(ends, program, nonce);
    if (pid < 0) {
        return false;
    }
    setpgid(pid, pid);
    struct buffer out;
    buffer_start(&out, arena);
    if (!harness_collect(pid, ends[0], &out)) {
        return false;
    }
    *bytes = buffer_text(&out);
    return true;
}

struct generated_sources {
    struct text empty;
    struct text wrapper;
};

static bool generated_sources(struct arena *arena, const struct objection *objection, struct text include,
                              struct generated_sources *sources)
{
    struct objection empty_objection = *objection;
    empty_objection.given = json_new(arena, JSON_OBJECT);
    struct objection_harness empty_harness = {&empty_objection, include, text_of("")};
    struct objection_harness harness = {objection, include, text_of("")};
    struct objection_problem problem;
    return objection_harness_source(arena, &empty_harness, &sources->empty, &problem) &&
           objection_harness_source(arena, &harness, &sources->wrapper, &problem);
}

static bool checked_promise(struct objection_job *job, const struct objection *objection, struct text *promise,
                           enum objection_outcome *refusal)
{
    struct arena *arena = command_arena(job->command);
    if (file_try_read(arena, job->promise, promise) != 0) {
        *refusal = OBJECTION_ERROR;
        return false;
    }
    if (!objection_function_mentioned(*promise, objection->function)) {
        *refusal = OBJECTION_BAD;
        return false;
    }
    return true;
}

static bool write_generated(struct objection_job *job, const struct objection *objection,
                            const struct objection_paths *paths, enum objection_outcome *refusal)
{
    struct arena *arena = command_arena(job->command);
    struct text promise_bytes;
    if (!checked_promise(job, objection, &promise_bytes, refusal)) {
        return false;
    }
    struct generated_sources sources;
    struct text include = text_after_last(text_of(paths->promise), '/');
    if (!generated_sources(arena, objection, include, &sources)) {
        *refusal = OBJECTION_BAD;
        return false;
    }
    bool written = file_write_atomic(arena, paths->promise, promise_bytes, command_failure(job->command)) &&
                   file_write_atomic(arena, paths->empty, sources.empty, command_failure(job->command)) &&
                   file_write_atomic(arena, paths->wrapper, sources.wrapper, command_failure(job->command));
    if (!written) {
        *refusal = OBJECTION_ERROR;
    }
    return written;
}

static bool compile_answer(struct objection_job *job, const struct objection_paths *paths, int *exit_code, bool *done)
{
    bool compiled = false;
    const struct compile_target promise_target = {paths, job->include, text_of(paths->empty), false};
    if (!compile_source(job->command, &promise_target, &compiled)) {
        remove_paths(paths);
        return false;
    }
    *done = !compiled;
    if (*done) {
        return answer_job(job, exit_code, "error", paths);
    }
    const struct compile_target wrapper_target = {paths, job->include, text_of(paths->wrapper), true};
    if (!compile_source(job->command, &wrapper_target, &compiled)) {
        remove_paths(paths);
        return false;
    }
    *done = !compiled;
    return !*done || answer_job(job, exit_code, "bad-objection", paths);
}

static __attribute__((noinline)) bool finish_generated(struct objection_job *job, const struct objection_paths *paths,
                                                        int *exit_code)
{
    struct arena *arena = command_arena(job->command);
    struct objection_problem problem;
    bool done = false;
    if (!compile_answer(job, paths, exit_code, &done)) {
        return false;
    }
    if (done) {
        return true;
    }
    struct text result_bytes;
    enum objection_outcome outcome;
    if (!run_harness(arena, paths->program, objection_nonce, &result_bytes) ||
        !objection_result_read(result_bytes, text_of(objection_nonce), &outcome, &problem)) {
        return answer_job(job, exit_code, "error", paths);
    }
    return answer_job(job, exit_code, objection_outcome_word(outcome), paths);
}

static __attribute__((noinline)) bool run_generated(struct objection_job *job, const struct objection *objection, int *exit_code)
{
    struct arena *arena = command_arena(job->command);
    struct objection_paths paths = make_paths(arena, job->work);
    enum objection_outcome refusal = OBJECTION_ERROR;
    if (!write_generated(job, objection, &paths, &refusal)) {
        return answer_job(job, exit_code, objection_outcome_word(refusal), &paths);
    }
    return finish_generated(job, &paths, exit_code);
}

bool objection_probe_run(struct command *command, int *exit_code)
{
    struct objection_job job = {command, command_option(command, OBJECTION_FILE), command_option(command, OBJECTION_PROMISE),
                                options_has(&command->options, OBJECTION_INCLUDE) ? command_option(command, OBJECTION_INCLUDE) : NULL,
                                command_option(command, OBJECTION_WORK), command_option(command, OBJECTION_OUT)};
    struct objection objection;
    struct objection_problem problem;
    if (!objection_read_file(command_arena(command), job.file, &objection, &problem)) {
        return answer_job(&job, exit_code, "bad-objection", NULL);
    }
    return run_generated(&job, &objection, exit_code);
}

