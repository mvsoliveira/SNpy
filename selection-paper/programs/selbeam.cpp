// selbeam: beam search for small (T,N)-selectors in the state space of selpath.cpp.
//
// usage: selbeam N T BOUND DMIN DMAX BEAM [THREADS] [SEED] [NOISE] [OUT_FILE]
//
// A constructive companion to the lower-bound programs. States are images of
// the 0-1 inputs with exactly T ones; a comparator moves a 1 from line i to
// line j. Each level keeps at most BEAM states (smallest image first, with
// multiplicative random NOISE on the size for variety), after dropping states
// whose image is the same up to relabelling of lines. The path limits DMIN and
// DMAX and the dead-end rule of selpath.cpp restrict the moves: a selector of
// minimum size s <= BOUND must satisfy them with DMIN = BOUND - U_T(N-1) and
// DMAX = BOUND - U_{T-1}(N-1), so they cut the space without losing optima.
//
// Only a positive answer means anything: the network found is written in
// standard form (min on the lower line, T largest on the highest T lines) and
// must still be checked with bin/verify. "nothing found" proves nothing.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <omp.h>

static int N, T, DMIN, DMAX;

static inline uint64_t mix(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ull;
    return x ^ (x >> 33);
}

struct State {
    std::vector<uint16_t> vecs;
    uint32_t desc[16];
    std::vector<uint8_t> seq;  // comparators so far: i, j pairs (the 1 moves from i to j)
};

