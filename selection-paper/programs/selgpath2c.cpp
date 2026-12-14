// selgpath2c: selgpath2.cpp that also writes a certificate for a NONE answer.
//
// usage: selgpath2c N T1 T2 BOUND DMIN DMAX THREADS CERT_DIR
//
// For every level the file CERT_DIR/level_DD.bin lists (a) the kept images, each
// by the comparator that produced it from a kept image of the previous level,
// and (b) for every generated child (parent, comparator) the kept image that
// covers it together with the permutation of lines that maps the kept image
// into the child. All line numbers are those of the original network (no
// relabelling), so lower/certcheck.cpp can replay everything with its own
// code and needs no search. See selgpath2.cpp for the method.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_set>
#include <string>
#include <vector>

#include <omp.h>

static int N, T, T2, M, W, DMIN, DMAX;
static std::vector<uint16_t> layer, rank_of;
static std::atomic<uint64_t> st_pairs{0}, st_dfs{0}, st_nodes{0}, st_cut{0};
static long NODE_LIMIT = 0;
static thread_local int tl_pi[16];
static thread_local uint32_t tl_who;  // 0 = unlimited; a cut-off search counts as "not subsumed", which is sound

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
    uint32_t par = 0;             // index of the parent in the previous level
    uint8_t oa = 0, ob = 0;       // the comparator that made this image, original line numbers (1 moves oa -> ob)
    uint8_t orig[16];             // orig[l]: original line now labelled l
    std::vector<uint8_t> seq;     // comparators so far in original line numbers: (min line, max line) pairs
    uint32_t desc[16];            // tokens per line: nibble c = min tokens with c comparators, nibble 4+c = max tokens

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
static void relabel(std::vector<uint16_t>& s, uint32_t* desc, uint8_t* orig) {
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
    uint32_t nd[16];
    for (int b = 0; b < N; b++) nd[pos[b]] = desc[b];
    memcpy(desc, nd, sizeof nd);
    uint8_t no[16];
    for (int b = 0; b < N; b++) no[pos[b]] = orig[b];
    memcpy(orig, no, N);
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
    if (r) memcpy(tl_pi, pi, sizeof pi);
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
                if (subsumes(kept[ids[q]], B)) {
                    tl_who = ids[q];
                    return true;
                }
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
        fprintf(stderr, "usage: selgpath2c N T1 T2 BOUND DMIN DMAX THREADS CERT_DIR\n");
        return 2;
    }
    N = atoi(argv[1]);
    T = atoi(argv[2]);
    if (argc < 7) return 2;
    T2 = atoi(argv[3]);
    int bound = atoi(argv[4]);
    DMIN = atoi(argv[5]);
    DMAX = atoi(argv[6]);
    if (argc < 9) return 2;
    omp_set_num_threads(atoi(argv[7]));
    const std::string cert_dir = argv[8];
    if (N < 2 || N > 16 || T < 1 || T2 < T || T2 >= N || bound < 1 || DMIN < 1 || DMAX < 1) return 2;
    const bool free_min = DMIN > 3, free_max = DMAX > 3;
    if (free_min) DMIN = 3;
    if (free_max) DMAX = 3;
    rank_of.assign(1u << N, 0xFFFF);
    for (uint32_t v = 0; v < (1u << N); v++)
        if (__builtin_popcount(v) == T || __builtin_popcount(v) == T2) {
            rank_of[v] = layer.size();
            layer.push_back(v);
        }
    M = layer.size();
    W = (M + 63) / 64;
    auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    printf("selgpath2 N=%d T1=%d T2=%d layer=%d vectors, bound=%d, limits min %s max %s, threads=%d\n", N, T, T2, M, bound,
           free_min ? "none" : argv[5], free_max ? "none" : argv[6], omp_get_max_threads());

    std::vector<Image> level(1);
    level[0].vecs = layer;
    level[0].finish();
    for (int b = 0; b < 16; b++) level[0].orig[b] = b;
    for (int b = 0; b < 16; b++) level[0].desc[b] = b < N ? (free_min ? 0 : 1u) | (free_max ? 0 : 1u << 16) : 0;
    uint64_t kept_total = 1;
    for (int depth = 0;; depth++) {
        if (level.empty()) {
            printf("NONE: no network on %d lines for weights %d and %d with at most %d comparators satisfies the path limits (%.1fs)\n", N, T, T2, bound, secs());
            return 0;
        }
        // Generate: every comparator that sees both (1,0) and (0,1).
        std::atomic<bool> found{false};
        std::vector<uint8_t> winner;  // comparator sequence of one complete network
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
                        // i holds the 1 that moves to j: j is the max line, i the min line.
                        const uint32_t mins = (par.desc[i] & 0xFFFF) + (par.desc[j] & 0xFFFF);
                        const uint32_t maxs = (par.desc[i] >> 16) + (par.desc[j] >> 16);
                        if (mins >> (4 * DMIN) || maxs >> (4 * DMAX)) continue;  // a token would exceed its limit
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
                        if (c.vecs.size() == (T == T2 ? 1u : 2u)) {  // one vector per weight class (T1 = T2: one class)
#pragma omp critical
                            if (!found) {
                                found = true;
                            }
                            continue;
                        }
                        if (depth + 1 + (32 - __builtin_clz((uint32_t)c.vecs.size() - 1)) - 1 > bound) continue;  // each class at most halves
                        memcpy(c.desc, par.desc, sizeof c.desc);
                        memcpy(c.orig, par.orig, sizeof c.orig);
                        c.par = p;
                        c.oa = par.orig[i];
                        c.ob = par.orig[j];
                        c.desc[i] = mins << 4;
                        c.desc[j] = (maxs << 4) << 16;
                        {   // dead end: a line still carrying both values within a weight class must meet another comparator
                            int cnt[2][16] = {{0}}, tot[2] = {0, 0}, mixed = 0;
                            bool dead = false;
                            for (uint16_t v : c.vecs) {
                                const int cls = __builtin_popcount(v) == T ? 0 : 1;
                                tot[cls]++;
                                for (uint32_t o = v; o; o &= o - 1) cnt[cls][__builtin_ctz(o)]++;
                            }
                            for (int b = 0; b < N && !dead; b++)
                                if ((cnt[0][b] && cnt[0][b] != tot[0]) || (cnt[1][b] && cnt[1][b] != tot[1])) {
                                    mixed++;
                                    dead = ((c.desc[b] >> (4 * DMIN)) & 0xF) || ((c.desc[b] >> (16 + 4 * DMAX)) & 0xF);
                                }
                            if (dead || depth + 1 + (mixed + 1) / 2 > bound) continue;
                        }
                        relabel(c.vecs, c.desc, c.orig);
                        c.finish();
                        mine.push_back(std::move(c));
                    }
            }
        }
        if (found) {
            // Standard form: whenever the max would go to the lower line, swap the two labels from here on.
            int lab[16];
            for (int b = 0; b < N; b++) lab[b] = b;
            printf("NETWORK:");
            for (size_t k = 0; k < winner.size(); k += 2) {
                int a = lab[winner[k]], b = lab[winner[k + 1]];  // min stays on a, max goes to b
                if (a > b) {
                    std::swap(lab[winner[k]], lab[winner[k + 1]]);
                    std::swap(a, b);
                }
                printf(" %d:%d", a, b);
            }
            printf("\n");
            printf("FOUND: a selector with %d comparators satisfies the path limits (images kept %llu, %.1fs)\n", depth + 1, (unsigned long long)kept_total, secs());
            return 0;
        }
        // Merge and drop exact duplicates (equal relabelled images).
        struct CRec { uint32_t par; uint8_t a, b; uint8_t orig[16]; uint32_t rep; };
        std::vector<CRec> recs;      // one per generated child
        uint32_t nrep = 0;           // index of the child's representative among the distinct images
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
            for (size_t q = 0; q < cand.size(); q++) {
                if (q && cand[q].vecs != cand[q - 1].vecs) nrep++;
                CRec r;
                r.par = cand[q].par;
                r.a = cand[q].oa;
                r.b = cand[q].ob;
                memcpy(r.orig, cand[q].orig, 16);
                r.rep = nrep;
                recs.push_back(r);
            }
            cand.erase(std::unique(cand.begin(), cand.end(), [](const Image& x, const Image& y) { return x.vecs == y.vecs; }),
                       cand.end());
            (void)seen_hash;
            (void)by_hash_bucket;
        }
        const size_t distinct = cand.size();
        std::vector<uint32_t> res_k(distinct);                 // kept image covering each distinct image
        std::vector<std::array<uint8_t, 16>> res_pi(distinct);  // kept line l -> line res_pi[l] of the distinct image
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
                        res_k[k] = tl_who;
                        for (int l = 0; l < N; l++) res_pi[k][l] = tl_pi[l];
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
            std::vector<size_t> dup_of(surv.size(), 0);
