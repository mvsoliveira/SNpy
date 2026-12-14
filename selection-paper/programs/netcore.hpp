// Core types and exact 0-1-principle verification for comparator networks.
//
// A comparator (i,j), i<j, puts min on wire i and max on wire j. A network on
// n wires sorts iff it sorts all 2^n 0-1 inputs (output wire k <= wire k+1).
// Inputs are bit-sliced: one bit lane per test input, one machine word (64
// lanes) or zmm register (512 lanes) per wire.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <numeric>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <immintrin.h>
#include <omp.h>

struct Comparator {
    uint8_t lo, hi;
    bool operator==(const Comparator& o) const { return lo == o.lo && hi == o.hi; }
};

struct Network {
    int n = 0;
    std::vector<Comparator> cs;
};

constexpr int MAX_WIRES = 64;

// File format: comparators "i:j" separated by whitespace; line breaks are not
// significant. n is max wire + 1 unless given.
inline bool read_network(const std::string& path, Network& net, int n_override = 0) {
    std::ifstream f(path);
    if (!f) return false;
    net.cs.clear();
    int maxw = -1;
    std::string tok;
    while (f >> tok) {
        int a, b;
        if (sscanf(tok.c_str(), "%d:%d", &a, &b) != 2 || a < 0 || b < 0 || a == b ||
            a >= MAX_WIRES || b >= MAX_WIRES)
            return false;
        if (a > b) std::swap(a, b);
        net.cs.push_back({(uint8_t)a, (uint8_t)b});
        if (b > maxw) maxw = b;
    }
    net.n = n_override ? n_override : maxw + 1;
    return maxw < net.n;
}

// As-soon-as-possible layering; returns the layer index of each comparator.
inline std::vector<int> layer_of(const Network& net, int* depth = nullptr) {
    std::vector<int> free_at(net.n, 0), out(net.cs.size());
    int d = 0;
    for (size_t k = 0; k < net.cs.size(); k++) {
        int l = std::max(free_at[net.cs[k].lo], free_at[net.cs[k].hi]);
        out[k] = l;
        free_at[net.cs[k].lo] = free_at[net.cs[k].hi] = l + 1;
        if (l + 1 > d) d = l + 1;
    }
    if (depth) *depth = d;
    return out;
}

inline int depth_of(const Network& net) {
    int d;
    layer_of(net, &d);
    return d;
}

inline void write_network(FILE* f, const Network& net) {
    int d;
    std::vector<int> l = layer_of(net, &d);
    for (int layer = 0; layer < d; layer++) {
        bool first = true;
        for (size_t k = 0; k < net.cs.size(); k++)
            if (l[k] == layer) {
                fprintf(f, "%s%d:%d", first ? "" : " ", net.cs[k].lo, net.cs[k].hi);
                first = false;
            }
        fputc('\n', f);
    }
}

// What a network is required to do. All three properties are monotone, so the
// 0-1 principle applies, and each can be judged from the outputs alone because
// comparators preserve the number of ones.
//   SORT    outputs ascending.
//   SELECT  the t smallest inputs end up on wires 0..t-1, in any order
//           (unordered selection, Knuth's U_t(n); t = n/2 is a halver).
//   MEDIAN  odd n: wire (n-1)/2 carries the median. Even n: wires n/2-1 and n/2
//           carry the two middle values, in either order.
struct Task {
    enum Kind { SORT, SELECT, MEDIAN } kind = SORT;
    int t = 0;
};

inline bool parse_task(const std::string& s, Task& task) {
    if (s == "sort") task = {Task::SORT, 0};
    else if (s == "median") task = {Task::MEDIAN, 0};
    else if (s.rfind("select:", 0) == 0 && atoi(s.c_str() + 7) > 0) task = {Task::SELECT, atoi(s.c_str() + 7)};
    else return false;
    return true;
}

// Lanes where "number of ones among the n wires >= threshold".
__attribute__((target("avx512f"))) inline __m512i ones_at_least(const __m512i* w, int n, int threshold) {
    __m512i plane[7];
    for (auto& p : plane) p = _mm512_setzero_si512();
    for (int k = 0; k < n; k++) {
        __m512i carry = w[k];
        for (int j = 0; j < 7; j++) {
            __m512i t = _mm512_and_si512(plane[j], carry);
            plane[j] = _mm512_xor_si512(plane[j], carry);
            carry = t;
        }
    }
    __m512i gt = _mm512_setzero_si512(), eq = _mm512_set1_epi64(-1);
    for (int j = 6; j >= 0; j--) {
        if ((threshold >> j) & 1) {
            eq = _mm512_and_si512(eq, plane[j]);
        } else {
            gt = _mm512_or_si512(gt, _mm512_and_si512(eq, plane[j]));
            eq = _mm512_andnot_si512(plane[j], eq);
        }
    }
    return _mm512_or_si512(gt, eq);
}

