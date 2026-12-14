// check2.cpp — certificate checker for the "no network" statement S(N,T1,T2,BOUND,DMIN,DMAX).
// Standard library only. Compiles with: g++ -O2 -std=c++17 check2.cpp -o check2 -pthread

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

static int N, T1, T2, BOUND, DMIN, DMAX, THREADS, NN;
static bool oneClass, minAct, maxAct;

struct Img {
    std::vector<u16> v;   // sorted set of masks
    int mn[16], mx[16];   // tokens, -1 = none
};
struct Orig { u32 par; u8 a, b; };
struct Rec  { u32 par; u8 a, b; u32 k; u8 pi[16]; };

static std::atomic<bool> gfail{false};
static std::mutex failMtx;
static std::string failMsg;

static void fail(const std::string& s){
    if (gfail.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> g(failMtx);
    if (failMsg.empty()) failMsg = s;
    gfail.store(true);
}

static inline int ceillog2(size_t c){ int k=0; while((size_t(1)<<k) < c) k++; return k; }
static inline u32 rd32(const u8* p){ return (u32)p[0] | ((u32)p[1]<<8) | ((u32)p[2]<<16) | ((u32)p[3]<<24); }
static inline u64 rd64(const u8* p){ u64 v=0; for(int i=7;i>=0;--i) v=(v<<8)|p[i]; return v; }

static void buildChild(const Img& P, int a, int b, Img& C){
    C.v.clear();
    C.v.reserve(P.v.size());
    u16 ma=(u16)(1u<<a), mb=(u16)(1u<<b);
    for(u16 x : P.v){
        if((x & ma) && !(x & mb)) x = (u16)((x & ~ma) | mb);
        C.v.push_back(x);
    }
    std::sort(C.v.begin(), C.v.end());
    C.v.erase(std::unique(C.v.begin(), C.v.end()), C.v.end());
    for(int l=0;l<N;l++){ C.mn[l]=P.mn[l]; C.mx[l]=P.mx[l]; }
    int m = P.mn[a] > P.mn[b] ? P.mn[a] : P.mn[b];
    C.mn[a] = (m >= 0) ? m+1 : -1;
    C.mn[b] = -1;
    int M = P.mx[a] > P.mx[b] ? P.mx[a] : P.mx[b];
    C.mx[b] = (M >= 0) ? M+1 : -1;
    C.mx[a] = -1;
}

// Returns the kind of applying directed comparator (a,b) to P sitting at depth d.
// If the returned kind is >= 2, C holds the child image with its tokens.
static int classify(const Img& P, int d, int a, int b, Img& C){
    u16 ma=(u16)(1u<<a), mb=(u16)(1u<<b);
    bool has10=false, has01=false;
    for(u16 x : P.v){
        bool av=(x&ma)!=0, bv=(x&mb)!=0;
        if(av && !bv) has10=true;
        else if(!av && bv) has01=true;
        if(has10 && has01) break;
    }
    if(!(has10 && has01)) return 0;                       // kind 0
    if(minAct){ int m = P.mn[a]>P.mn[b]?P.mn[a]:P.mn[b]; if(m>=0 && m+1>DMIN) return 1; } // kind 1
    if(maxAct){ int M = P.mx[a]>P.mx[b]?P.mx[a]:P.mx[b]; if(M>=0 && M+1>DMAX) return 1; }
    buildChild(P,a,b,C);
    // class counts (comparators preserve popcount, so P and C agree)
    size_t c1=0, c2=0;
    if(oneClass){ for(u16 x : P.v) if(__builtin_popcount(x)==T1) c1++; }
    else for(u16 x : P.v){ int pc=__builtin_popcount(x); if(pc==T1) c1++; else if(pc==T2) c2++; }
    if(oneClass){ if(c1==1) return 4; }                   // kind 4
    else if(c1==1 && c2==1) return 4;
    int need = ceillog2(c1);
    if(!oneClass){ int n2=ceillog2(c2); if(n2>need) need=n2; }
    if(d+1+need > BOUND) return 2;                        // kind 2 (count bound)
    // unsettled lines of C
    u32 and1=0xFFFFu, or1=0, and2=0xFFFFu, or2=0;
    for(u16 x : C.v){
        int pc=__builtin_popcount(x);
        if(pc==T1){ and1&=x; or1|=x; }
        else if(!oneClass && pc==T2){ and2&=x; or2|=x; }
    }
    u32 diff = (and1^or1) | (oneClass ? 0u : (and2^or2));
    diff &= (u32)((1u<<N)-1);
    int u = __builtin_popcount(diff);
    if(d+1+(u+1)/2 > BOUND) return 2;                     // kind 2 (unsettled bound)
    for(int l=0;l<N;l++){
        if(!((diff>>l)&1)) continue;
        if(minAct && C.mn[l] >= DMIN) return 3;           // kind 3
        if(maxAct && C.mx[l] >= DMAX) return 3;
    }
    return 5;                                             // kind 5
}

static thread_local Img tlsC1, tlsC2;
static thread_local std::vector<u8> tlsTbl;

template<class F>
static void parFor(size_t total, F&& f){
    std::atomic<size_t> idx{0};
    auto worker = [&](){
        size_t i;
        while(!gfail.load(std::memory_order_relaxed)){
            i = idx.fetch_add(1, std::memory_order_relaxed);
            if(i >= total) break;
            f(i);
        }
    };
    std::vector<std::thread> th;
    th.reserve(THREADS);
    for(int t=0;t<THREADS;t++) th.emplace_back(worker);
    for(auto& t : th) t.join();
}

static bool readAll(const std::string& path, std::vector<u8>& buf){
    std::ifstream f(path.c_str(), std::ios::binary);
    if(!f) return false;
    f.seekg(0, std::ios::end);
    std::streamoff sz = f.tellg();
    if(sz < 0) return false;
    f.seekg(0, std::ios::beg);
    buf.resize((size_t)sz);
    if(sz > 0){
        f.read((char*)buf.data(), sz);
        if(f.gcount() != sz) return false;
    }
    return true;
}

int main(int argc, char** argv){
    if(argc < 8){
        printf("FAILED usage: check2 N T1 T2 BOUND DMIN DMAX CERT_DIR [THREADS]\n");
        return 1;
    }
    auto parseI = [](const char* s, long long& out)->bool{
        if(!s || !s[0]) return false;
        char* e = nullptr;
        long long v = strtoll(s, &e, 10);
        if(e == s || *e) return false;
        out = v; return true;
    };
    long long vN,vT1,vT2,vB,vDm,vDx,vTh=-1;
    if(!parseI(argv[1],vN)||!parseI(argv[2],vT1)||!parseI(argv[3],vT2)||
       !parseI(argv[4],vB)||!parseI(argv[5],vDm)||!parseI(argv[6],vDx)){
        printf("FAILED bad numeric argument\n"); return 1;
    }
    if(vN<2 || vN>16 || vT1<1 || vT1>vT2 || vT2>=vN || vB<0 || vDm<0 || vDx<0){
        printf("FAILED argument out of range\n"); return 1;
    }
    if(argc >= 9){
        if(!parseI(argv[8], vTh) || vTh < 1){ printf("FAILED bad THREADS\n"); return 1; }
    } else {
        vTh = (long long)std::thread::hardware_concurrency();
        if(vTh < 1) vTh = 1;
    }
    N=(int)vN; T1=(int)vT1; T2=(int)vT2; BOUND=(int)vB; DMIN=(int)vDm; DMAX=(int)vDx;
    THREADS=(int)vTh;
    NN = 1<<N;
    oneClass = (T1==T2);
    minAct = (DMIN<=3);
    maxAct = (DMAX<=3);
    std::string dir = argv[7];

    // Depth 0: I0 with starting tokens.
    Img i0;
    for(int m=0;m<NN;m++){
        int pc = __builtin_popcount(m);
        if(pc==T1 || pc==T2) i0.v.push_back((u16)m);
    }
    for(int l=0;l<N;l++){ i0.mn[l] = minAct?0:-1; i0.mx[l] = maxAct?0:-1; }
    std::vector<Img> cur;
    cur.push_back(std::move(i0));

    std::vector<u8> buf;
    int d = 0;
    while(true){
        if(cur.empty()){ printf("VERIFIED\n"); return 0; }
        int DD = d+1;
        char fn[600];
        snprintf(fn, sizeof fn, "%s/level_%02d.bin", dir.c_str(), DD);
        if(!readAll(fn, buf)){ fail(std::string("cannot read ") + fn); break; }
        if(buf.size() < 24){ fail(std::string("truncated header in ") + fn); break; }
        u64 depth = rd64(buf.data());
        u64 nkept = rd64(buf.data()+8);
        u64 nrec  = rd64(buf.data()+16);
        if(depth != (u64)DD){ fail(std::string("wrong depth field in ") + fn); break; }
        if(nkept > (u64)buf.size() || nrec > (u64)buf.size()){
            fail(std::string("malformed counts in ") + fn); break;
        }
        u64 tot = 24 + nkept*6 + nrec*26;
        if(tot != (u64)buf.size()){ fail(std::string("malformed size ") + fn); break; }

        size_t no = (size_t)nkept, nr = (size_t)nrec;
        std::vector<Orig> origs(no);
        const u8* op = buf.data()+24;
        for(size_t i=0;i<no;i++){
            const u8* q = op + i*6;
            origs[i].par = rd32(q); origs[i].a = q[4]; origs[i].b = q[5];
        }
        std::vector<Rec> recs(nr);
        const u8* rp = op + no*6;
        for(size_t i=0;i<nr;i++){
            const u8* q = rp + i*26;
            recs[i].par = rd32(q); recs[i].a = q[4]; recs[i].b = q[5];
            recs[i].k = rd32(q+6); memcpy(recs[i].pi, q+10, 16);
        }
        std::unordered_map<u64, std::vector<u32>> rmap;
        rmap.reserve(nr*2 + 1);
        for(size_t i=0;i<nr;i++){
            u64 key = ((u64)recs[i].par<<16) | ((u64)recs[i].a<<8) | (u64)recs[i].b;
            rmap[key].push_back((u32)i);
        }

        printf("level %02d: parents=%zu origins=%zu records=%zu\n", DD, cur.size(), no, nr);
        fflush(stdout);

        std::vector<Img> next(no);

        // ---- Step A: build kept images of depth DD ----
        parFor(no, [&](size_t i){
            const Orig& o = origs[i];
            if(o.par >= (u32)cur.size()){
                fail("level " + std::to_string(DD) + " origin " + std::to_string(i) + ": bad par");
                return;
            }
            if(o.a >= (u8)N || o.b >= (u8)N || o.a == o.b){
                fail("level " + std::to_string(DD) + " origin " + std::to_string(i) + ": bad lines");
                return;
            }
            int k = classify(cur[o.par], d, (int)o.a, (int)o.b, next[i]);
            if(k != 2 && k != 3 && k != 5){
                fail("level " + std::to_string(DD) + " origin " + std::to_string(i) +
                     ": kind " + std::to_string(k) + " not allowed");
            }
        });
        if(gfail.load()) break;

        // ---- Step B: check every (image, pair) at depth d ----
        parFor(cur.size(), [&](size_t p){
            const Img& P = cur[p];
            if(tlsTbl.size() != (size_t)NN) tlsTbl.assign(NN, 0);
            Img& C1 = tlsC1;
            Img& C2 = tlsC2;
            for(int a=0;a<N;a++) for(int b=a+1;b<N;b++){
                if(gfail.load(std::memory_order_relaxed)) return;
                int k = classify(P, d, a, b, C1);
                if(k == 4){
                    fail("network exists: depth " + std::to_string(d) + " image " +
                         std::to_string(p) + " pair (" + std::to_string(a) + "," +
                         std::to_string(b) + ") has kind 4");
                    return;
                }
                if(k != 5) continue;
                u64 k1 = ((u64)p<<16) | ((u64)a<<8) | (u64)b;
                u64 k2 = ((u64)p<<16) | ((u64)b<<8) | (u64)a;
                auto it1 = rmap.find(k1);
                auto it2 = rmap.find(k2);
                bool ok = false;
                for(auto it : {it1, it2}){
                    if(it == rmap.end()) continue;
                    for(u32 ri : it->second){
                        if(gfail.load(std::memory_order_relaxed)) return;
                        const Rec& r = recs[ri];
                        if(r.a >= (u8)N || r.b >= (u8)N || r.a == r.b) continue;
                        if(r.k >= next.size()) continue;
                        int kc = classify(P, d, (int)r.a, (int)r.b, C2);
                        if(kc != 5) continue;
                        bool seen[16] = {false};
                        bool good = true;
                        for(int l=0;l<N;l++){
                            if(r.pi[l] >= (u8)N || seen[r.pi[l]]){ good=false; break; }
                            seen[r.pi[l]] = true;
                        }
                        if(!good) continue;
                        for(u16 x : C2.v) tlsTbl[x] = 1;
                        bool cov = true;
                        for(u16 x : next[r.k].v){
                            u16 y = 0;
                            for(int l=0;l<N;l++) if((x>>l)&1) y |= (u16)(1<<r.pi[l]);
                            if(!tlsTbl[y]){ cov=false; break; }
                        }
                        for(u16 x : C2.v) tlsTbl[x] = 0;
                        if(cov){ ok = true; break; }
                    }
                    if(ok) break;
                }
                if(!ok){
                    fail("level " + std::to_string(DD) + ": uncovered kind-5 pair (" +
                         std::to_string(a) + "," + std::to_string(b) + ") of image " +
                         std::to_string(p));
                    return;
                }
            }
        });
        if(gfail.load()) break;

        cur = std::move(next);
        d++;
    }

    if(failMsg.empty()) failMsg = "verification failed";
    printf("FAILED %s\n", failMsg.c_str());
    return 1;
}
