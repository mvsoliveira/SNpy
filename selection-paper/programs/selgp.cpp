// selgp: exact minimum size of unordered selection networks, U_t(n), by
// generate-and-prune with subsumption over images of one weight layer.
//
// usage: selgp N T [BOUND] [THREADS] [NODE_LIMIT] [DUMP_DEPTH DUMP_FILE]
//
// NODE_LIMIT caps each permutation search (0 = no cap); a search that is cut
// off counts as "not subsumed", which keeps the result exact. With DUMP_DEPTH
// the run stops after pruning that depth and writes the level for selbfs to
// continue from: every state reachable at that depth is subsumed by a written
// one, so continuing from the written set finds the same minimum.
//
// Same state model as selbfs.cpp (image of the 0-1 inputs with exactly T ones;
// complete when the image is one vector), but each level is pruned harder:
// image B is dropped when some kept image A of the same level satisfies
// pi(A) subset of B for a permutation pi of the lines ("A subsumes B"). This is
// sound: if comparators C take B to a single vector, then C relabelled by pi
// takes A to a subset of that image, hence to a single vector, with the same
// number of comparators. It is the pruning rule of Codish, Cruz-Filipe, Frank
// and Schneider-Kamp (2014) for sorting networks, applied to one weight layer.
//
// With BOUND > 0, an image at depth d is dropped when d + ceil(log2 |image|) >
// BOUND, and the run decides whether U_T(N) <= BOUND.
//
// Shares no code with selbfs.cpp beyond the relabelling invariant; the two are
// meant to cross-check each other.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_set>
#include <vector>

#include <omp.h>

static int N, T, M, W;
static std::vector<uint16_t> layer, rank_of;
static std::atomic<uint64_t> st_pairs{0}, st_dfs{0}, st_nodes{0}, st_cut{0};
static long NODE_LIMIT = 0;  // 0 = unlimited; a cut-off search counts as "not subsumed", which is sound

static inline uint64_t mix(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ull;
    return x ^ (x >> 33);
}

struct Image {
    std::vector<uint16_t> vecs;   // relabelled by the invariant ordering, sorted
    std::vector<uint64_t> bits;   // the same set as a bitmap over layer ranks
    uint16_t col[16];             // col[i]: vectors with a 1 on line i
    uint16_t sorted_col[16];      // col sorted ascending
    std::vector<uint16_t> pair;   // pair[i*N+j]: vectors with 1 on i and 0 on j
    uint64_t hash;

    void finish() {  // fill everything from vecs
        std::sort(vecs.begin(), vecs.end());
        bits.assign(W, 0);
        memset(col, 0, sizeof col);
        pair.assign(N * N, 0);
        hash = 0;
        for (uint16_t v : vecs) {
            int r = rank_of[v];
            bits[r >> 6] |= 1ull << (r & 63);
            hash = mix(hash + v + 1);
            for (uint32_t o = v; o; o &= o - 1) {
                int i = __builtin_ctz(o);
                col[i]++;
                for (uint32_t z = ~v & ((1u << N) - 1); z; z &= z - 1) pair[i * N + __builtin_ctz(z)]++;
            }
        }
        memcpy(sorted_col, col, sizeof col);
        std::sort(sorted_col, sorted_col + N);
    }
};

