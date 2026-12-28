/* See peer.h. */
#define _GNU_SOURCE
#include "model/peer.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define ANSWER_LIMIT_MS 120000U /* one batch; it can only take the verdict away, never change it */
#define END_ROUNDS 5000U       /* of 1 ms */
#define FIRST_FREE 16

static model_look_t g_looks[MODEL_PASSES][MODEL_BATCH];
static uint8_t g_next[MODEL_PASSES][(size_t)MODEL_BATCH * MODEL_ACTIONS_MAX * MODEL_STATE_BYTES_MAX];
static int g_status;

static bool fails(peer_t *peer, const char *why) {
    if (peer->failure == NULL) {
        peer->failure = why;
    }
    return false;
}

static bool hear(peer_t *peer, void *bytes, size_t length) {
    uint8_t *to = bytes;
    while (length > 0) {
        struct pollfd wait = {peer->socket, POLLIN, 0};
        if (poll(&wait, 1, (int)ANSWER_LIMIT_MS) <= 0) {
            return fails(peer, "the model did not answer in 120 s");
        }
        ssize_t got = read(peer->socket, to, length);
        if (got <= 0) {
            return fails(peer, "the model ended");
        }
        to += got;
        length -= (size_t)got;
    }
    return true;
}

static bool say(peer_t *peer, const void *bytes, size_t length) {
    const uint8_t *from = bytes;
    while (length > 0) {
        ssize_t sent = send(peer->socket, from, length, MSG_NOSIGNAL);
        if (sent <= 0) {
            return fails(peer, "the model ended");
        }
        from += sent;
        length -= (size_t)sent;
    }
    return true;
}

static _Noreturn void become_model(const char *program, int socket_end, int progress) {
    char *const words[] = {(char[]){"model"}, NULL};
    int null = open("/dev/null", O_RDONLY);
    bool ready = setpgid(0, 0) == 0 && prctl(PR_SET_PDEATHSIG, (unsigned long)SIGKILL, 0UL, 0UL, 0UL) == 0;
    ready = ready && null >= 0 && dup2(null, STDIN_FILENO) >= 0 && dup2(STDERR_FILENO, STDOUT_FILENO) >= 0;
    ready = ready && dup2(socket_end, MODEL_SOCKET) >= 0 && dup2(progress, MODEL_PROGRESS) >= 0;
    for (int other = MODEL_PROGRESS + 1; ready && other < 1024; other++) {
        (void)close(other);
    }
    if (ready) {
        (void)execv(program, words);
    }
    _exit(5);
}

static bool spawn(peer_t *peer, const char *program, int progress) {
    int ends[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) != 0) {
        return fails(peer, "no socket");
    }
    int high = fcntl(ends[1], F_DUPFD_CLOEXEC, FIRST_FREE);
    peer->socket = ends[0];
    peer->pid = high < 0 ? -1 : fork();
    if (peer->pid == 0) {
        become_model(program, high, progress);
    }
    (void)close(ends[1]);
    (void)close(high);
    return peer->pid > 0 ? true : fails(peer, "no process for the model");
}

static bool name_is_good(const char name[MODEL_NAME_MAX]) {
    size_t length = strnlen(name, MODEL_NAME_MAX);
    if (length == 0 || length == MODEL_NAME_MAX) {
        return false;
    }
    return strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789_-") == length;
}

static bool names_are_good(const model_hello_t *hello) {
    for (uint32_t i = 0; i < hello->action_count; i++) {
        bool good = name_is_good(hello->names[i]);
        for (uint32_t j = 0; good && j < i; j++) {
            good = strcmp(hello->names[i], hello->names[j]) != 0;
        }
        if (!good) {
            return false;
        }
    }
    return true;
}

static bool hello_is_good(const model_hello_t *hello) {
    return hello->magic == MODEL_MAGIC && hello->state_bytes >= 1 && hello->state_bytes <= MODEL_STATE_BYTES_MAX &&
           hello->action_count >= 1 && hello->action_count <= MODEL_ACTIONS_MAX;
}

