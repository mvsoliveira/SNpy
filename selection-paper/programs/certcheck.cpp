// certcheck: checks a certificate written by selgpath2c for the statement
//
//   "no comparator network on N lines with at most BOUND comparators maps all
//    0-1 inputs with T1 ones to one vector and all inputs with T2 ones to one
//    vector, given that every minimum path has at most DMIN and every maximum
//    path at most DMAX comparators (a limit of 4 or more means no limit)".
//
// usage: certcheck N T1 T2 BOUND DMIN DMAX CERT_DIR [THREADS]
//
// Written separately from the search programs and sharing no code with them.
// It contains no search: it replays the levels and checks each claim.
//
// What is checked, level by level (level 0 is the single image of all inputs of
// weight T1 or T2, every line holding one fresh minimum and one fresh maximum
// token):
//  1. Every kept image of level d+1 is obtained from a kept image of level d by
//     one comparator that is allowed by the tokens. Images and tokens are
//     recomputed here; the certificate only names parent and comparator.
//  2. For every kept image P of level d and every pair of lines {a,b}, the
//     comparator on a,b is in exactly one of these situations:
//       - it merges nothing (no input of the image has (1,0) on (a,b), or none
//         has (0,1)): it is a no-op or a relabelling and cannot be part of a
//         minimum-size network;
//       - a token would exceed its limit;
//       - the child cannot be completed within BOUND: depth + ceil(lg) of the
//         larger weight class, or half the number of unsettled lines, is too much;
//       - the child is a dead end: a line that is not constant within a weight
//         class holds a token that has reached its limit;
//       - the child is complete (one vector per weight; T1 = T2 is allowed and means
//         a one-sided selector): then the statement is FALSE;
//       - otherwise the certificate must give a kept image K of level d+1 and a
//         permutation pi of the lines with pi(K) a subset of the child (for one
//         of the two directions of the comparator; the other is its mirror image).
//  3. The last level has no kept image.
// Why this proves the statement: see the header of selgpath2.cpp (a minimum
// network meets the limits; replacing a prefix by a prefix whose image maps
// into it by a permutation keeps the size, and the relabelled rest still works).
//
// Tokens here: for each line the largest number of comparators met by a minimum
// token on it (-1: none) and the same for maximum tokens. A comparator with min
// output x and max output y moves all minimum tokens to x and all maximum tokens
// to y and adds one to each.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include <omp.h>

static int N, T1, T2, BOUND, DMIN, DMAX;
static bool LIM_MIN, LIM_MAX;

struct Img {
    std::vector<uint16_t> v;  // the image, sorted
    int8_t mn[16], mx[16];    // token counts per line, -1 = none
};

static int ceil_lg(int x) {  // least k with 2^k >= x
    int k = 0;
    while ((1 << k) < x) k++;
    return k;
}