// Relabel the lines by an invariant ordering (ties by old index).
static void relabel(std::vector<uint16_t>& s) {
    uint64_t col[16] = {0}, acc[16];
    for (uint16_t x : s)
        for (uint32_t v = x; v; v &= v - 1) col[__builtin_ctz(v)]++;
    for (int round = 0; round < 3; round++) {
        memset(acc, 0, sizeof acc);
        for (uint16_t x : s) {
            uint64_t sig = 0;
            for (uint32_t v = x; v; v &= v - 1) sig += mix(col[__builtin_ctz(v)] + 0x9E3779B97F4A7C15ull);
            for (uint32_t v = x; v; v &= v - 1) {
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
    for (uint16_t& x : s) {
        uint32_t w = 0;
        for (uint32_t v = x; v; v &= v - 1) w |= 1u << pos[__builtin_ctz(v)];
        x = w;
    }
}

// Is there a permutation pi of the lines with pi(A) a subset of B?
static bool subsumes(const Image& A, const Image& B) {
    const int a = A.vecs.size(), b = B.vecs.size(), d = b - a;
    if (d < 0) return false;
    // Line i of A can go to line j of B only if col_A(i) <= col_B(j) and the same for the zeros.
    for (int k = 0; k < N; k++)
        if (A.sorted_col[k] > B.sorted_col[k] || B.sorted_col[k] > A.sorted_col[k] + d) return false;
    uint32_t compat[16];
    int order[16];
    for (int i = 0; i < N; i++) {
        compat[i] = 0;
        for (int j = 0; j < N; j++)
            if (A.col[i] <= B.col[j] && B.col[j] <= A.col[i] + d) compat[i] |= 1u << j;
        if (!compat[i]) return false;
        order[i] = i;
    }
    std::sort(order, order + N, [&](int x, int y) { return __builtin_popcount(compat[x]) < __builtin_popcount(compat[y]); });
    int pi[16];
    // Depth-first assignment of lines, checked pairwise against the (1,0) counts.
    struct Rec {
        const Image &A, &B;
        const uint32_t* compat;
        const int* order;
        int* pi;
        long nodes = 0;
        bool go(int k, uint32_t used) {
            ++nodes;
            if (NODE_LIMIT && nodes > NODE_LIMIT) return false;
            if (k == N) {
                for (uint16_t v : A.vecs) {
                    uint32_t w = 0;
                    for (uint32_t o = v; o; o &= o - 1) w |= 1u << pi[__builtin_ctz(o)];
                    int r = rank_of[w];
                    if (!(B.bits[r >> 6] >> (r & 63) & 1)) return false;
                }
                return true;
            }
            int i = order[k];
            for (uint32_t opts = compat[i] & ~used; opts; opts &= opts - 1) {
                int j = __builtin_ctz(opts);
                bool ok = true;
                for (int q = 0; q < k && ok; q++) {
                    int i2 = order[q], j2 = pi[i2];
                    ok = A.pair[i * N + i2] <= B.pair[j * N + j2] && A.pair[i2 * N + i] <= B.pair[j2 * N + j];
                }
                if (!ok) continue;
                pi[i] = j;
                if (go(k + 1, used | (1u << j))) return true;
            }
            return false;
        }
    } rec{A, B, compat, order, pi};
    bool r = rec.go(0, 0);
    st_dfs.fetch_add(1, std::memory_order_relaxed);
    st_nodes.fetch_add(rec.nodes, std::memory_order_relaxed);
    if (NODE_LIMIT && rec.nodes > NODE_LIMIT) st_cut.fetch_add(1, std::memory_order_relaxed);
    return r;
}

// Kept images of one size, ordered by their sorted column counts, so that the
// images passing the column-count test of subsumes() for a given B can be found
// by descending one coordinate at a time instead of scanning them all.
struct Group {
    int size;
    std::vector<uint32_t> ids;

    bool any_subsumes(const std::vector<Image>& kept, const Image& B, size_t lo, size_t hi, int k) const {
        if (k == N || hi - lo <= 4) {
            for (size_t q = lo; q < hi; q++)
                if (subsumes(kept[ids[q]], B)) return true;
            return false;
        }
        const int d = (int)B.vecs.size() - size;
        const int low = std::max(0, (int)B.sorted_col[k] - d), high = B.sorted_col[k];
        // ids[lo..hi) agree on coordinates < k and are ascending in coordinate k.
        size_t pos = std::partition_point(ids.begin() + lo, ids.begin() + hi,
                                          [&](uint32_t x) { return kept[x].sorted_col[k] < low; }) - ids.begin();
        while (pos < hi) {
            const int v = kept[ids[pos]].sorted_col[k];
            if (v > high) break;
            size_t end = std::partition_point(ids.begin() + pos, ids.begin() + hi,
                                              [&](uint32_t x) { return kept[x].sorted_col[k] <= v; }) - ids.begin();
            if (any_subsumes(kept, B, pos, end, k + 1)) return true;
            pos = end;
        }
        return false;
    }
};

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: selgp N T [BOUND] [THREADS] [NODE_LIMIT] [DUMP_DEPTH DUMP_FILE]\n");
        return 2;
    }
    N = atoi(argv[1]);
    T = atoi(argv[2]);
    int bound = argc > 3 ? atoi(argv[3]) : 0;
    if (argc > 4) omp_set_num_threads(atoi(argv[4]));
    if (argc > 5) NODE_LIMIT = atol(argv[5]);
    const int dump_depth = argc > 7 ? atoi(argv[6]) : 0;  // stop after pruning this depth and write the level
    const char* dump_file = argc > 7 ? argv[7] : "";
    if (N < 2 || N > 16 || T < 1 || T >= N) return 2;
    rank_of.assign(1u << N, 0xFFFF);
    for (uint32_t v = 0; v < (1u << N); v++)
        if (__builtin_popcount(v) == T) {
            rank_of[v] = layer.size();
            layer.push_back(v);
        }
    M = layer.size();
    W = (M + 63) / 64;
    auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    printf("selgp N=%d T=%d layer=%d vectors, bound=%d, threads=%d\n", N, T, M, bound, omp_get_max_threads());

    std::vector<Image> level(1);
    level[0].vecs = layer;
    level[0].finish();
    uint64_t kept_total = 1;
    for (int depth = 0;; depth++) {
        if (level.empty()) {
            printf("no images left: U_%d(%d) > %d\n", T, N, bound);
            return 0;
        }
        // Generate: every comparator that sees both (1,0) and (0,1).
        std::atomic<bool> found{false};
        std::vector<std::vector<Image>> out(omp_get_max_threads());
#pragma omp parallel
        {
            std::vector<Image>& mine = out[omp_get_thread_num()];
            std::vector<uint8_t> mark(1u << N, 0);
#pragma omp for schedule(dynamic, 16)
            for (size_t p = 0; p < level.size(); p++) {
                const Image& par = level[p];
                for (int i = 0; i < N; i++)
                    for (int j = i + 1; j < N; j++) {
                        if (!par.pair[i * N + j] || !par.pair[j * N + i]) continue;
                        const uint32_t both = (1u << i) | (1u << j);
                        Image c;
                        for (uint16_t v0 : par.vecs) {
                            uint32_t v = v0;
                            if ((v & both) == (1u << i)) v ^= both;
                            if (!mark[v]) {
                                mark[v] = 1;
                                c.vecs.push_back(v);
                            }
                        }
                        for (uint16_t v : c.vecs) mark[v] = 0;
                        if (c.vecs.size() == 1) {
                            found = true;
                            continue;
                        }
                        if (bound && depth + 1 + (32 - __builtin_clz((uint32_t)c.vecs.size() - 1)) > bound) continue;
                        relabel(c.vecs);
                        c.finish();
                        mine.push_back(std::move(c));
                    }
            }
        }
        if (found) {
            printf("U_%d(%d) = %d  (images kept %llu, %.1fs)\n", T, N, depth + 1, (unsigned long long)kept_total, secs());
            return 0;
        }
        // Merge and drop exact duplicates (equal relabelled images).
        std::vector<Image> cand;
        {
            std::unordered_set<uint64_t> seen_hash;  // only a pre-filter; equality is checked on the vectors
            std::vector<std::vector<size_t>> by_hash_bucket;
            size_t generated = 0;
            for (auto& v : out) generated += v.size();
            cand.reserve(generated);
            for (auto& v : out)
                for (auto& im : v) cand.push_back(std::move(im));
            std::sort(cand.begin(), cand.end(), [](const Image& x, const Image& y) {
                if (x.vecs.size() != y.vecs.size()) return x.vecs.size() < y.vecs.size();
                if (x.hash != y.hash) return x.hash < y.hash;
                return x.vecs < y.vecs;
            });
            cand.erase(std::unique(cand.begin(), cand.end(), [](const Image& x, const Image& y) { return x.vecs == y.vecs; }),
                       cand.end());
            (void)seen_hash;
            (void)by_hash_bucket;
        }
        const size_t distinct = cand.size();
        // Prune: ascending size, group by size. An image survives if no kept image subsumes it.
        std::vector<Image> kept;
        std::vector<Group> groups;
        size_t g0 = 0;
        while (g0 < cand.size()) {
            size_t g1 = g0;
            while (g1 < cand.size() && cand[g1].vecs.size() == cand[g0].vecs.size()) g1++;
            std::vector<uint8_t> dead(g1 - g0, 0);
            const size_t smaller = kept.size();
#pragma omp parallel for schedule(dynamic, 8)
            for (size_t k = g0; k < g1; k++)
                for (const Group& g : groups)
                    if (g.any_subsumes(kept, cand[k], 0, g.ids.size(), 0)) {
                        dead[k - g0] = 1;
                        break;
                    }
            // Within the group sizes are equal, so subsumption means "same up to relabelling", which
            // forces equal sorted column counts. Bucket the survivors by that and clean each bucket.
            std::vector<size_t> surv;
            for (size_t k = g0; k < g1; k++)
                if (!dead[k - g0]) surv.push_back(k);
            std::sort(surv.begin(), surv.end(), [&](size_t x, size_t y) {
                int c = memcmp(cand[x].sorted_col, cand[y].sorted_col, sizeof cand[x].sorted_col);
                return c ? c < 0 : x < y;
            });
            std::vector<size_t> starts;
            for (size_t q = 0; q < surv.size(); q++)
                if (!q || memcmp(cand[surv[q]].sorted_col, cand[surv[q - 1]].sorted_col, sizeof cand[0].sorted_col))
                    starts.push_back(q);
            starts.push_back(surv.size());
            std::vector<uint8_t> dup(surv.size(), 0);
#pragma omp parallel for schedule(dynamic, 1)
            for (size_t bk = 0; bk < starts.size() - 1; bk++)
                for (size_t q = starts[bk]; q < starts[bk + 1]; q++)
                    for (size_t r = starts[bk]; r < q; r++)
                        if (!dup[r] && subsumes(cand[surv[r]], cand[surv[q]])) {
                            dup[q] = 1;
                            break;
                        }
            for (size_t q = 0; q < surv.size(); q++)
                if (!dup[q]) kept.push_back(std::move(cand[surv[q]]));
            if (kept.size() > smaller) {
                Group g;
                g.size = kept.back().vecs.size();
                for (size_t a = smaller; a < kept.size(); a++) g.ids.push_back(a);
                std::sort(g.ids.begin(), g.ids.end(), [&](uint32_t x, uint32_t y) {
                    return std::lexicographical_compare(kept[x].sorted_col, kept[x].sorted_col + N, kept[y].sorted_col,
                                                        kept[y].sorted_col + N);
                });
                groups.push_back(std::move(g));
            }
            g0 = g1;
        }
        kept_total += kept.size();
        if (dump_depth == depth + 1) {  // hand the pruned level to selbfs
            FILE* f = fopen(dump_file, "wb");
            uint64_t header[4] = {(uint64_t)N, (uint64_t)T, (uint64_t)(depth + 1), kept.size()};
            fwrite(header, 8, 4, f);
            for (const Image& im : kept) fwrite(im.bits.data(), 8, W, f);
            fclose(f);
            printf("depth %d: wrote %zu images to %s (%.1fs)\n", depth + 1, kept.size(), dump_file, secs());
            return 0;
        }
        printf("depth %d: %zu distinct, %zu kept after pruning (total kept %llu, %.1fs) searches %.3g, "
               "nodes/search %.1f, cut off %.3g\n", depth + 1, distinct, kept.size(), (unsigned long long)kept_total,
               secs(), (double)st_dfs, st_dfs ? (double)st_nodes / st_dfs : 0.0, (double)st_cut);
        st_pairs = st_dfs = st_nodes = st_cut = 0;
        fflush(stdout);
        level.swap(kept);
    }
}
