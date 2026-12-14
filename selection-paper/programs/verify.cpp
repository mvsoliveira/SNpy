// verify: exact brute-force check of comparator networks over all 2^n 0-1 inputs.
//
// usage: verify [--task sort|select:T|median] [--scalar] [--both] [--reduced]
//               [--brute] [--max-group K] [--n N] [--max-n N] [--max-log2 B] [--threads T] file...
// Prints one line per file: name n size depth unsorted seconds. Exit status 1
// if any network fails to sort, 2 on usage or parse errors.
//
// Up to 32 wires the default is brute force over all 2^n inputs (unsorted=).
// Above that, or with --reduced, only the image of a prefix is enumerated
// (reduced_unsorted=, see netcore.hpp); --both runs brute force as well and
// requires the two verdicts to agree. Networks needing more than 2^B vectors
// (default 44) are skipped. --task (default sort) is described in netcore.hpp;
// the scalar path only knows sorting.
#include <chrono>
#include <cmath>
#include <cstring>

#include "netcore.hpp"

int main(int argc, char** argv) {
    bool scalar = false, both = false, reduced = false, brute = false;
    int n_override = 0, max_n = 64, max_group = 0;
    double max_log2 = 44;
    Task task;
    std::vector<std::string> files;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--scalar")) scalar = true;
        else if (!strcmp(argv[i], "--both")) both = true;
        else if (!strcmp(argv[i], "--reduced")) reduced = true;
        else if (!strcmp(argv[i], "--task") && i + 1 < argc) {
            if (!parse_task(argv[++i], task)) {
                fprintf(stderr, "bad --task %s\n", argv[i]);
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--brute")) brute = true;
        else if (!strcmp(argv[i], "--max-group") && i + 1 < argc) max_group = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--max-log2") && i + 1 < argc) max_log2 = atof(argv[++i]);
        else if (!strcmp(argv[i], "--n") && i + 1 < argc) n_override = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--max-n") && i + 1 < argc) max_n = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--threads") && i + 1 < argc) omp_set_num_threads(atoi(argv[++i]));
        else files.push_back(argv[i]);
    }
    if (files.empty()) {
        fprintf(stderr, "usage: verify [--scalar] [--both] [--reduced] [--brute] [--max-group K] [--n N] [--max-n N] "
                        "[--max-log2 B] [--threads T] file...\n");
        return 2;
    }
    if (task.kind != Task::SORT && (scalar || both || !have_avx512())) {
        fprintf(stderr, "--task other than sort needs AVX-512 and excludes --scalar/--both\n");
        return 2;
    }
    if (!scalar && !have_avx512()) {
        fprintf(stderr, "note: no AVX-512, using scalar path\n");
        scalar = true;
    }
    int status = 0;
    for (const std::string& path : files) {
        Network net;
        if (!read_network(path, net, n_override)) {
            fprintf(stderr, "%s: cannot parse\n", path.c_str());
            return 2;
        }
        if (task.kind == Task::SELECT && task.t >= net.n) {
            fprintf(stderr, "%s: select:%d needs more than %d wires (use --n)\n", path.c_str(), task.t, net.n);
            return 2;
        }
        if (net.n > max_n) {
            printf("%s n=%d size=%zu depth=%d SKIPPED (n > --max-n %d)\n", path.c_str(), net.n, net.cs.size(),
                   depth_of(net), max_n);
            continue;
        }
        auto t0 = std::chrono::steady_clock::now();
        auto elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
        uint64_t bad;
        if (!brute && (reduced || net.n > 32)) {
            if (!have_avx512()) {
                fprintf(stderr, "reduced verification needs AVX-512\n");
                return 2;
            }
            PrefixSplit sp = best_split(net, max_group);
            double bits = std::log2((double)sp.vectors);
            if (bits > max_log2) {
                printf("%s n=%d size=%zu depth=%d SKIPPED (2^%.1f vectors > 2^%.0f)\n", path.c_str(), net.n,
                       net.cs.size(), depth_of(net), bits, max_log2);
                continue;
            }
            bad = count_unsorted_reduced(net, sp, task);
            if (both && (count_unsorted_avx512(net) != 0) != (bad != 0)) {
                fprintf(stderr, "%s: reduced/brute-force verdict MISMATCH\n", path.c_str());
                return 2;
            }
            printf("%s n=%d size=%zu depth=%d reduced_unsorted=%llu prefix=%zu vectors=2^%.1f %.3fs\n", path.c_str(),
                   net.n, net.cs.size(), depth_of(net), (unsigned long long)bad, sp.prefix.size(), bits, elapsed());
        } else {
            bad = scalar ? count_unsorted_scalar(net) : count_unsorted_avx512(net, task);
            if (both) {
                uint64_t other = scalar ? count_unsorted_avx512(net) : count_unsorted_scalar(net);
                if (other != bad) {
                    fprintf(stderr, "%s: scalar/AVX-512 MISMATCH (%llu vs %llu)\n", path.c_str(),
                            (unsigned long long)bad, (unsigned long long)other);
                    return 2;
                }
            }
            printf("%s n=%d size=%zu depth=%d unsorted=%llu %.3fs\n", path.c_str(), net.n, net.cs.size(),
                   depth_of(net), (unsigned long long)bad, elapsed());
        }
        fflush(stdout);
        if (bad) status = 1;
    }
    return status;
}
