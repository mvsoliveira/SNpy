#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using std::size_t;
using std::uint8_t;
using std::uint16_t;
using std::uint32_t;
using std::uint64_t;

struct Image {
    std::vector<uint16_t> v1, v2;
    std::array<int32_t, 16> mn{};
    std::array<int32_t, 16> mx{};
};

struct Origin {
    uint32_t par;
    uint8_t a, b;
};

struct Record {
    uint32_t par;
    uint8_t a, b;
    uint32_t k;
    std::array<uint8_t, 16> pi{};
    uint64_t next = std::numeric_limits<uint64_t>::max();
};

struct Level {
    uint64_t depth = 0;
    uint64_t nkept = 0;
    std::vector<Origin> origins;
    std::vector<Record> records;
    std::vector<uint64_t> heads;
};

struct Classification {
    int kind = 0;
    Image child;
};

static uint32_t read32(const std::vector<uint8_t>& data, size_t& pos) {
    uint32_t x = uint32_t(data[pos]) |
                 (uint32_t(data[pos + 1]) << 8) |
                 (uint32_t(data[pos + 2]) << 16) |
                 (uint32_t(data[pos + 3]) << 24);
    pos += 4;
    return x;
}

static uint64_t read64(const std::vector<uint8_t>& data, size_t& pos) {
    uint64_t x = 0;
    for (unsigned i = 0; i < 8; ++i)
        x |= uint64_t(data[pos + i]) << (8 * i);
    pos += 8;
    return x;
}

