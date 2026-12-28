/* The gate's runner of a `c_model` (docs/model.md): run --model PROGRAM --out FILE
 *
 * It starts the program of the model, visits every reachable state, and writes one line of canonical JSON (schema model-result/1).
 * Exit 0: proved. 1: another verdict. 2: no verdict, and no file. No product code runs in this program. */
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>

#include "model/search.h"

static model_result_t g_result;

static const char *verdict_name(model_verdict_t verdict) {
    static const char *const names[] = {"proved", "violated", "bounded", "vacuous", "nondeterministic", "deadlock"};
    return names[verdict];
}

static void write_text(FILE *out, const char *key, const char *text) {
    if (text == NULL) {
        (void)fprintf(out, "\"%s\":null", key);
    } else {
        (void)fprintf(out, "\"%s\":\"%s\"", key, text);
    }
}

static void write_actions(FILE *out, const model_result_t *result) {
    (void)fputs("\"actions\":[", out);
    for (uint32_t i = 0; i < result->hello.action_count; i++) {
        (void)fprintf(out, "%s{\"changed\":%llu,\"name\":\"%s\",\"steps\":%llu}", i == 0 ? "" : ",",
                      (unsigned long long)result->counts[i].changed, result->hello.names[i],
                      (unsigned long long)result->counts[i].steps);
    }
    (void)fputc(']', out);
}

static void write_state(FILE *out, const model_result_t *result) {
    if (result->state == NULL) {
        (void)fputs("\"state\":null", out);
        return;
    }
    (void)fputs("\"state\":\"", out);
    for (uint32_t i = 0; i < result->hello.state_bytes; i++) {
        (void)fprintf(out, "%02x", (unsigned)result->state[i]);
    }
    (void)fputc('"', out);
}

static void write_trace(FILE *out, const model_result_t *result) {
    (void)fputs("\"trace\":[", out);
    for (uint32_t i = 0; i < result->trace_length; i++) {
        (void)fprintf(out, "%s\"%s\"", i == 0 ? "" : ",", result->hello.names[result->trace[i]]);
    }
    (void)fputc(']', out);
}

static bool write_result(const char *path, const model_result_t *result) {
    FILE *out = fopen(path, "w");
    if (out == NULL) {
        return false;
    }
    (void)fputc('{', out);
    write_text(out, "action", result->action);
    (void)fputc(',', out);
    write_actions(out, result);
    (void)fprintf(out, ",\"depth\":%u,\"limits\":{\"memory\":%u,\"states\":%u},", result->depth, MODEL_MEMORY_MAX, MODEL_STATES_MAX);
    write_text(out, "reason", result->reason);
    (void)fputs(",\"schema\":\"model-result/1\",", out);
    write_state(out, result);
    (void)fprintf(out, ",\"state_bytes\":%u,\"states\":%u,\"steps\":%llu,", result->hello.state_bytes, result->states,
                  (unsigned long long)result->steps);
    write_trace(out, result);
    (void)fprintf(out, ",\"verdict\":\"%s\"}\n", verdict_name(result->verdict));
    bool written = ferror(out) == 0;
    return fclose(out) == 0 && written;
}

static void say_trace(const model_result_t *result) {
    if (result->state == NULL) {
        return;
    }
    (void)fprintf(stderr, "model: after %u actions:", result->trace_length);
    for (uint32_t i = 0; i < result->trace_length; i++) {
        (void)fprintf(stderr, " %s", result->hello.names[result->trace[i]]);
    }
    (void)fputc('\n', stderr);
}

static int say_no_verdict(const peer_t *peer, const model_result_t *result) {
    int status = peer_status();
    (void)fprintf(stderr, "model: no verdict: %s", peer->failure);
    if (WIFSIGNALED(status)) {
        (void)fprintf(stderr, " (signal %d)", WTERMSIG(status));
    } else {
        (void)fprintf(stderr, " (status %d)", WEXITSTATUS(status));
    }
    (void)fprintf(stderr, "%s%s\n", result->action == NULL ? "" : " in the step ", result->action == NULL ? "" : result->action);
    say_trace(result);
    return 2;
}

static int say_verdict(const model_result_t *result) {
    (void)fprintf(stderr, "model: %s", verdict_name(result->verdict));
    if (result->reason != NULL) {
        (void)fprintf(stderr, ": %s", result->reason);
    }
    (void)fprintf(stderr, "%s%s (%u states, %llu steps, depth %u)\n", result->action == NULL ? "" : ": ",
                  result->action == NULL ? "" : result->action, result->states, (unsigned long long)result->steps, result->depth);
    say_trace(result);
    return result->verdict == MODEL_PROVED ? 0 : 1;
}

int main(int count, char **words) {
    if (count != 5 || strcmp(words[1], "--model") != 0 || strcmp(words[3], "--out") != 0) {
        (void)fputs("usage: run --model PROGRAM --out FILE\n", stderr);
        return 2;
    }
    peer_t peer;
    bool judged = search_run(&peer, words[2], &g_result);
    bool ended = peer_end(&peer);
    if (!judged || !ended) {
        return say_no_verdict(&peer, &g_result);
    }
    if (!write_result(words[4], &g_result)) {
        (void)fputs("model: cannot write the result\n", stderr);
        return 2;
    }
    return say_verdict(&g_result);
}