// Hash of the image that is invariant under relabelling of the lines.
static uint64_t canon_hash(const uint16_t* s, int m, std::vector<uint16_t>& tmp) {
    uint64_t col[16] = {0}, acc[16];
    for (int k = 0; k < m; k++)
        for (uint32_t v = s[k]; v; v &= v - 1) col[__builtin_ctz(v)]++;
    for (int round = 0; round < 3; round++) {
        memset(acc, 0, sizeof acc);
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
    tmp.resize(m);
    for (int k = 0; k < m; k++) {
        uint32_t w = 0;
        for (uint32_t v = s[k]; v; v &= v - 1) w |= 1u << pos[__builtin_ctz(v)];
        tmp[k] = w;
    }
    std::sort(tmp.begin(), tmp.end());
    uint64_t h = m;
    for (int k = 0; k < m; k++) h = mix(h * 0x9E3779B97F4A7C15ull + tmp[k] + 1);
    return h;
}

struct Cand {
    uint64_t hash;
    float score;
    uint32_t parent;
    uint8_t i, j;
};

// Apply comparator (i -> j) to par; returns the child image size, fills c and cd. Returns 0 if not allowed.
static int child(const State& par, int i, int j, int depth, int bound, std::vector<uint16_t>& c, uint32_t* cd,
                 std::vector<uint8_t>& mark) {
    const uint32_t mins = (par.desc[i] & 0xFFFF) + (par.desc[j] & 0xFFFF);
    const uint32_t maxs = (par.desc[i] >> 16) + (par.desc[j] >> 16);
    if (mins >> (4 * DMIN) || maxs >> (4 * DMAX)) return 0;
    const uint32_t both = (1u << i) | (1u << j);
    c.clear();
    bool changed = false;
    for (uint16_t v0 : par.vecs) {
        uint32_t v = v0;
        if ((v & both) == (1u << i)) {
            v ^= both;
            changed = true;
        }
        if (!mark[v]) {
            mark[v] = 1;
            c.push_back(v);
        }
    }
    for (uint16_t v : c) mark[v] = 0;
    if (!changed || c.size() == par.vecs.size()) {
        // The image must change as a set; a pure relabelling of it gains nothing.
        if (!changed) return 0;
    }
    const int mc = c.size();
    if (mc == 1) {
        memcpy(cd, par.desc, 16 * sizeof(uint32_t));
        return 1;
    }
    if (depth + 1 + (32 - __builtin_clz(mc - 1)) > bound) return 0;
    memcpy(cd, par.desc, 16 * sizeof(uint32_t));
    cd[i] = mins << 4;
    cd[j] = (maxs << 4) << 16;
    int cnt[16] = {0}, ones = 0, zeros = 0;
    for (uint16_t v : c)
        for (uint32_t o = v; o; o &= o - 1) cnt[__builtin_ctz(o)]++;
    for (int b = 0; b < N; b++) {
        if (cnt[b] == mc) ones++;
        else if (cnt[b] == 0) zeros++;
        else if (((cd[b] >> (4 * DMIN)) & 0xF) || ((cd[b] >> (16 + 4 * DMAX)) & 0xF)) return 0;  // dead end
    }
    // One comparator settles at most one line to 1 and one line to 0.
    if (depth + 1 + std::max(T - ones, N - T - zeros) > bound) return 0;
    return mc;
}

int main(int argc, char** argv) {
    if (argc < 7) {
        fprintf(stderr, "usage: selbeam N T BOUND DMIN DMAX BEAM [THREADS] [SEED] [NOISE] [OUT_FILE]\n");
        return 2;
    }
    N = atoi(argv[1]);
    T = atoi(argv[2]);
    const int bound = atoi(argv[3]);
    DMIN = atoi(argv[4]);
    DMAX = atoi(argv[5]);
    const size_t beam = atol(argv[6]);
    if (argc > 7) omp_set_num_threads(atoi(argv[7]));
    const uint64_t seed = argc > 8 ? atoll(argv[8]) : 1;
    const double noise = argc > 9 ? atof(argv[9]) : 0.1;
    const char* out_file = argc > 10 ? argv[10] : nullptr;
    if (N < 2 || N > 16 || T < 1 || T >= N || DMIN < 1 || DMAX < 1) return 2;
    const bool free_min = DMIN > 3, free_max = DMAX > 3;
    if (free_min) DMIN = 3;
    if (free_max) DMAX = 3;
    auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };

    std::vector<State> level(1);
    for (uint32_t v = 0; v < (1u << N); v++)
        if (__builtin_popcount(v) == T) level[0].vecs.push_back(v);
    for (int b = 0; b < 16; b++) level[0].desc[b] = b < N ? (free_min ? 0 : 1u) | (free_max ? 0 : 1u << 16) : 0;
    printf("selbeam N=%d T=%d bound=%d limits %d %d beam=%zu seed=%llu noise=%.2f threads=%d\n", N, T, bound, atoi(argv[4]),
           atoi(argv[5]), beam, (unsigned long long)seed, noise, omp_get_max_threads());

    for (int depth = 0; depth < bound; depth++) {
        if (level.empty()) {
            printf("nothing found within %d comparators (beam search, proves nothing) %.1fs\n", bound, secs());
            return 1;
        }
        std::vector<std::vector<Cand>> out(omp_get_max_threads());
        std::atomic<long> winner{-1};
        std::atomic<int> wi{0}, wj{0};
#pragma omp parallel
        {
            std::vector<Cand>& mine = out[omp_get_thread_num()];
            std::vector<uint8_t> mark(1u << N, 0);
            std::vector<uint16_t> c, tmp;
            uint32_t cd[16];
#pragma omp for schedule(dynamic, 16)
            for (size_t p = 0; p < level.size(); p++) {
                const State& par = level[p];
                uint32_t zero_with_one[16] = {0};
                for (uint16_t v : par.vecs)
                    for (uint32_t o = v; o; o &= o - 1) zero_with_one[__builtin_ctz(o)] |= ~(uint32_t)v;
                for (int i = 0; i < N; i++)
                    for (int j = 0; j < N; j++) {
                        if (i == j) continue;
                        // Needs a vector with (1,0) and one with (0,1) on (i,j), else nothing merges.
                        if (!((zero_with_one[i] >> j) & 1) || !((zero_with_one[j] >> i) & 1)) continue;
                        const int mc = child(par, i, j, depth, bound, c, cd, mark);
                        if (!mc) continue;
                        if (mc == 1) {
                            winner = (long)p;
                            wi = i;
                            wj = j;
                            continue;
                        }
                        Cand cand;
                        cand.hash = canon_hash(c.data(), mc, tmp);
                        const double r = (mix(cand.hash ^ mix(seed + depth * 1000003ull)) >> 11) * (1.0 / 9007199254740992.0);
                        cand.score = (float)(mc * (1.0 + noise * r));
                        cand.parent = p;
                        cand.i = i;
                        cand.j = j;
                        mine.push_back(cand);
                    }
            }
        }
        if (winner >= 0) {
            std::vector<uint8_t> seq = level[winner].seq;
            seq.push_back(wi);
            seq.push_back(wj);
            // Standard form: whenever the max goes to the lower line, swap the two labels from here on.
            int lab[16];
            for (int b = 0; b < N; b++) lab[b] = b;
            printf("FOUND %d comparators (%.1fs):", (int)seq.size() / 2, secs());
            FILE* f = out_file ? fopen(out_file, "w") : nullptr;
            for (size_t k = 0; k < seq.size(); k += 2) {
                int a = lab[seq[k]], b = lab[seq[k + 1]];  // min stays on a, max goes to b
                if (a > b) {
                    std::swap(lab[seq[k]], lab[seq[k + 1]]);
                    std::swap(a, b);
                }
                printf(" %d:%d", a, b);
                if (f) fprintf(f, "%d:%d ", a, b);
            }
            printf("\n");
            if (f) {
                fprintf(f, "\n");
                fclose(f);
            }
            return 0;
        }
        std::vector<Cand> all;
        size_t total = 0;
        for (auto& v : out) total += v.size();
        all.reserve(total);
        for (auto& v : out) all.insert(all.end(), v.begin(), v.end());
        std::sort(all.begin(), all.end(), [](const Cand& x, const Cand& y) { return x.hash != y.hash ? x.hash < y.hash : x.parent < y.parent; });
        all.erase(std::unique(all.begin(), all.end(), [](const Cand& x, const Cand& y) { return x.hash == y.hash; }), all.end());
        const size_t distinct = all.size();
        if (all.size() > beam) {
            std::nth_element(all.begin(), all.begin() + beam, all.end(), [](const Cand& x, const Cand& y) { return x.score < y.score; });
            all.resize(beam);
        }
        std::vector<State> next(all.size());
        float best = 1e30f;
#pragma omp parallel
        {
            std::vector<uint8_t> mark(1u << N, 0);
            std::vector<uint16_t> c;
#pragma omp for schedule(dynamic, 64)
            for (size_t k = 0; k < all.size(); k++) {
                const State& par = level[all[k].parent];
                State& st = next[k];
                child(par, all[k].i, all[k].j, depth, bound, c, st.desc, mark);
                st.vecs = c;
                st.seq = par.seq;
                st.seq.push_back(all[k].i);
                st.seq.push_back(all[k].j);
            }
        }
        for (auto& st : next) best = std::min(best, (float)st.vecs.size());
        printf("depth %d: %zu children, %zu distinct, kept %zu, smallest image %.0f (%.1fs)\n", depth + 1, total, distinct,
               next.size(), best, secs());
        fflush(stdout);
        level.swap(next);
    }
    printf("nothing found within %d comparators (beam search, proves nothing) %.1fs\n", bound, secs());
    return 1;
}