bool peer_start(peer_t *peer, const char *program, model_hello_t *hello) {
    memset(peer, 0, sizeof *peer);
    int memory = memfd_create("model", MFD_CLOEXEC);
    int progress = memory < 0 ? -1 : fcntl(memory, F_DUPFD_CLOEXEC, FIRST_FREE);
    if (progress < 0 || ftruncate(progress, (off_t)sizeof *peer->progress) != 0) {
        return fails(peer, "no shared memory");
    }
    void *shared = mmap(NULL, sizeof *peer->progress, PROT_READ, MAP_SHARED, progress, 0);
    if (shared == MAP_FAILED || prctl(PR_SET_CHILD_SUBREAPER, 1UL, 0UL, 0UL, 0UL) != 0) {
        return fails(peer, "no shared memory");
    }
    peer->progress = shared;
    if (!spawn(peer, program, progress) || !hear(peer, hello, sizeof *hello)) {
        return false;
    }
    if (!hello_is_good(hello)) {
        return fails(peer, "the program does not speak the protocol of model/serve.c");
    }
    return names_are_good(hello) ? true : fails(peer, "an action's name is not [a-z0-9_-]+, or two actions have the same name");
}

static size_t successors(const peer_answer_t *answer) {
    size_t count = 0;
    for (uint32_t state = 0; state < answer->answered; state++) {
        const model_look_t *seen = &answer->looks[0][state];
        for (uint32_t left = seen->holds != 0 ? seen->enabled : 0; left != 0; left &= left - 1) {
            count++;
        }
    }
    return count;
}

static bool looks_are_good(const model_hello_t *hello, const model_look_t *looks, uint32_t count) {
    uint32_t beyond = hello->action_count == MODEL_ACTIONS_MAX ? 0 : UINT32_MAX << hello->action_count;
    for (uint32_t i = 0; i < count; i++) {
        if ((looks[i].enabled & beyond) != 0 || looks[i].holds > 1 || looks[i].is_final > 1) {
            return false;
        }
    }
    return true;
}

bool peer_ask(peer_t *peer, const model_hello_t *hello, const uint8_t *states, uint32_t count, peer_answer_t *answer) {
    size_t width = hello->state_bytes;
    if (!say(peer, &count, sizeof count) || !say(peer, states, count * width) || !hear(peer, &answer->answered, sizeof answer->answered)) {
        return false;
    }
    if (answer->answered == 0 || answer->answered > count) {
        return fails(peer, "an answer for more states than asked, or for none");
    }
    for (size_t pass = 0; pass < MODEL_PASSES; pass++) {
        answer->looks[pass] = g_looks[pass];
        answer->next[pass] = g_next[pass];
        if (!hear(peer, g_looks[pass], answer->answered * sizeof(model_look_t))) {
            return false;
        }
        if (!looks_are_good(hello, g_looks[pass], answer->answered)) {
            return fails(peer, "an answer that is none");
        }
    }
    size_t bytes = successors(answer) * width;
    return hear(peer, g_next[0], bytes) && hear(peer, g_next[1], bytes);
}

static void rest(void) {
    const struct timespec pause = {0, 1000000};
    (void)nanosleep(&pause, NULL);
}

bool peer_finish(peer_t *peer) {
    uint32_t none = 0;
    if (!say(peer, &none, sizeof none)) {
        return false;
    }
    pid_t pid = 0;
    for (unsigned round = 0; round < ANSWER_LIMIT_MS && pid == 0; round++) {
        pid = waitpid(peer->pid, &g_status, WNOHANG);
        if (pid == 0) {
            rest();
        }
    }
    peer->pid = pid == peer->pid ? 0 : peer->pid;
    bool well = pid > 0 && WIFEXITED(g_status) && WEXITSTATUS(g_status) == 0;
    return well ? true : fails(peer, "the model did not end well after the last state");
}

/* Everything the model started became a child of the runner when the model ended (PR_SET_CHILD_SUBREAPER). */
bool peer_end(peer_t *peer) {
    if (peer->pid > 0) {
        /* A model that ended by itself keeps its own status: a signal to it changes nothing any more. */
        (void)kill(peer->pid, SIGKILL);
        (void)waitpid(peer->pid, &g_status, 0);
        (void)kill(-peer->pid, SIGKILL);
    }
    (void)close(peer->socket);
    for (unsigned round = 0; round < END_ROUNDS; round++) {
        pid_t pid = waitpid(-1, NULL, WNOHANG);
        if (pid < 0) {
            return true;
        }
        if (pid == 0) {
            rest();
        }
    }
    return fails(peer, "a process that the model started still runs");
}

int peer_status(void) {
    return g_status;
}