// Child of P by the comparator that moves a 1 from line a to line b (a = min output, b = max output).
// Returns: 0 merges nothing, 1 token limit, 2 cannot finish in time, 3 dead end, 4 complete, 5 must be covered.
static int make_child(const Img& P, int a, int b, int depth, Img& C) {
    bool has10 = false, has01 = false;
    for (uint16_t x : P.v) {
        const int xa = (x >> a) & 1, xb = (x >> b) & 1;
        if (xa && !xb) has10 = true;
        if (!xa && xb) has01 = true;
    }
    if (!has10 || !has01) return 0;
    const int nmin = std::max(P.mn[a], P.mn[b]), nmax = std::max(P.mx[a], P.mx[b]);
    if (LIM_MIN && nmin >= 0 && nmin + 1 > DMIN) return 1;
    if (LIM_MAX && nmax >= 0 && nmax + 1 > DMAX) return 1;
    C.v.clear();
    for (uint16_t x : P.v) {
        if (((x >> a) & 1) && !((x >> b) & 1)) x ^= (1u << a) | (1u << b);
        C.v.push_back(x);
    }
    std::sort(C.v.begin(), C.v.end());
    C.v.erase(std::unique(C.v.begin(), C.v.end()), C.v.end());
    memcpy(C.mn, P.mn, 16);
    memcpy(C.mx, P.mx, 16);
    C.mn[a] = nmin >= 0 ? nmin + 1 : -1;
    C.mn[b] = -1;
    C.mx[b] = nmax >= 0 ? nmax + 1 : -1;
    C.mx[a] = -1;
    int cnt[2] = {0, 0}, ones[2][16];
    memset(ones, 0, sizeof ones);
    for (uint16_t x : C.v) {
        const int cls = __builtin_popcount(x) == T1 ? 0 : 1;
        cnt[cls]++;
        for (int l = 0; l < N; l++) ones[cls][l] += (x >> l) & 1;
    }
    if (cnt[0] == 1 && (T1 == T2 || cnt[1] == 1)) return 4;  // T1 = T2: a single weight class
    // Each comparator at most halves a weight class, and settles at most two lines.
    if (depth + 1 + std::max(ceil_lg(cnt[0]), ceil_lg(cnt[1])) > BOUND) return 2;
    int unsettled = 0;
    bool dead = false;
    for (int l = 0; l < N; l++) {
        const bool mixed = (ones[0][l] != 0 && ones[0][l] != cnt[0]) || (ones[1][l] != 0 && ones[1][l] != cnt[1]);
        if (!mixed) continue;
        unsettled++;
        if ((LIM_MIN && C.mn[l] >= DMIN) || (LIM_MAX && C.mx[l] >= DMAX)) dead = true;
    }
    if (depth + 1 + (unsettled + 1) / 2 > BOUND) return 2;
    if (dead) return 3;
    return 5;
}