// Lanes whose outputs w[0..n-1] violate the task.
__attribute__((target("avx512f"))) inline __m512i violations(const __m512i* w, int n, const Task& task) {
    __m512i viol = _mm512_setzero_si512();
    if (task.kind == Task::SORT) {
        for (int k = 0; k + 1 < n; k++) viol = _mm512_or_si512(viol, _mm512_andnot_si512(w[k + 1], w[k]));
    } else if (task.kind == Task::SELECT) {  // a one among wires < t together with a zero among wires >= t
        __m512i any_low = _mm512_setzero_si512(), all_high = _mm512_set1_epi64(-1);
        for (int k = 0; k < task.t; k++) any_low = _mm512_or_si512(any_low, w[k]);
        for (int k = task.t; k < n; k++) all_high = _mm512_and_si512(all_high, w[k]);
        viol = _mm512_andnot_si512(all_high, any_low);
    } else if (n % 2) {  // the median is 1 iff at least (n+1)/2 inputs are 1
        viol = _mm512_xor_si512(w[(n - 1) / 2], ones_at_least(w, n, (n + 1) / 2));
    } else {  // lower middle value is 1 iff ones >= n/2+1, upper middle iff ones >= n/2
        __m512i lower = ones_at_least(w, n, n / 2 + 1), upper = ones_at_least(w, n, n / 2);
        __m512i a = w[n / 2 - 1], b = w[n / 2];
        viol = _mm512_or_si512(_mm512_xor_si512(_mm512_and_si512(a, b), lower),
                               _mm512_xor_si512(_mm512_or_si512(a, b), upper));
    }
    return viol;
}

// Number of 0-1 inputs (out of 2^n) the network fails to sort. Scalar
// reference path: 64 lanes per word. Wires 0..5 carry fixed lane patterns,
// wires 6.. are constant per block and follow the block index.
inline uint64_t count_unsorted_scalar(const Network& net) {
    static const uint64_t pat[6] = {0xAAAAAAAAAAAAAAAAull, 0xCCCCCCCCCCCCCCCCull, 0xF0F0F0F0F0F0F0F0ull,
                                    0xFF00FF00FF00FF00ull, 0xFFFF0000FFFF0000ull, 0xFFFFFFFF00000000ull};
    const int n = net.n;
    const uint64_t nblocks = n > 6 ? 1ull << (n - 6) : 1;
    const uint64_t valid = n >= 6 ? ~0ull : (1ull << (1 << n)) - 1;
    const Comparator* cs = net.cs.data();
    const size_t m = net.cs.size();
    uint64_t bad = 0;
#pragma omp parallel for schedule(dynamic, 4096) reduction(+ : bad)
    for (uint64_t b = 0; b < nblocks; b++) {
        uint64_t w[MAX_WIRES];
        for (int k = 0; k < n; k++) w[k] = k < 6 ? pat[k] : ((b >> (k - 6)) & 1 ? ~0ull : 0);
        for (size_t c = 0; c < m; c++) {
            uint64_t x = w[cs[c].lo], y = w[cs[c].hi];
            w[cs[c].lo] = x & y;
            w[cs[c].hi] = x | y;
        }
        uint64_t viol = 0;
        for (int k = 0; k + 1 < n; k++) viol |= w[k] & ~w[k + 1];
        bad += __builtin_popcountll(viol & valid);
    }
    return bad;
}

