// selbfs: exact minimum size of unordered selection networks, U_t(n), by
// breadth-first search over images of one weight layer.
//
// usage: selbfs N T [BOUND] [THREADS] [START_FILE]
//
// START_FILE is a level written by selgp (its DUMP option): the search then
// continues from those states at that depth instead of from the full layer.
//
// A (T,N)-selector moves the T largest of N inputs to T fixed lines in any
// order. By the 0-1 principle and monotonicity it is enough to track the 0-1
// inputs with exactly T ones (the layer). A state is the image of the layer
// under the comparators applied so far; the selector is complete when the image
// is a single vector. Level d holds every state reachable with d comparators.
//
// Two states are merged only when their keys are equal after relabelling the
// lines by an invariant ordering, so merged states are always equal up to a
// permutation of lines. A missed merge only costs time. Working up to
// relabelling means searching generalized networks with free output lines,
// which have the same minimum size as standard networks (untangling).
//
// A comparator on lines (i,j) is tried only if the image has vectors with
// (1,0) and vectors with (0,1) on those lines; otherwise it does nothing or
// only renames the two lines.
//
// With BOUND > 0 a state at depth d is dropped when d + ceil(log2 |image|) >
// BOUND: one comparator maps at most two vectors to one, so that many more
// comparators are needed. The run then decides whether U_T(N) <= BOUND.
//
// Method after T. S. Tomar, "Exact sizes of networks that select the three or
// four largest of n elements" (2026); this program was written from the
// description of the method and shares no code with that paper's programs.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include <omp.h>

static int N, T, W;  // lines, ones per vector, 64-bit words per key
static std::vector<uint16_t> layer;
static std::vector<uint16_t> rank_of;

static inline uint64_t mix(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ull;
    return x ^ (x >> 33);
}

// Relabel the lines of image s by an invariant ordering and write the key.
static void make_key(const uint16_t* s, int m, uint64_t* key) {
    uint64_t col[16], acc[16];
    for (int b = 0; b < N; b++) col[b] = 0;
    for (int k = 0; k < m; k++)
        for (uint32_t v = s[k]; v; v &= v - 1) col[__builtin_ctz(v)]++;
    for (int round = 0; round < 3; round++) {  // colour refinement
        for (int b = 0; b < N; b++) acc[b] = 0;
        for (int k = 0; k < m; k++) {
            uint64_t sig = 0;
            for (uint32_t v = s[k]; v; v &= v - 1) sig += mix(col[__builtin_ctz(v)] + 0x9E3779B97F4A7C15ull);
            for (uint32_t v = s[k]; v; v &= v - 1) {
                int b = __builtin_ctz(v);
                acc[b] += mix(sig - mix(col[b] + 0x9E3779B97F4A7C15ull));
            }
        }
        for (int b = 0; b < N; b++) col[b] = mix(col[b] * 0x9E3779B97F4A7C15ull + acc[b]);
    }
    int order[16], pos[16];
    for (int b = 0; b < N; b++) order[b] = b;
    std::sort(order, order + N, [&](int a, int b) { return col[a] != col[b] ? col[a] < col[b] : a < b; });
    for (int p = 0; p < N; p++) pos[order[p]] = p;
    memset(key, 0, W * 8);
    for (int k = 0; k < m; k++) {
        uint32_t w = 0;
        for (uint32_t v = s[k]; v; v &= v - 1) w |= 1u << pos[__builtin_ctz(v)];
        int r = rank_of[w];
        key[r >> 6] |= 1ull << (r & 63);
    }
}

// Set of keys, split into shards by hash; each shard is an open-addressing
// table under its own lock. The all-zero key is the empty slot (no image is empty).
struct Shard {
    std::mutex mu;
    std::vector<uint64_t> slots;
    size_t count = 0, cap = 0;
};
static const int SHARD_BITS = 12;
static Shard shards[1 << SHARD_BITS];

static inline uint64_t hash_key(const uint64_t* key) {
    uint64_t h = 0;
    for (int i = 0; i < W; i++) h = mix(h ^ key[i]) + 0x9E3779B97F4A7C15ull * (i + 1);
    return mix(h);
}

static bool place(std::vector<uint64_t>& slots, size_t cap, const uint64_t* key, uint64_t h) {
    size_t i = (h >> SHARD_BITS) & (cap - 1);
    for (;;) {
        uint64_t* slot = &slots[i * W];
        bool empty = true;
        for (int k = 0; k < W; k++)
            if (slot[k]) {
                empty = false;
                break;
            }
        if (empty) {
            memcpy(slot, key, W * 8);
            return true;
        }
        if (!memcmp(slot, key, W * 8)) return false;
        i = (i + 1) & (cap - 1);
    }
}

