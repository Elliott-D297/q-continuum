/* test_cpucores.c -- physical cores and per-run core sets (cpucores.c) on made-up /sys and /proc trees:
 * test_cpucores <scratch dir> [--mpi]. With --mpi (ctest cpucores_mpi, needs Open MPI's mpirun) it also checks this
 * machine: a rankfile slot is the core cpucores numbers so, and two runs' ranks land on different cores. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "cpucores.h"
#include "pl_util.h"
#include "runner.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void put(const char *root, const char *rel, const char *text)
{
    char p[PL_PATH]; pl_join(p, sizeof p, root, rel);
    char d[PL_PATH]; pl_dirname(d, sizeof d, p); pl_mkdirs(d);
    pl_write_file(p, text, strlen(text));
}

/* a machine of nCores cores with `per` threads each; siblings adjacent (0-1, 2-3: this Ryzen) or split (0,16: Intel) */
static void fake_sys(const char *root, int nCores, int per, bool adjacent)
{
    char rel[200], sib[64];
    int n = nCores * per;
    for (int c = 0; c < n; c++) {
        int core = adjacent ? c / per : c % nCores;
        if (per == 1) snprintf(sib, sizeof sib, "%d\n", c);
        else if (adjacent) snprintf(sib, sizeof sib, "%d-%d\n", core * per, core * per + per - 1);
        else snprintf(sib, sizeof sib, "%d,%d\n", core, core + nCores);
        snprintf(rel, sizeof rel, "cpu%d/topology/thread_siblings_list", c); put(root, rel, sib);
        if (c) { snprintf(rel, sizeof rel, "cpu%d/online", c); put(root, rel, "1\n"); }
    }
}

static void fake_proc(const char *root, int pid, int uid, const char *allowed)
{
    char rel[64], t[512];
    snprintf(rel, sizeof rel, "%d/status", pid);
    snprintf(t, sizeof t, "Name:\tx\nState:\tS\nUid:\t%d\t%d\t%d\t%d\nCpus_allowed:\tffff\nCpus_allowed_list:\t%s\nvoluntary_ctxt_switches:\t1\n", uid, uid, uid, uid, allowed);
    put(root, rel, t);
}

static int run_mpi(const char *rankfile, int np, char out[][200])
{
    char cmd[PL_PATH * 2];
    snprintf(cmd, sizeof cmd, "OMPI_MCA_rmaps_rank_file_path='%s' mpirun --oversubscribe -np %d bash -c "
             "'echo $OMPI_COMM_WORLD_RANK $(taskset -cp $$ | sed \"s/.*: //\")' 2>&1 | sort -n", rankfile, np);
    FILE *f = popen(cmd, "r");
    if (!f) return 0;
    int n = 0; char line[256];
    while (fgets(line, sizeof line, f) && n < 64) {
        int r; char list[200];
        if (sscanf(line, "%d %199s", &r, list) == 2 && r >= 0 && r < 64) { snprintf(out[r], 200, "%s", list); n++; }
    }
    pclose(f);
    return n;
}