// Same count, 512 lanes per zmm register: wires 0..8 carry lane patterns.
__attribute__((target("avx512f,avx512vpopcntdq"))) inline uint64_t count_unsorted_avx512(const Network& net,
                                                                                            const Task& task = Task()) {
    const int n = net.n;
    alignas(64) uint64_t patw[9][8], validw[8];
    for (int k = 0; k < 9; k++)
        for (int w = 0; w < 8; w++) {
            uint64_t v = 0;
            for (int t = 0; t < 64; t++) v |= (uint64_t)(((w * 64 + t) >> k) & 1) << t;
            patw[k][w] = v;
        }
    for (int w = 0; w < 8; w++) {
        uint64_t v = 0;
        for (int t = 0; t < 64; t++) v |= (uint64_t)(n >= 9 || (w * 64 + t) < (1 << n)) << t;
        validw[w] = v;
    }
    const uint64_t nblocks = n > 9 ? 1ull << (n - 9) : 1;
    const __m512i valid = _mm512_load_si512(validw);
    const Comparator* cs = net.cs.data();
    const size_t m = net.cs.size();
    uint64_t bad = 0;
#pragma omp parallel for schedule(dynamic, 1024) reduction(+ : bad)
    for (uint64_t b = 0; b < nblocks; b++) {
        __m512i w[MAX_WIRES];
        for (int k = 0; k < n; k++)
            w[k] = k < 9 ? _mm512_load_si512(patw[k]) : _mm512_set1_epi64((b >> (k - 9)) & 1 ? -1 : 0);
        for (size_t c = 0; c < m; c++) {
            __m512i x = w[cs[c].lo], y = w[cs[c].hi];
            w[cs[c].lo] = _mm512_and_si512(x, y);
            w[cs[c].hi] = _mm512_or_si512(x, y);
        }
        __m512i viol = _mm512_and_si512(violations(w, n, task), valid);
        bad += _mm512_reduce_add_epi64(_mm512_popcnt_epi64(viol));
    }
    return bad;
}

// ---------------------------------------------------------------------------
// Reduced verification for larger n.
//
// Comparators are pulled into a prefix as long as the wire groups they connect
// stay within max_group wires; a comparator that would exceed it stays in the
// rest and blocks its wires for later ones, so prefix-then-rest computes the
// same function as the original order. The prefix acts on each group
// independently, so its image over all 2^n inputs is exactly the product of
// the per-group images, and the network sorts iff the rest sorts every vector
// of that product.
struct PrefixSplit {
    std::vector<Comparator> prefix, rest;
    std::vector<std::vector<int>> groups;       // wires of each group, ascending
    std::vector<std::vector<uint32_t>> images;  // distinct prefix outputs per group, bit k = groups[g][k]
    long double vectors = 1;                    // size of the product
};

inline PrefixSplit split_prefix(const Network& net, int max_group) {
    const int n = net.n;
    PrefixSplit sp;
    std::vector<int> parent(n), size(n, 1);
    std::iota(parent.begin(), parent.end(), 0);
    std::vector<char> blocked(n, 0);
    auto find = [&](int x) {
        while (parent[x] != x) x = parent[x] = parent[parent[x]];
        return x;
    };
    for (Comparator c : net.cs) {
        if (!blocked[c.lo] && !blocked[c.hi]) {
            int a = find(c.lo), b = find(c.hi);
            if (a == b || size[a] + size[b] <= max_group) {
                if (a != b) {
                    parent[b] = a;
                    size[a] += size[b];
                }
                sp.prefix.push_back(c);
                continue;
            }
        }
        blocked[c.lo] = blocked[c.hi] = 1;
        sp.rest.push_back(c);
    }
    std::vector<int> group_of(n, -1), local(n);
    for (int w = 0; w < n; w++) {
        int r = find(w);
        if (group_of[r] < 0) {
            group_of[r] = sp.groups.size();
            sp.groups.emplace_back();
        }
        group_of[w] = group_of[r];
        local[w] = sp.groups[group_of[w]].size();
        sp.groups[group_of[w]].push_back(w);
    }
    for (size_t g = 0; g < sp.groups.size(); g++) {
        const int k = sp.groups[g].size();
        std::vector<Comparator> cs;
        for (Comparator c : sp.prefix)
            if (group_of[c.lo] == (int)g) cs.push_back({(uint8_t)local[c.lo], (uint8_t)local[c.hi]});
        std::vector<uint64_t> seen(((1ull << k) + 63) / 64, 0);
        std::vector<uint32_t> img;
        for (uint32_t x = 0; x < (1u << k); x++) {
            uint32_t v = x;
            for (Comparator c : cs)
                if (((v >> c.lo) & 1) && !((v >> c.hi) & 1)) v ^= (1u << c.lo) | (1u << c.hi);
            if (seen[v >> 6] & (1ull << (v & 63))) continue;
            seen[v >> 6] |= 1ull << (v & 63);
            img.push_back(v);
        }
        sp.vectors *= img.size();
        sp.images.push_back(std::move(img));
    }
    return sp;
}