static bool insert(const uint64_t* key) {  // true if the key is new
    uint64_t h = hash_key(key);
    Shard& sh = shards[h & ((1 << SHARD_BITS) - 1)];
    std::lock_guard<std::mutex> lock(sh.mu);
    if (sh.count * 10 >= sh.cap * 7) {
        size_t cap = sh.cap ? sh.cap * 2 : 64;
        std::vector<uint64_t> bigger(cap * W, 0);
        for (size_t i = 0; i < sh.cap; i++) {
            const uint64_t* slot = &sh.slots[i * W];
            bool empty = true;
            for (int k = 0; k < W; k++)
                if (slot[k]) empty = false;
            if (!empty) place(bigger, cap, slot, hash_key(slot));
        }
        sh.slots.swap(bigger);
        sh.cap = cap;
    }
    if (!place(sh.slots, sh.cap, key, h)) return false;
    sh.count++;
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: selbfs N T [BOUND] [THREADS] [START_FILE]\n");
        return 2;
    }
    N = atoi(argv[1]);
    T = atoi(argv[2]);
    int bound = argc > 3 ? atoi(argv[3]) : 0;
    if (argc > 4) omp_set_num_threads(atoi(argv[4]));
    if (N < 2 || N > 16 || T < 1 || T >= N) return 2;
    rank_of.assign(1u << N, 0xFFFF);
    for (uint32_t v = 0; v < (1u << N); v++)
        if (__builtin_popcount(v) == T) {
            rank_of[v] = layer.size();
            layer.push_back(v);
        }
    const int M = layer.size();
    W = (M + 63) / 64;
    auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    printf("selbfs N=%d T=%d layer=%d vectors, key=%d bytes, bound=%d, threads=%d\n", N, T, M, W * 8, bound,
           omp_get_max_threads());

    std::vector<uint64_t> frontier(W), next;
    int start_depth = 0;
    if (argc > 5) {  // continue from a level written by selgp
        FILE* f = fopen(argv[5], "rb");
        uint64_t header[4];
        if (!f || fread(header, 8, 4, f) != 4 || (int)header[0] != N || (int)header[1] != T) {
            fprintf(stderr, "cannot use start file %s\n", argv[5]);
            return 2;
        }
        start_depth = header[2];
        frontier.clear();
        std::vector<uint64_t> raw(W), key(W);
        std::vector<uint16_t> s(M);
        for (uint64_t q = 0; q < header[3]; q++) {
            if (fread(raw.data(), 8, W, f) != (size_t)W) return 2;
            int m = 0;
            for (int r = 0; r < M; r++)
                if (raw[r >> 6] >> (r & 63) & 1) s[m++] = layer[r];
            make_key(s.data(), m, key.data());
            if (insert(key.data())) frontier.insert(frontier.end(), key.begin(), key.end());
        }
        fclose(f);
        printf("starting at depth %d from %zu states in %s\n", start_depth, frontier.size() / W, argv[5]);
    } else {
        make_key(layer.data(), M, frontier.data());
        insert(frontier.data());
    }
    uint64_t total = frontier.size() / W;
    for (int depth = start_depth;; depth++) {
        const size_t parents = frontier.size() / W;
        if (!parents) {
            printf("no states left: U_%d(%d) > %d\n", T, N, bound);
            return 0;
        }
        std::atomic<bool> found{false};
        std::vector<std::vector<uint64_t>> out(omp_get_max_threads());
#pragma omp parallel
        {
            std::vector<uint64_t>& mine = out[omp_get_thread_num()];
            std::vector<uint16_t> s(M), c(M);
            std::vector<uint64_t> key(W);
            std::vector<uint8_t> mark(1u << N, 0);
#pragma omp for schedule(dynamic, 64)
            for (size_t p = 0; p < parents; p++) {
                const uint64_t* pk = &frontier[p * W];
                int m = 0;
                uint32_t zero_with_one[16] = {0};  // zero_with_one[i]: lines that are 0 in some vector where i is 1
                for (int r = 0; r < M; r++)
                    if (pk[r >> 6] >> (r & 63) & 1) {
                        uint32_t v = layer[r];
                        s[m++] = v;
                        for (uint32_t o = v; o; o &= o - 1) zero_with_one[__builtin_ctz(o)] |= ~v;
                    }
                for (int i = 0; i < N; i++)
                    for (int j = i + 1; j < N; j++) {
                        if (!((zero_with_one[i] >> j) & 1) || !((zero_with_one[j] >> i) & 1)) continue;
                        const uint32_t both = (1u << i) | (1u << j);
                        int mc = 0;
                        for (int k = 0; k < m; k++) {
                            uint32_t v = s[k];
                            if ((v & both) == (1u << i)) v ^= both;  // the 1 moves from line i to line j
                            if (!mark[v]) {
                                mark[v] = 1;
                                c[mc++] = v;
                            }
                        }
                        for (int k = 0; k < mc; k++) mark[c[k]] = 0;
                        if (mc == 1) {
                            found = true;
                            continue;
                        }
                        if (bound && depth + 1 + (32 - __builtin_clz(mc - 1)) > bound) continue;
                        make_key(c.data(), mc, key.data());
                        if (insert(key.data())) mine.insert(mine.end(), key.begin(), key.end());
                    }
            }
        }
        if (found) {
            printf("U_%d(%d) = %d  (states kept %llu, %.1fs)\n", T, N, depth + 1, (unsigned long long)total, secs());
            return 0;
        }
        next.clear();
        for (auto& v : out) {
            next.insert(next.end(), v.begin(), v.end());
            std::vector<uint64_t>().swap(v);
        }
        frontier.swap(next);
        total += frontier.size() / W;
        printf("depth %d: %zu new states (total %llu, %.1fs, about %.1f GB in the table)\n", depth + 1,
               frontier.size() / W, (unsigned long long)total, secs(), total * W * 8 * 1.6 / 1e9);
        fflush(stdout);
    }
}