int main(int argc, char** argv) {
    if (argc < 8) {
        fprintf(stderr, "usage: certcheck N T1 T2 BOUND DMIN DMAX CERT_DIR [THREADS]\n");
        return 2;
    }
    N = atoi(argv[1]); T1 = atoi(argv[2]); T2 = atoi(argv[3]); BOUND = atoi(argv[4]);
    DMIN = atoi(argv[5]); DMAX = atoi(argv[6]);
    const std::string dir = argv[7];
    if (argc > 8) omp_set_num_threads(atoi(argv[8]));
    LIM_MIN = DMIN <= 3;
    LIM_MAX = DMAX <= 3;
    if (N < 2 || N > 16 || T1 < 1 || T2 < T1 || T2 >= N) return 2;

    std::vector<Img> level(1);
    for (uint32_t x = 0; x < (1u << N); x++)
        if (__builtin_popcount(x) == T1 || __builtin_popcount(x) == T2) level[0].v.push_back(x);
    for (int l = 0; l < 16; l++) {
        level[0].mn[l] = l < N && LIM_MIN ? 0 : -1;
        level[0].mx[l] = l < N && LIM_MAX ? 0 : -1;
    }
    unsigned long long total_children = 0, total_cover = 0;
    for (int depth = 0;; depth++) {
        if (level.empty()) {
            printf("VERIFIED: no network on %d lines for weights %d and %d with at most %d comparators under limits (%d,%d); "
                   "%d levels, %llu comparator cases checked, %llu covered by a permutation witness\n",
                   N, T1, T2, BOUND, DMIN, DMAX, depth, total_children, total_cover);
            return 0;
        }
        char name[64];
        snprintf(name, sizeof name, "/level_%02d.bin", depth + 1);
        FILE* f = fopen((dir + name).c_str(), "rb");
        if (!f) {
            printf("FAILED: missing certificate file for level %d\n", depth + 1);
            return 1;
        }
        uint64_t header[3];
        if (fread(header, 8, 3, f) != 3 || (int)header[0] != depth + 1) {
            printf("FAILED: bad header at level %d\n", depth + 1);
            return 1;
        }
        const size_t nkept = header[1], nrec = header[2];
        struct KO { uint32_t par; uint8_t a, b; };
        std::vector<KO> ko(nkept);
        for (auto& k : ko)
            if (fread(&k.par, 4, 1, f) != 1 || fread(&k.a, 1, 1, f) != 1 || fread(&k.b, 1, 1, f) != 1) {
                printf("FAILED: truncated certificate file for level %d\n", depth + 1);
                return 1;
            }
        struct Rec { uint32_t k; uint8_t pi[16]; };
        std::unordered_map<uint64_t, Rec> recs;  // key: parent, a, b (direction as written)
        recs.reserve(nrec * 2);
        for (size_t q = 0; q < nrec; q++) {
            uint32_t par;
            uint8_t a, b;
            Rec r;
            if (fread(&par, 4, 1, f) != 1 || fread(&a, 1, 1, f) != 1 || fread(&b, 1, 1, f) != 1 || fread(&r.k, 4, 1, f) != 1 ||
                fread(r.pi, 1, 16, f) != 16) {
                printf("FAILED: truncated certificate file for level %d\n", depth + 1);
                return 1;
            }
            recs[((uint64_t)par << 16) | ((uint64_t)a << 8) | b] = r;
        }
        fclose(f);
        // 1. Rebuild the kept images of the next level.
        std::vector<Img> next(nkept);
        std::atomic<long> bad{0};
#pragma omp parallel for schedule(dynamic, 256)
        for (size_t k = 0; k < nkept; k++) {
            if (ko[k].par >= level.size() || ko[k].a >= N || ko[k].b >= N || ko[k].a == ko[k].b) {
                bad++;
                continue;
            }
            {
                const int kind = make_child(level[ko[k].par], ko[k].a, ko[k].b, depth, next[k]);
                if (kind != 5 && kind != 2 && kind != 3) bad++;  // any real child with legal tokens will do
            }
        }
        if (bad) {
            printf("FAILED: level %d has %ld kept images that are not admissible children\n", depth + 1, (long)bad);
            return 1;
        }
        // 2. Every comparator on every kept image of this level.
        std::atomic<long> complete{0}, uncovered{0}, wrong{0}, cases{0}, covered{0};
#pragma omp parallel
        {
            Img C;
            std::vector<uint8_t> in_child(1u << N, 0);
#pragma omp for schedule(dynamic, 64)
            for (size_t p = 0; p < level.size(); p++)
                for (int a = 0; a < N; a++)
                    for (int b = a + 1; b < N; b++) {
                        cases++;
                        // The two directions give mirror-image children with the same verdict on rules 0-4.
                        const int kind = make_child(level[p], a, b, depth, C);
                        if (kind == 4) complete++;
                        if (kind != 5) continue;
                        int da = a, db = b;
                        auto it = recs.find(((uint64_t)p << 16) | ((uint64_t)a << 8) | b);
                        if (it == recs.end()) {
                            it = recs.find(((uint64_t)p << 16) | ((uint64_t)b << 8) | a);
                            da = b;
                            db = a;
                            if (it == recs.end()) {
                                uncovered++;
                                continue;
                            }
                            if (make_child(level[p], da, db, depth, C) != 5) {
                                wrong++;
                                continue;
                            }
                        }
                        const Rec& r = it->second;
                        bool ok = r.k < nkept;
                        uint32_t seen = 0;
                        for (int l = 0; l < N && ok; l++) {
                            if (r.pi[l] >= N) ok = false;
                            else seen |= 1u << r.pi[l];
                        }
                        ok = ok && seen == (1u << N) - 1;  // a permutation
                        if (ok) {
                            for (uint16_t x : C.v) in_child[x] = 1;
                            for (uint16_t x : next[r.k].v) {
                                uint32_t y = 0;
                                for (int l = 0; l < N; l++)
                                    if ((x >> l) & 1) y |= 1u << r.pi[l];
                                if (!in_child[y]) {
                                    ok = false;
                                    break;
                                }
                            }
                            for (uint16_t x : C.v) in_child[x] = 0;
                        }
                        if (ok) covered++;
                        else wrong++;
                    }
        }
        total_children += cases;
        total_cover += covered;
        printf("level %d -> %d: %zu images, %ld comparator cases, %ld covered by witnesses, next level %zu images\n", depth,
               depth + 1, level.size(), (long)cases, (long)covered, nkept);
        fflush(stdout);
        if (complete) {
            printf("FAILED: a complete network with %d comparators exists\n", depth + 1);
            return 1;
        }
        if (uncovered || wrong) {
            printf("FAILED: %ld cases without a certificate entry, %ld with a wrong witness\n", (long)uncovered, (long)wrong);
            return 1;
        }
        level.swap(next);
    }
}