// Split with the smallest product over a few group-size limits.
inline PrefixSplit best_split(const Network& net, int max_group = 0) {
    if (max_group) return split_prefix(net, max_group);
    PrefixSplit best = split_prefix(net, 2);
    for (int k : {4, 8, 12, 16, 20}) {
        PrefixSplit sp = split_prefix(net, k);
        if (sp.vectors < best.vectors) best = std::move(sp);
    }
    return best;
}

// Number of vectors in the prefix image on which the rest violates the task;
// zero iff the network satisfies it. Not comparable to the brute-force count (many inputs
// share one prefix output).
__attribute__((target("avx512f,avx512vpopcntdq"))) inline uint64_t count_unsorted_reduced(const Network& net,
                                                                                             const PrefixSplit& sp,
                                                                                             const Task& task = Task()) {
    const int n = net.n;
    // Low groups are materialised as a bit-sliced table; high groups are
    // enumerated by an outer counter and are constant across a table pass.
    std::vector<int> order(sp.groups.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return sp.images[a].size() < sp.images[b].size(); });
    std::vector<int> low, high;
    uint64_t table_size = 1, outer = 1;
    for (int g : order) {
        if (high.empty() && table_size * sp.images[g].size() <= (1u << 18)) {
            table_size *= sp.images[g].size();
            low.push_back(g);
        } else {
            outer *= sp.images[g].size();
            high.push_back(g);
        }
    }
    const uint64_t blocks = (table_size + 511) / 512;
    std::vector<char> in_table(n, 0);
    uint64_t* table = (uint64_t*)aligned_alloc(64, (size_t)n * blocks * 64);
    memset(table, 0, (size_t)n * blocks * 64);
    for (uint64_t lane = 0; lane < blocks * 512; lane++) {
        uint64_t t = lane < table_size ? lane : 0;  // padding repeats vector 0, masked out of the count
        for (int g : low) {
            uint32_t v = sp.images[g][t % sp.images[g].size()];
            t /= sp.images[g].size();
            for (size_t k = 0; k < sp.groups[g].size(); k++) {
                in_table[sp.groups[g][k]] = 1;
                if ((v >> k) & 1) table[((size_t)sp.groups[g][k] * blocks + lane / 512) * 8 + (lane % 512) / 64] |= 1ull << (lane % 64);
            }
        }
    }
    alignas(64) uint64_t last_valid[8];
    for (int w = 0; w < 8; w++) {
        uint64_t v = 0;
        for (int t = 0; t < 64; t++) v |= (uint64_t)((blocks - 1) * 512 + w * 64 + t < table_size) << t;
        last_valid[w] = v;
    }
    const Comparator* cs = sp.rest.data();
    const size_t m = sp.rest.size();
    uint64_t bad = 0;
#pragma omp parallel for schedule(dynamic, 1) reduction(+ : bad)
    for (uint64_t o = 0; o < outer; o++) {
        __m512i fixed[MAX_WIRES], w[MAX_WIRES];
        uint64_t t = o;
        for (int g : high) {
            uint32_t v = sp.images[g][t % sp.images[g].size()];
            t /= sp.images[g].size();
            for (size_t k = 0; k < sp.groups[g].size(); k++)
                fixed[sp.groups[g][k]] = _mm512_set1_epi64((v >> k) & 1 ? -1 : 0);
        }
        for (uint64_t b = 0; b < blocks; b++) {
            for (int k = 0; k < n; k++)
                w[k] = in_table[k] ? _mm512_load_si512(table + ((size_t)k * blocks + b) * 8) : fixed[k];
            for (size_t c = 0; c < m; c++) {
                __m512i x = w[cs[c].lo], y = w[cs[c].hi];
                w[cs[c].lo] = _mm512_and_si512(x, y);
                w[cs[c].hi] = _mm512_or_si512(x, y);
            }
            __m512i viol = violations(w, n, task);
            if (b == blocks - 1) viol = _mm512_and_si512(viol, _mm512_load_si512(last_valid));
            bad += _mm512_reduce_add_epi64(_mm512_popcnt_epi64(viol));
        }
    }
    free(table);
    return bad;
}

inline bool have_avx512() {
    return __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512vpopcntdq");
}

inline uint64_t count_unsorted(const Network& net) {
    return have_avx512() ? count_unsorted_avx512(net) : count_unsorted_scalar(net);
}