static uint64_t hashKey(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static uint64_t recordKey(uint32_t par, uint8_t a, uint8_t b) {
    return (uint64_t(par) << 8) | (uint64_t(a) << 4) | uint64_t(b);
}

static bool parseSigned(const char* s, long long& value) {
    if (!s || !*s) return false;
    std::string str(s);
    size_t used = 0;
    try {
        value = std::stoll(str, &used, 10);
    } catch (...) {
        return false;
    }
    return used == str.size();
}

static bool parseUnsigned(const char* s, unsigned long long& value) {
    if (!s || !*s || *s == '-') return false;
    std::string str(s);
    size_t used = 0;
    try {
        value = std::stoull(str, &used, 10);
    } catch (...) {
        return false;
    }
    return used == str.size();
}

class Verifier {
public:
    int N, T1, T2;
    long long BOUND, DMIN, DMAX;
    bool sameClass;
    bool minActive, maxActive;
    unsigned threads;
    std::string directory;

    std::vector<Image> current, next;
    Level level;

    std::atomic<bool> failed{false};
    std::mutex errorMutex;
    std::string error;

    void fail(const std::string& message) {
        bool expected = false;
        if (failed.compare_exchange_strong(expected, true)) {
            std::lock_guard<std::mutex> lock(errorMutex);
            error = message;
        }
    }

    std::string levelPath(uint64_t depth) const {
        std::ostringstream name;
        name << directory;
        if (!directory.empty() && directory.back() != '/' && directory.back() != '\\')
            name << '/';
        name << "level_" << std::setfill('0') << std::setw(2) << depth << ".bin";
        return name.str();
    }

    void readLevel(uint64_t expectedDepth) {
        const std::string path = levelPath(expectedDepth);
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        if (!in) throw std::runtime_error("cannot open " + path);
        std::streamoff end = in.tellg();
        if (end < 0) throw std::runtime_error("cannot determine size of " + path);
        uint64_t fileSize = static_cast<uint64_t>(end);
        if (fileSize < 24) throw std::runtime_error("truncated " + path);

        in.seekg(0, std::ios::beg);
        std::array<uint8_t, 24> header{};
        in.read(reinterpret_cast<char*>(header.data()), 24);
        if (!in) throw std::runtime_error("truncated " + path);

        size_t hp = 0;
        auto header64 = [&](void) -> uint64_t {
            uint64_t x = 0;
            for (unsigned i = 0; i < 8; ++i)
                x |= uint64_t(header[hp + i]) << (8 * i);
            hp += 8;
            return x;
        };
        uint64_t depth = header64();
        uint64_t nkept = header64();
        uint64_t nrec = header64();

        if (depth != expectedDepth)
            throw std::runtime_error("wrong depth in " + path);
        if (nkept > (std::numeric_limits<uint64_t>::max() - 24) / 6)
            throw std::runtime_error("invalid sizes in " + path);
        uint64_t expected = 24 + nkept * 6;
        if (nrec > (std::numeric_limits<uint64_t>::max() - expected) / 26)
            throw std::runtime_error("invalid sizes in " + path);
        expected += nrec * 26;
        if (expected != fileSize)
            throw std::runtime_error("truncated or malformed " + path);
        if (fileSize > uint64_t(std::numeric_limits<size_t>::max()) ||
            nkept > uint64_t(std::numeric_limits<size_t>::max()) ||
            nrec > uint64_t(std::numeric_limits<size_t>::max()))
            throw std::runtime_error("file too large: " + path);

        std::vector<uint8_t> data(static_cast<size_t>(fileSize));
        in.seekg(0, std::ios::beg);
        if (!data.empty())
            in.read(reinterpret_cast<char*>(data.data()),
                    static_cast<std::streamsize>(data.size()));
        if (!in) throw std::runtime_error("cannot read " + path);

        Level lev;
        lev.depth = depth;
        lev.nkept = nkept;
        lev.origins.resize(static_cast<size_t>(nkept));
        lev.records.resize(static_cast<size_t>(nrec));

        size_t pos = 24;
        for (Origin& o : lev.origins) {
            o.par = read32(data, pos);
            o.a = data[pos++];
            o.b = data[pos++];
        }
        for (Record& r : lev.records) {
            r.par = read32(data, pos);
            r.a = data[pos++];
            r.b = data[pos++];
            r.k = read32(data, pos);
            for (unsigned i = 0; i < 16; ++i)
                r.pi[i] = data[pos++];
        }

        if (nrec != 0) {
            if (nrec > uint64_t(std::numeric_limits<size_t>::max() / 2))
                throw std::runtime_error("too many records in " + path);
            size_t wanted = static_cast<size_t>(nrec) * 2;
            size_t tableSize = 1;
            while (tableSize < wanted) {
                if (tableSize > std::numeric_limits<size_t>::max() / 2)
                    throw std::runtime_error("too many records in " + path);
                tableSize <<= 1;
            }
            lev.heads.assign(tableSize, std::numeric_limits<uint64_t>::max());
            const size_t mask = tableSize - 1;
            for (size_t i = 0; i < lev.records.size(); ++i) {
                uint64_t key = recordKey(lev.records[i].par,
                                         lev.records[i].a, lev.records[i].b);
                size_t h = static_cast<size_t>(hashKey(key)) & mask;
                lev.records[i].next = lev.heads[h];
                lev.heads[h] = static_cast<uint64_t>(i);
            }
        }
        level = std::move(lev);
    }

    uint64_t firstRecord(uint32_t par, uint8_t a, uint8_t b) const {
        if (level.heads.empty()) return std::numeric_limits<uint64_t>::max();
        size_t mask = level.heads.size() - 1;
        size_t h = static_cast<size_t>(hashKey(recordKey(par, a, b))) & mask;
        return level.heads[h];
    }

    static void applyComparator(const std::vector<uint16_t>& src,
                                std::vector<uint16_t>& dst,
                                unsigned a, unsigned b) {
        dst.clear();
        dst.reserve(src.size());
        const uint16_t ba = uint16_t(1u << a);
        const uint16_t bb = uint16_t(1u << b);
        for (uint16_t x : src) {
            if ((x & ba) && !(x & bb))
                x = uint16_t((x & ~ba) | bb);
            dst.push_back(x);
        }
        std::sort(dst.begin(), dst.end());
        dst.erase(std::unique(dst.begin(), dst.end()), dst.end());
    }

    static unsigned ceilLog2(uint64_t x) {
        if (x <= 1) return 0;
        uint64_t v = x - 1;
        unsigned result = 0;
        while (v) {
            ++result;
            v >>= 1;
        }
        return result;
    }

    bool exceedsBound(uint64_t d, uint64_t extra) const {
        if (BOUND < 0 || d == std::numeric_limits<uint64_t>::max())
            return true;
        uint64_t base = d + 1;
        uint64_t bound = static_cast<uint64_t>(BOUND);
        if (base > bound) return true;
        return extra > bound - base;
    }

    uint32_t unsettledLines(const Image& c) const {
        const uint32_t full = (N == 16) ? 0xffffu : ((1u << N) - 1u);
        auto classUnsettled = [&](const std::vector<uint16_t>& v) {
            uint32_t bitsAnd = full, bitsOr = 0;
            for (uint16_t x : v) {
                bitsAnd &= x;
                bitsOr |= x;
            }
            return (bitsAnd ^ bitsOr) & full;
        };
        uint32_t u = classUnsettled(c.v1);
        if (!sameClass) u |= classUnsettled(c.v2);
        return u;
    }

    Classification classify(const Image& p, unsigned a, unsigned b,
                            uint64_t d, int mergeKnown = -1) const {
        Classification result;

        bool merges;
        if (mergeKnown >= 0) {
            merges = mergeKnown != 0;
        } else {
            bool has10 = false, has01 = false;
            const uint16_t ba = uint16_t(1u << a);
            const uint16_t bb = uint16_t(1u << b);
            auto scan = [&](const std::vector<uint16_t>& v) {
                for (uint16_t x : v) {
                    bool va = (x & ba) != 0;
                    bool vb = (x & bb) != 0;
                    has10 = has10 || (va && !vb);
                    has01 = has01 || (!va && vb);
                }
            };
            scan(p.v1);
            if (!sameClass) scan(p.v2);
            merges = has10 && has01;
        }
        if (!merges) {
            result.kind = 0;
            return result;
        }

        int32_t m = std::max(p.mn[a], p.mn[b]);
        int32_t M = std::max(p.mx[a], p.mx[b]);
        if ((minActive && m >= 0 && static_cast<long long>(m) + 1 > DMIN) ||
            (maxActive && M >= 0 && static_cast<long long>(M) + 1 > DMAX)) {
            result.kind = 1;
            return result;
        }

        Image& c = result.child;
        c.mn = p.mn;
        c.mx = p.mx;
        c.mn[a] = (m >= 0) ? m + 1 : -1;
        c.mn[b] = -1;
        c.mx[b] = (M >= 0) ? M + 1 : -1;
        c.mx[a] = -1;
        applyComparator(p.v1, c.v1, a, b);
        if (!sameClass) applyComparator(p.v2, c.v2, a, b);

        uint64_t c1 = c.v1.size();
        uint64_t c2 = sameClass ? 0 : c.v2.size();
        if (c1 == 1 && (sameClass || c2 == 1)) {
            result.kind = 4;
            return result;
        }

        unsigned logs = ceilLog2(c1);
        if (!sameClass) logs = std::max(logs, ceilLog2(c2));
        uint32_t unsettled = unsettledLines(c);
        unsigned u = static_cast<unsigned>(__builtin_popcount(unsettled));
        if (exceedsBound(d, logs) || exceedsBound(d, (u + 1) / 2)) {
            result.kind = 2;
            return result;
        }

        for (unsigned l = 0; l < static_cast<unsigned>(N); ++l) {
            if (!(unsettled & (1u << l))) continue;
            if ((minActive && c.mn[l] >= DMIN) ||
                (maxActive && c.mx[l] >= DMAX)) {
                result.kind = 3;
                return result;
            }
        }

        result.kind = 5;
        return result;
    }

    static bool permutationOK(const Record& r, int N) {
        bool seen[16] = {};
        for (int i = 0; i < N; ++i) {
            if (r.pi[i] >= N || seen[r.pi[i]]) return false;
            seen[r.pi[i]] = true;
        }
        return true;
    }

    bool coverage(const Image& child, const Record& r,
                  std::vector<uint8_t>& table) const {
        if (r.k >= next.size()) return false;
        if (!permutationOK(r, N)) return false;

        auto mark = [&](const std::vector<uint16_t>& v) {
            for (uint16_t x : v) table[x] = 1;
        };
        mark(child.v1);
        if (!sameClass) mark(child.v2);

        bool ok = true;
        auto test = [&](const std::vector<uint16_t>& v) {
            for (uint16_t x : v) {
                uint16_t y = 0;
                for (int l = 0; l < N; ++l)
                    if (x & (uint16_t(1u << l)))
                        y |= uint16_t(1u << r.pi[l]);
                if (!table[y]) {
                    ok = false;
                    return;
                }
            }
        };
        test(next[r.k].v1);
        if (ok && !sameClass) test(next[r.k].v2);

        auto clear = [&](const std::vector<uint16_t>& v) {
            for (uint16_t x : v) table[x] = 0;
        };
        clear(child.v1);
        if (!sameClass) clear(child.v2);
        return ok;
    }

    bool tryDirection(uint32_t p, uint8_t a, uint8_t b,
                      const Image& child, std::vector<uint8_t>& table,
                      bool& found) const {
        uint64_t index = firstRecord(p, a, b);
        size_t guard = 0;
        while (index != std::numeric_limits<uint64_t>::max()) {
            if (index >= level.records.size() || ++guard > level.records.size())
                return false;
            const Record& r = level.records[static_cast<size_t>(index)];
            if (r.par == p && r.a == a && r.b == b) {
                found = true;
                if (coverage(child, r, table)) return true;
            }
            index = r.next;
        }
        return false;
    }

    void buildNext(uint64_t d) {
        next.resize(level.origins.size());
        if (next.empty()) return;
        unsigned count = std::min<unsigned>(threads,
            static_cast<unsigned>(std::min<size_t>(next.size(),
                std::numeric_limits<unsigned>::max())));
        count = std::max(1u, count);
        std::atomic<size_t> cursor{0};
        std::vector<std::thread> workers;
        for (unsigned t = 0; t < count; ++t) {
            workers.emplace_back([&, d]() {
                while (!failed.load(std::memory_order_relaxed)) {
                    size_t begin = cursor.fetch_add(32, std::memory_order_relaxed);
                    if (begin >= next.size()) break;
                    size_t end = std::min(begin + 32, next.size());
                    for (size_t i = begin; i < end; ++i) {
                        const Origin& o = level.origins[i];
                        if (o.par >= current.size() || o.a >= N || o.b >= N ||
                            o.a == o.b) {
                            fail("invalid kept origin at depth " + std::to_string(d + 1));
                            break;
                        }
                        Classification c = classify(current[o.par], o.a, o.b, d);
                        if (c.kind != 2 && c.kind != 3 && c.kind != 5) {
                            fail("kept origin has forbidden kind at depth " +
                                 std::to_string(d + 1));
                            break;
                        }
                        next[i] = std::move(c.child);
                    }
                }
            });
        }
        for (auto& w : workers) w.join();
    }

    void checkLevel(uint64_t d) {
        if (current.empty()) return;
        unsigned count = std::min<unsigned>(threads,
            static_cast<unsigned>(std::min<size_t>(current.size(),
                std::numeric_limits<unsigned>::max())));
        count = std::max(1u, count);
        std::atomic<size_t> cursor{0};
        std::vector<std::thread> workers;

        for (unsigned t = 0; t < count; ++t) {
            workers.emplace_back([&, d]() {
                std::vector<uint8_t> table(size_t(1) << N, 0);
                std::array<uint8_t, 256> has10{};

                while (!failed.load(std::memory_order_relaxed)) {
                    size_t begin = cursor.fetch_add(2, std::memory_order_relaxed);
                    if (begin >= current.size()) break;
                    size_t end = std::min(begin + 2, current.size());

                    for (size_t pIndex = begin; pIndex < end; ++pIndex) {
                        const Image& p = current[pIndex];
                        has10.fill(0);
                        auto collect = [&](const std::vector<uint16_t>& v) {
                            for (uint16_t x : v) {
                                for (int a = 0; a < N; ++a) {
                                    if (!(x & (uint16_t(1u << a)))) continue;
                                    for (int b = 0; b < N; ++b)
                                        if (!(x & (uint16_t(1u << b))))
                                            has10[a * 16 + b] = 1;
                                }
                            }
                        };
                        collect(p.v1);
                        if (!sameClass) collect(p.v2);

                        for (int a = 0; a < N && !failed.load(std::memory_order_relaxed); ++a) {
                            for (int b = a + 1; b < N; ++b) {
                                int merges = has10[a * 16 + b] && has10[b * 16 + a];
                                Classification ab = classify(p, a, b, d, merges);
                                if (ab.kind == 4) {
                                    fail("kind 4 comparator: a network exists");
                                    break;
                                }
                                if (ab.kind != 5) continue;

                                bool found = false;
                                bool ok = tryDirection(static_cast<uint32_t>(pIndex),
                                    static_cast<uint8_t>(a), static_cast<uint8_t>(b),
                                    ab.child, table, found);

                                if (!ok) {
                                    bool reverseFound = false;
                                    uint64_t testIndex = firstRecord(
                                        static_cast<uint32_t>(pIndex),
                                        static_cast<uint8_t>(b), static_cast<uint8_t>(a));
                                    size_t guard = 0;
                                    while (testIndex != std::numeric_limits<uint64_t>::max() &&
                                           testIndex < level.records.size() &&
                                           ++guard <= level.records.size()) {
                                        const Record& r = level.records[static_cast<size_t>(testIndex)];
                                        if (r.par == pIndex && r.a == b && r.b == a) {
                                            reverseFound = true;
                                            break;
                                        }
                                        testIndex = r.next;
                                    }
                                    if (reverseFound) {
                                        Classification ba = classify(p, b, a, d, merges);
                                        if (ba.kind == 5) {
                                            bool ignored = false;
                                            ok = tryDirection(static_cast<uint32_t>(pIndex),
                                                static_cast<uint8_t>(b), static_cast<uint8_t>(a),
                                                ba.child, table, ignored);
                                            found = found || ignored;
                                        } else {
                                            found = true;
                                        }
                                    }
                                }

                                if (!ok) {
                                    fail(found ? "invalid covering record at depth " +
                                                 std::to_string(d + 1)
                                               : "missing covering record at depth " +
                                                 std::to_string(d + 1));
                                    break;
                                }
                            }
                        }
                    }
                }
            });
        }
        for (auto& w : workers) w.join();
    }

    void initialize() {
        Image start;
        const unsigned total = 1u << N;
        for (unsigned x = 0; x < total; ++x) {
            unsigned pc = static_cast<unsigned>(__builtin_popcount(x));
            if (pc == static_cast<unsigned>(T1))
                start.v1.push_back(static_cast<uint16_t>(x));
            else if (!sameClass && pc == static_cast<unsigned>(T2))
                start.v2.push_back(static_cast<uint16_t>(x));
        }
        for (int l = 0; l < 16; ++l) {
            start.mn[l] = minActive ? 0 : -1;
            start.mx[l] = maxActive ? 0 : -1;
        }
        current.push_back(std::move(start));
    }

    void run() {
        sameClass = (T1 == T2);
        minActive = (DMIN <= 3);
        maxActive = (DMAX <= 3);
        initialize();

        for (uint64_t d = 0; !current.empty(); ++d) {
            readLevel(d + 1);
            buildNext(d);
            if (failed) throw std::runtime_error(error);
            checkLevel(d);
            if (failed) throw std::runtime_error(error);
            current = std::move(next);
            next.clear();
            level = Level();
            if (d == std::numeric_limits<uint64_t>::max())
                throw std::runtime_error("depth overflow");
        }
    }
};

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 8 || argc > 9) {
            std::cout << "FAILED usage: check2 N T1 T2 BOUND DMIN DMAX CERT_DIR [THREADS]\n";
            return 1;
        }

        unsigned long long n, t1, t2, threadCount = 0;
        long long bound, dmin, dmax;
        if (!parseUnsigned(argv[1], n) || !parseUnsigned(argv[2], t1) ||
            !parseUnsigned(argv[3], t2) || !parseSigned(argv[4], bound) ||
            !parseSigned(argv[5], dmin) || !parseSigned(argv[6], dmax) ||
            n < 2 || n > 16 || t1 < 1 || t1 > t2 || t2 >= n) {
            std::cout << "FAILED invalid arguments\n";
            return 1;
        }

        if (argc == 9) {
            if (!parseUnsigned(argv[8], threadCount) || threadCount == 0 ||
                threadCount > std::numeric_limits<unsigned>::max()) {
                std::cout << "FAILED invalid thread count\n";
                return 1;
            }
        } else {
            threadCount = std::thread::hardware_concurrency();
            if (threadCount == 0) threadCount = 1;
        }

        Verifier verifier;
        verifier.N = static_cast<int>(n);
        verifier.T1 = static_cast<int>(t1);
        verifier.T2 = static_cast<int>(t2);
        verifier.BOUND = bound;
        verifier.DMIN = dmin;
        verifier.DMAX = dmax;
        verifier.directory = argv[7];
        verifier.threads = static_cast<unsigned>(threadCount);
        verifier.run();

        std::cout << "VERIFIED\n";
        return 0;
    } catch (const std::exception& e) {
        std::cout << "FAILED " << e.what() << '\n';
        return 1;
    } catch (...) {
        std::cout << "FAILED unknown error\n";
        return 1;
    }
}
