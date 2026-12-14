// selins: try to extend a selector on N-1 lines to one on N lines by adding one
// line and K comparators on it (the inverse of the path-deletion argument).
//
// usage: selins BASE_FILE NBASE ONES K [OUT_PREFIX]
//
// BASE_FILE holds a network on NBASE lines as "i:j" tokens (min to line i).
// The target is a network on N = NBASE+1 lines that maps every 0-1 input with
// exactly ONES ones to one fixed vector (a selector of the ONES largest).
// Two modes, each used only if the base qualifies:
//   min mode: the new line keeps the minimum at each added comparator; the
//             base must be a selector for ONES ones on NBASE lines;
//   max mode: the new line keeps the maximum; the base must be a selector for
//             ONES-1 ones.
// Every placement of K comparators (positions in the sequence, partner lines)
// is tried. Up to relabelling of lines this covers every network from which
// deleting the minimum (maximum) path of one input leaves the base.
// Networks found are written in standard form; check them with bin/verify.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <string>
#include <vector>

#include <omp.h>

static int N;
struct Cmp { int a, b; };  // min to a, max to b

static bool selects(const std::vector<Cmp>& net, int n, int ones) {
    std::vector<uint32_t> layer;
    for (uint32_t v = 0; v < (1u << n); v++)
        if (__builtin_popcount(v) == ones) layer.push_back(v);
    uint32_t first = 0;
    bool have = false;
    for (uint32_t v : layer) {
        for (const Cmp& c : net) {
            const uint32_t x = (v >> c.a) & 1, y = (v >> c.b) & 1;
            if (x && !y) v ^= (1u << c.a) | (1u << c.b);
        }
        if (!have) first = v, have = true;
        else if (v != first) return false;
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: selins BASE_FILE NBASE ONES K [OUT_PREFIX]\n");
        return 2;
    }
    const int nb = atoi(argv[2]), ones = atoi(argv[3]), K = atoi(argv[4]);
    const char* prefix = argc > 5 ? argv[5] : nullptr;
    N = nb + 1;
    if (K < 1 || K > 4 || N > 20) return 2;
    std::vector<Cmp> base;
    {
        FILE* f = fopen(argv[1], "r");
        if (!f) return 2;
        int a, b;
        while (fscanf(f, " %d:%d", &a, &b) == 2) base.push_back({a, b});
        fclose(f);
    }
    const int S = base.size();
    const bool ok_min = selects(base, nb, ones), ok_max = selects(base, nb, ones - 1);
    printf("base %s: %d comparators on %d lines; min mode %s, max mode %s; target %d ones on %d lines, K=%d\n", argv[1], S,
           nb, ok_min ? "yes" : "no", ok_max ? "yes" : "no", ones, N, K);
    // Bit-sliced layer of the target: line b is a bitmap over the layer vectors.
    std::vector<uint32_t> layer;
    for (uint32_t v = 0; v < (1u << N); v++)
        if (__builtin_popcount(v) == ones) layer.push_back(v);
    const int M = layer.size(), W = (M + 63) / 64;
    std::vector<uint64_t> start(N * W, 0);
    for (int k = 0; k < M; k++)
        for (int b = 0; b < N; b++)
            if ((layer[k] >> b) & 1) start[b * W + (k >> 6)] |= 1ull << (k & 63);
    const uint64_t last_mask = (M & 63) ? (1ull << (M & 63)) - 1 : ~0ull;
    const int L = nb;  // the new line
    std::atomic<long> found{0}, tried{0};
    for (int mode = 0; mode < 2; mode++) {
        if (mode == 0 ? !ok_min : !ok_max) continue;
        // Placement: K slots s_1 <= ... <= s_K in 0..S (added before base comparator s, S = at the end),
        // each with a partner line. Encoded as one index.
        long slots = 1;
        for (int k = 0; k < K; k++) slots *= (S + 1);
        long partners = 1;
        for (int k = 0; k < K; k++) partners *= nb;
#pragma omp parallel
        {
            std::vector<uint64_t> st(N * W);
#pragma omp for schedule(dynamic, 64)
            for (long si = 0; si < slots; si++) {
                int s[4];
                long t = si;
                bool mono = true;
                for (int k = 0; k < K; k++) {
                    s[k] = t % (S + 1);
                    t /= (S + 1);
                    if (k && s[k] < s[k - 1]) mono = false;
                }
                if (!mono) continue;
                for (long pi = 0; pi < partners; pi++) {
                    int p[4];
                    long u = pi;
                    for (int k = 0; k < K; k++) {
                        p[k] = u % nb;
                        u /= nb;
                    }
                    tried++;
                    memcpy(st.data(), start.data(), N * W * 8);
                    int next = 0;
                    auto apply = [&](int lo, int hi) {  // min to lo, max to hi
                        uint64_t* x = &st[lo * W];
                        uint64_t* y = &st[hi * W];
                        for (int w = 0; w < W; w++) {
                            const uint64_t a = x[w], b = y[w];
                            x[w] = a & b;
                            y[w] = a | b;
                        }
                    };
                    for (int c = 0; c <= S; c++) {
                        while (next < K && s[next] == c) {
                            if (mode == 0) apply(L, p[next]);
                            else apply(p[next], L);
                            next++;
                        }
                        if (c < S) apply(base[c].a, base[c].b);
                    }
                    bool good = true;
                    for (int b = 0; b < N && good; b++) {
                        const uint64_t* x = &st[b * W];
                        const bool one = x[0] & 1;
                        for (int w = 0; w < W && good; w++) {
                            const uint64_t full = w == W - 1 ? last_mask : ~0ull;
                            if (x[w] != (one ? full : 0)) good = false;
                        }
                    }
                    if (!good) continue;
                    const long id = found++;
#pragma omp critical
                    {
                        std::vector<Cmp> net;
                        int nx = 0;
                        for (int c = 0; c <= S; c++) {
                            while (nx < K && s[nx] == c) {
                                net.push_back(mode == 0 ? Cmp{L, p[nx]} : Cmp{p[nx], L});
                                nx++;
                            }
                            if (c < S) net.push_back(base[c]);
                        }
                        int lab[32];
                        for (int b = 0; b < N; b++) lab[b] = b;
                        std::string line;
                        for (const Cmp& c : net) {
                            int a = lab[c.a], b = lab[c.b];
                            if (a > b) {
                                std::swap(lab[c.a], lab[c.b]);
                                std::swap(a, b);
                            }
                            line += std::to_string(a) + ":" + std::to_string(b) + " ";
                        }
                        if (id < 5) printf("FOUND (%s mode) %zu comparators: %s\n", mode == 0 ? "min" : "max", net.size(), line.c_str());
                        if (prefix && id < 50) {
                            const std::string name = std::string(prefix) + "_" + std::to_string(id) + ".txt";
                            FILE* f = fopen(name.c_str(), "w");
                            fprintf(f, "%s\n", line.c_str());
                            fclose(f);
                        }
                    }
                }
            }
        }
    }
    printf("tried %ld placements, found %ld\n", (long)tried, (long)found);
    return found ? 0 : 1;
}
