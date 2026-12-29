#include "hash.h"

#include <stdint.h>
#include <string.h>

static const uint32_t g_sha_constants[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

static uint32_t rotate_right(uint32_t value, unsigned count)
{
    return (value >> count) | (value << (32U - count));
}

static void fill_words(const unsigned char *block, uint32_t *words)
{
    for (size_t idx = 0U; idx < 16U; idx++) {
        words[idx] = (uint32_t)block[idx * 4U] << 24 | (uint32_t)block[idx * 4U + 1U] << 16 |
                     (uint32_t)block[idx * 4U + 2U] << 8 | (uint32_t)block[idx * 4U + 3U];
    }
    for (size_t idx = 16U; idx < 64U; idx++) {
        uint32_t early = words[idx - 15U];
        uint32_t late = words[idx - 2U];
        uint32_t first = rotate_right(early, 7U) ^ rotate_right(early, 18U) ^ (early >> 3);
        uint32_t second = rotate_right(late, 17U) ^ rotate_right(late, 19U) ^ (late >> 10);
        words[idx] = words[idx - 16U] + first + words[idx - 7U] + second;
    }
}

static void compress_turn(uint32_t *work, const uint32_t *words, uint32_t turn)
{
    uint32_t high = rotate_right(work[4], 6U) ^ rotate_right(work[4], 11U) ^ rotate_right(work[4], 25U);
    uint32_t choice = (work[4] & work[5]) ^ (~work[4] & work[6]);
    uint32_t temp1 = work[7] + high + choice + g_sha_constants[turn] + words[turn];
    uint32_t low = rotate_right(work[0], 2U) ^ rotate_right(work[0], 13U) ^ rotate_right(work[0], 22U);
    uint32_t major = (work[0] & work[1]) ^ (work[0] & work[2]) ^ (work[1] & work[2]);
    uint32_t temp2 = low + major;
    work[7] = work[6];
    work[6] = work[5];
    work[5] = work[4];
    work[4] = work[3] + temp1;
    work[3] = work[2];
    work[2] = work[1];
    work[1] = work[0];
    work[0] = temp1 + temp2;
}

static void compress_block(uint32_t *state, const unsigned char *block)
{
    uint32_t words[64];
    uint32_t work[8];
    fill_words(block, words);
    memcpy(work, state, sizeof work);
    for (size_t turn = 0U; turn < 64U; turn++) {
        compress_turn(work, words, (uint32_t)turn);
    }
    for (size_t idx = 0U; idx < 8U; idx++) {
        state[idx] += work[idx];
    }
}

static void process_blocks(uint32_t *state, const unsigned char *data, size_t count)
{
    for (size_t idx = 0U; idx < count; idx++) {
        compress_block(state, data + idx * 64U);
    }
}

static void build_tail(const unsigned char *data, size_t length, size_t rest_len, unsigned char *tail)
{
    uint64_t bits = (uint64_t)length * 8U;
    memset(tail, 0, 128U);
    if (rest_len > 0U) {
        memcpy(tail, data + length - rest_len, rest_len);
    }
    tail[rest_len] = 0x80U;
    size_t size = rest_len < 56U ? 64U : 128U;
    for (size_t idx = 0U; idx < 8U; idx++) {
        tail[size - 1U - idx] = (unsigned char)(bits >> (8U * idx));
    }
}

static void encode_digest(const uint32_t *state, char out[65])
{
    static const char digits[] = "0123456789abcdef";
    for (size_t idx = 0U; idx < 32U; idx++) {
        unsigned nibble = (state[idx / 4U] >> (24U - (unsigned)(idx % 4U) * 8U)) & 0xffU;
        out[idx * 2U] = digits[nibble >> 4U];
        out[idx * 2U + 1U] = digits[nibble & 0x0fU];
    }
    out[64] = '\0';
}

void promise_sha256_hex(const unsigned char *data, size_t length, char out[65])
{
    uint32_t state[8] = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
                         0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    unsigned char tail[128];
    size_t rest_pos = length % 64U;
    process_blocks(state, data, length / 64U);
    build_tail(data, length, rest_pos, tail);
    process_blocks(state, tail, rest_pos < 56U ? 1U : 2U);
    encode_digest(state, out);
}