#pragma omp parallel for schedule(dynamic, 1)
            for (size_t bk = 0; bk < starts.size() - 1; bk++)
                for (size_t q = starts[bk]; q < starts[bk + 1]; q++)
                    for (size_t r = starts[bk]; r < q; r++)
                        if (!dup[r] && subsumes(cand[surv[r]], cand[surv[q]])) {
                            dup[q] = 1;
                            dup_of[q] = r;
                            for (int l = 0; l < N; l++) res_pi[surv[q]][l] = tl_pi[l];
                            break;
                        }
            for (size_t q = 0; q < surv.size(); q++)
                if (!dup[q]) {
                    res_k[surv[q]] = kept.size();
                    for (int l = 0; l < N; l++) res_pi[surv[q]][l] = l;
                    kept.push_back(cand[surv[q]]);
                }
            for (size_t q = 0; q < surv.size(); q++)
                if (dup[q]) res_k[surv[q]] = res_k[surv[dup_of[q]]];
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
        {   // certificate of this level
            char name[64];
            snprintf(name, sizeof name, "/level_%02d.bin", depth + 1);
            FILE* f = fopen((cert_dir + name).c_str(), "wb");
            if (!f) { fprintf(stderr, "cannot write certificate\n"); return 2; }
            uint64_t header[3] = {(uint64_t)(depth + 1), kept.size(), recs.size()};
            fwrite(header, 8, 3, f);
            for (const Image& im : kept) {
                fwrite(&im.par, 4, 1, f);
                fwrite(&im.oa, 1, 1, f);
                fwrite(&im.ob, 1, 1, f);
            }
            for (const CRec& r : recs) {
                const uint32_t k = res_k[r.rep];
                uint8_t pi[16] = {0};  // original line of the kept image -> original line of the child
                for (int l = 0; l < N; l++) pi[kept[k].orig[l]] = r.orig[res_pi[r.rep][l]];
                fwrite(&r.par, 4, 1, f);
                fwrite(&r.a, 1, 1, f);
                fwrite(&r.b, 1, 1, f);
                fwrite(&k, 4, 1, f);
                fwrite(pi, 1, 16, f);
            }
            fclose(f);
        }
        printf("depth %d: %zu distinct, %zu kept after pruning (total kept %llu, %.1fs) searches %.3g, "
               "nodes/search %.1f, cut off %.3g\n", depth + 1, distinct, kept.size(), (unsigned long long)kept_total,
               secs(), (double)st_dfs, st_dfs ? (double)st_nodes / st_dfs : 0.0, (double)st_cut);
        st_pairs = st_dfs = st_nodes = st_cut = 0;
        fflush(stdout);
        level.swap(kept);
    }
}