int main(int argc, char **argv)
{
    const char *scratch = argc > 1 ? argv[1] : "/tmp";
    char root[PL_PATH]; pl_join(root, sizeof root, scratch, "cpucores");
    char cmd[PL_PATH + 16]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", root); if (system(cmd)) {}
    static bool set[CPU_MAX];

    /* ---- lists ---- */
    CHECK(cpu_parse_list("0-3,8,10-11", set, CPU_MAX) == 7 && set[0] && set[3] && !set[4] && set[8] && set[11], "parse list");
    memset(set, 0, sizeof set);
    CHECK(cpu_parse_list("0-31\n", set, CPU_MAX) == 32, "0-31");
    memset(set, 0, sizeof set);
    CHECK(cpu_parse_list("3-1", set, CPU_MAX) == -1 && cpu_parse_list("a", set, CPU_MAX) == -1, "malformed");

    /* ---- this machine's layout: 16 cores, siblings adjacent ---- */
    char sys[PL_PATH]; pl_join(sys, sizeof sys, root, "sys16");
    fake_sys(sys, 16, 2, true);
    CpuTopo t;
    CHECK(cpu_topo_load(&t, sys, 4) && t.nCpus == 32 && t.nCores == 16 && t.smt, "16 cores, 32 CPUs: %d %d", t.nCores, t.nCpus);
    CHECK(t.coreOf[0] == 0 && t.coreOf[1] == 0 && t.coreOf[2] == 1 && t.coreOf[31] == 15 && t.first[8] == 16, "adjacent siblings");
    /* Intel-style: siblings c and c+16 */
    char sysI[PL_PATH]; pl_join(sysI, sizeof sysI, root, "sysIntel");
    fake_sys(sysI, 8, 2, false);
    CHECK(cpu_topo_load(&t, sysI, 4) && t.nCores == 8 && t.coreOf[0] == 0 && t.coreOf[8] == 0 && t.coreOf[1] == 1 && t.first[7] == 7, "split siblings");
    /* no SMT; one CPU offline */
    char sysN[PL_PATH]; pl_join(sysN, sizeof sysN, root, "sysNoSmt");
    fake_sys(sysN, 6, 1, true);
    put(sysN, "cpu3/online", "0\n");
    CHECK(cpu_topo_load(&t, sysN, 4) && t.nCores == 5 && !t.smt && t.coreOf[3] == -1 && t.coreOf[4] == 3, "offline CPU left out: %d", t.nCores);
    /* no sysfs at all */
    char none[PL_PATH]; pl_join(none, sizeof none, root, "nothing");
    CHECK(!cpu_topo_load(&t, none, 12) && t.nCores == 12 && t.nCpus == 12, "fallback");

    /* ---- picking: other runs' cores and the user's pinned processes are left out ---- */
    cpu_topo_load(&t, sys, 4);
    char proc[PL_PATH]; pl_join(proc, sizeof proc, root, "proc");
    uid_t me = 1000;
    fake_proc(proc, 100, (int)me, "0-31");           /* not pinned */
    fake_proc(proc, 101, (int)me, "0,2,4,6");        /* a QC run's shell: cores 0-3 */
    fake_proc(proc, 102, (int)me, "16-17");          /* one of its ranks bound to core 8 */
    fake_proc(proc, 103, 0, "10");                   /* root's per-CPU kernel thread: not ours */
    fake_proc(proc, 104, (int)me, "garbage");
    static bool busy[CPU_MAX];
    memset(busy, 0, sizeof busy);
    CHECK(cpu_pinned_cores(&t, proc, me, busy) == 5 && busy[0] && busy[3] && !busy[4] && busy[8] && !busy[5], "pinned cores found");
    busy[4] = true;                                  /* held by another run of the app */
    short pick[CPU_MAX];
    CHECK(cpu_pick(&t, busy, 4, pick) && pick[0] == 5 && pick[1] == 6 && pick[2] == 7 && pick[3] == 9, "4 free cores: %d %d %d %d", pick[0], pick[1], pick[2], pick[3]);
    CHECK(!cpu_pick(&t, busy, 11, pick), "only 10 free");
    char txt[512];
    cpu_list_text(&t, pick, 4, txt, sizeof txt);
    CHECK(!strcmp(txt, "10,12,14,18"), "taskset list (one thread per core): %s", txt);
    cpu_cores_text(pick, 4, txt, sizeof txt);
    CHECK(!strcmp(txt, "5-7, 9"), "cores for people: %s", txt);
    static char rf[CPU_RANKS * 40];
    cpu_rankfile_text(pick, 4, rf, sizeof rf);
    CHECK(!strncmp(rf, "rank 0=localhost slot=5\nrank 1=localhost slot=6\nrank 2=localhost slot=7\nrank 3=localhost slot=9\nrank 4=localhost slot=5\n", 120),
          "rankfile wraps: %.120s", rf);
    char path[PL_PATH], path2[PL_PATH];
    CHECK(cpu_rankfile_write(root, pick, 4, path, sizeof path) && strstr(path, "cores/rank-5-6-7-9.txt") && pl_is_file(path), "written: %s", path);
    CHECK(cpu_rankfile_write(root, pick, 4, path2, sizeof path2) && !strcmp(path, path2), "reused");
    short many[200]; for (int i = 0; i < 200; i++) many[i] = (short)i;
    CHECK(cpu_rankfile_write(root, many, 200, path, sizeof path) && strstr(path, "rank-200-") && pl_is_file(path), "long set named by a hash: %s", path);

    /* ---- this machine, with Open MPI ---- */
    if (argc > 2 && !strcmp(argv[2], "--mpi")) {
        const CpuTopo *m = cpu_topo();
        printf("this machine: %d cores, %d CPUs%s\n", m->nCores, m->nCpus, m->smt ? " (SMT)" : "");
        int n = m->nCores >= 4 ? 2 : 1;
        short a[2] = { 0, 1 }, b[2] = { (short)(m->nCores - 2), (short)(m->nCores - 1) };
        if (n == 1) { b[0] = 0; }
        char ra[PL_PATH], rb[PL_PATH];
        CHECK(cpu_rankfile_write(root, a, n, ra, sizeof ra) && cpu_rankfile_write(root, b, n, rb, sizeof rb), "rankfiles");
        static char oa[64][200], ob[64][200];
        int na = run_mpi(ra, n, oa), nb = run_mpi(rb, n, ob);
        if (na == 0) { printf("SKIP: mpirun gave nothing (Open MPI missing?)\n"); return fails ? 1 : 77; }
        for (int r = 0; r < n; r++) {
            /* each rank's CPUs are exactly its core's threads */
            static bool want[CPU_MAX], got[CPU_MAX];
            memset(want, 0, sizeof want); memset(got, 0, sizeof got);
            for (int c = 0; c < CPU_MAX; c++) if (m->coreOf[c] == a[r]) want[c] = true;
            cpu_parse_list(oa[r], got, CPU_MAX);
            CHECK(!memcmp(want, got, sizeof want), "run A rank %d on %s, core %d", r, oa[r], a[r]);
            memset(want, 0, sizeof want); memset(got, 0, sizeof got);
            for (int c = 0; c < CPU_MAX; c++) if (m->coreOf[c] == b[r]) want[c] = true;
            cpu_parse_list(ob[r], got, CPU_MAX);
            CHECK(nb == n && !memcmp(want, got, sizeof want), "run B rank %d on %s, core %d", r, ob[r], b[r]);
        }
        CHECK(n == 1 || strcmp(oa[0], ob[0]), "two runs, different cores: %s vs %s", oa[0], ob[0]);

        /* the runner: two 4-process jobs at once get disjoint cores; their shells and every rank stay on them */
        if (m->nCores >= 8) {
            setenv("XDG_CACHE_HOME", root, 1);
            static Job ja, jb, jc;
            const char *step = "taskset -cp $$ | sed 's/.*: /shell /'; sleep 1; "
                               "mpirun -np 4 bash -c 'echo rank $OMPI_COMM_WORLD_RANK $(taskset -cp $$ | sed \"s/.*: //\")'";
            job_reset(&ja, "A"); job_add(&ja, "s", "s", step, "log.a", true); ja.procs = 4;
            job_reset(&jb, "B"); job_add(&jb, "s", "s", step, "log.b", true); jb.procs = 4;
            job_reset(&jc, "C"); job_add(&jc, "s", "s", "taskset -cp $$ | sed 's/.*: /shell /'", "log.c", true); jc.procs = 1;
            CHECK(job_start(&ja, root, "", 0) && job_start(&jb, root, "", 0) && job_start(&jc, root, "", 0), "jobs start");
            CHECK(ja.nCores == 4 && jb.nCores == 4 && jc.nCores == 0, "A and B pinned, C (serial) not: %d %d %d", ja.nCores, jb.nCores, jc.nCores);
            for (int k = 0; k < 4; k++) for (int l = 0; l < 4; l++) CHECK(ja.cores[k] != jb.cores[l], "A and B share core %d", ja.cores[k]);
            for (int w = 0; w < 600 && (ja.active || jb.active || jc.active); w++) { usleep(50000); job_poll(&ja, w); job_poll(&jb, w); job_poll(&jc, w); }
            CHECK(!ja.failed && !jb.failed && !jc.failed, "jobs ran");
            const Job *js[2] = { &ja, &jb };
            const char *lg[2] = { "log.a", "log.b" };
            static bool used[CPU_MAX];
            memset(used, 0, sizeof used);
            for (int q = 0; q < 2; q++) {
                char lp[PL_PATH]; pl_join(lp, sizeof lp, root, lg[q]);
                char *t = pl_read_file(lp, NULL);
                CHECK(t != NULL, "log %s", lg[q]);
                if (!t) continue;
                printf("%s (cores %d %d %d %d):\n%s", lg[q], js[q]->cores[0], js[q]->cores[1], js[q]->cores[2], js[q]->cores[3], t);
                char sh[256] = "";
                const char *s1 = strstr(t, "shell ");
                if (s1) sscanf(s1 + 6, "%255s", sh);
                CHECK(!strcmp(sh, js[q]->coreList), "%s shell on %s, want %s", lg[q], sh, js[q]->coreList);
                int ranks = 0;
                for (const char *r = strstr(t, "rank "); r; r = strstr(r + 5, "rank ")) {
                    int rk; char list[200];
                    if (sscanf(r, "rank %d %199s", &rk, list) != 2 || rk < 0 || rk > 3) continue;
                    ranks++;
                    static bool got[CPU_MAX]; memset(got, 0, sizeof got);
                    cpu_parse_list(list, got, CPU_MAX);
                    int core = js[q]->cores[rk];
                    for (int c = 0; c < CPU_MAX; c++) {
                        if (got[c]) { CHECK(m->coreOf[c] == core, "%s rank %d on CPU %d, not its core %d", lg[q], rk, c, core); CHECK(!used[c], "CPU %d booked twice", c); used[c] = true; }
                    }
                }
                CHECK(ranks == 4, "%s: 4 ranks reported, %d", lg[q], ranks);
                free(t);
            }
            char lc[PL_PATH]; pl_join(lc, sizeof lc, root, "log.c");
            char *t = pl_read_file(lc, NULL);
            char want[32]; snprintf(want, sizeof want, "shell 0-%d", m->nCpus - 1);
            CHECK(t && strstr(t, want), "serial job unpinned: %s", t ? t : "(no log)");
            free(t);
        }
    }

    if (fails) { printf("%d failures\n", fails); return 1; }
    printf("ok (0 failures)\n");
    return 0;
}
