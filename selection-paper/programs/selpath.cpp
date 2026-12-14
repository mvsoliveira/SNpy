// selpath: is there a (T,N)-selector with at most BOUND comparators in which
// every minimum path has at most DMIN comparators and every maximum path at
// most DMAX?
//
// usage: selpath N T BOUND DMIN DMAX [THREADS] [DEAD_END_PRUNING=1] [MAX_STATES]
//
// Why this decides exact values. Take a (T,N)-selector of size s (the T largest
// of N inputs go to T fixed lines). Feed -infinity on input x: it leaves every
// comparator it meets on the min side and the other value passes through, so
// deleting the k comparators on its path leaves a (T,N-1)-selector of size
// s - k. Hence k <= s - U_T(N-1) for every input x. Feeding +infinity instead
// leaves a (T-1,N-1)-selector, so the maximum path from every input has at most
// s - U_{T-1}(N-1) comparators. With s = BOUND these two numbers are DMIN and
// DMAX. If the search below finds no selector, none of size <= BOUND exists.
//
// The search is the breadth-first search of selbfs.cpp (images of the layer of
// 0-1 inputs with exactly T ones, merged only up to relabelling of lines). Each
// state also carries tokens for the path that first reached it: for every
// input, where its minimum and its maximum currently sit and how many
// comparators each has met (only the number of tokens of each kind and count
// on each line matters). A comparator moves all minimum tokens of its two lines
// to the min line and all maximum tokens to the max line, adding one to each
// count; it is skipped if a count would exceed its limit.
//
// States are merged on the image alone; the tokens are not part of the key.
// This is sound. Let s <= BOUND be the true minimum size. Every selector of
// size s meets the path limits (shown above) and each of its comparators
// changes the image (a comparator that does not could be deleted). Claim: at
// every depth d <= s some kept state was reached by a path P that is the first
// d comparators of a size-s selector. The next comparator of that selector is
// then allowed from the tokens of P, so its child is generated. If the child is
// dropped because its image equals, up to relabelling, the image of a state
// kept at the same depth via a path P', then P' followed by the relabelled
// rest of the selector is again a selector of size s, so the claim passes to
// P'. It cannot have been seen at a smaller depth, because that would give a
// selector smaller than s.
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

static int N, T, W, R, DMIN, DMAX;  // lines, ones per vector, key (image) words, record words, path limits
static std::vector<uint16_t> layer;
static std::vector<uint16_t> rank_of;

static inline uint64_t mix(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ull;
    return x ^ (x >> 33);
}

// Token descriptor of a line: eight 4-bit counters. Nibble c (0..3) counts the
// minimum tokens on the line that have met c comparators; nibble 4+c the same
// for maximum tokens.
// Relabel the lines of image s by an invariant ordering and write the record:
// the key (image bitmap, W words) followed by the descriptors in the new line order.
static void make_key(const uint16_t* s, int m, const uint32_t* desc, uint64_t* key) {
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
    memset(key, 0, R * 8);
    for (int k = 0; k < m; k++) {
        uint32_t w = 0;
        for (uint32_t v = s[k]; v; v &= v - 1) w |= 1u << pos[__builtin_ctz(v)];
        int r = rank_of[w];
        key[r >> 6] |= 1ull << (r & 63);
    }
    for (int b = 0; b < N; b++) key[W + pos[b] / 2] |= (uint64_t)desc[b] << (32 * (pos[b] % 2));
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
    if (argc < 6) {
        fprintf(stderr, "usage: selpath N T BOUND DMIN DMAX [THREADS] [DEAD_END_PRUNING=1] [MAX_STATES]\n");
        return 2;
    }
    N = atoi(argv[1]);
    T = atoi(argv[2]);
    const int bound = atoi(argv[3]);
    DMIN = atoi(argv[4]);
    DMAX = atoi(argv[5]);
    if (argc > 6) omp_set_num_threads(atoi(argv[6]));
    const bool dead_end_pruning = argc <= 7 || atoi(argv[7]) != 0;
    const uint64_t max_states = argc > 8 ? strtoull(argv[8], nullptr, 10) : 0;  // give up beyond this many
    if (N < 2 || N > 15 || T < 1 || T >= N || DMIN < 1 || DMAX < 1 || bound < 1) return 2;
    if (DMIN > 3) DMIN = 3;  // counts are capped at 3, so a limit above 3 is relaxed to "no limit"
    if (DMAX > 3) DMAX = 3;
    const bool free_min = atoi(argv[4]) > 3, free_max = atoi(argv[5]) > 3;
    rank_of.assign(1u << N, 0xFFFF);
    for (uint32_t v = 0; v < (1u << N); v++)
        if (__builtin_popcount(v) == T) {
            rank_of[v] = layer.size();
            layer.push_back(v);
        }
    const int M = layer.size();
    W = (M + 63) / 64;
    R = W + (N + 1) / 2;
    auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    printf("selpath N=%d T=%d bound=%d min paths <= %s, max paths <= %s, layer=%d vectors, threads=%d\n", N, T, bound,
           free_min ? "any" : argv[4], free_max ? "any" : argv[5], M, omp_get_max_threads());

    std::vector<uint64_t> frontier(R), next;
    {
        uint32_t desc[16];
        for (int b = 0; b < N; b++) desc[b] = (free_min ? 0 : 1u) | (free_max ? 0 : 1u << 16);
        make_key(layer.data(), M, desc, frontier.data());
        insert(frontier.data());
    }
    uint64_t total = 1;
    for (int depth = 0; depth < bound; depth++) {
        const size_t parents = frontier.size() / R;
        if (!parents) break;
        std::atomic<bool> found{false};
        std::vector<std::vector<uint64_t>> out(omp_get_max_threads());
#pragma omp parallel
        {
            std::vector<uint64_t>& mine = out[omp_get_thread_num()];
            std::vector<uint16_t> s(M), c(M);
            std::vector<uint64_t> key(R);
            std::vector<uint8_t> mark(1u << N, 0);
#pragma omp for schedule(dynamic, 64)
            for (size_t p = 0; p < parents; p++) {
                const uint64_t* pk = &frontier[p * R];
                int m = 0;
                uint32_t zero_with_one[16] = {0}, desc[16], cd[16];
                for (int r = 0; r < M; r++)
                    if (pk[r >> 6] >> (r & 63) & 1) {
                        uint32_t v = layer[r];
                        s[m++] = v;
                        for (uint32_t o = v; o; o &= o - 1) zero_with_one[__builtin_ctz(o)] |= ~v;
                    }
                for (int b = 0; b < N; b++) desc[b] = (uint32_t)(pk[W + b / 2] >> (32 * (b % 2)));
                for (int i = 0; i < N; i++)
                    for (int j = i + 1; j < N; j++) {
                        if (!((zero_with_one[i] >> j) & 1) || !((zero_with_one[j] >> i) & 1)) continue;
                        // Tokens: minima of both lines go to i, maxima to j, each count + 1.
                        const uint32_t mins = (desc[i] & 0xFFFF) + (desc[j] & 0xFFFF);
                        const uint32_t maxs = (desc[i] >> 16) + (desc[j] >> 16);
                        if (mins >> (4 * DMIN) || maxs >> (4 * DMAX)) continue;  // a token would exceed its limit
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
                        if (depth + 1 + (32 - __builtin_clz(mc - 1)) > bound) continue;
                        memcpy(cd, desc, sizeof cd);
                        cd[i] = mins << 4;
                        cd[j] = (maxs << 4) << 16;
                        if (dead_end_pruning) {
                            // A line is mixed if the image has both values on it; the image can only become a
                            // single vector if every mixed line meets another comparator. A line holding a token
                            // that has reached its limit can meet none, and one comparator settles at most two lines.
                            int colc[16] = {0}, mixed = 0;
                            for (int k = 0; k < mc; k++)
                                for (uint32_t v = c[k]; v; v &= v - 1) colc[__builtin_ctz(v)]++;
                            bool dead = false;
                            for (int b = 0; b < N && !dead; b++)
                                if (colc[b] != 0 && colc[b] != mc) {
                                    mixed++;
                                    dead = ((cd[b] >> (4 * DMIN)) & 0xF) || ((cd[b] >> (16 + 4 * DMAX)) & 0xF);
                                }
                            if (dead || depth + 1 + (mixed + 1) / 2 > bound) continue;
                        }
                        make_key(c.data(), mc, cd, key.data());
                        if (insert(key.data())) mine.insert(mine.end(), key.begin(), key.end());
                    }
            }
        }
        if (found) {
            printf("FOUND: a selector with %d comparators satisfies the path limits (states kept %llu, %.1fs)\n",
                   depth + 1, (unsigned long long)total, secs());
            return 0;
        }
        next.clear();
        for (auto& v : out) {
            next.insert(next.end(), v.begin(), v.end());
            std::vector<uint64_t>().swap(v);
        }
        frontier.swap(next);
        total += frontier.size() / R;
        if (max_states && total > max_states) {
            printf("GAVE UP: more than %llu states\n", (unsigned long long)max_states);
            return 3;
        }
        printf("depth %d: %zu new states (total %llu, %.1fs, about %.1f GB in the table)\n", depth + 1,
               frontier.size() / R, (unsigned long long)total, secs(), total * W * 8 * 1.6 / 1e9);
        fflush(stdout);
    }
    printf("NONE: no (%d,%d)-selector with at most %d comparators satisfies the path limits (states kept %llu, %.1fs)\n",
           T, N, bound, (unsigned long long)total, secs());
    return 0;
}
