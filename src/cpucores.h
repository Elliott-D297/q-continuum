/* cpucores.h -- physical cores, and giving each run its own (user request 2026-12-14: "My computer has 16 total cores.
 * Make sure when I up the number of cores, that I'm not double booking a core and assigning one task per core, not
 * logical processor").
 *
 * Linux lists logical CPUs: with SMT each core shows two (here 16 cores, 32 CPUs, siblings 0-1, 2-3, ...). Two solver
 * ranks on the two threads of one core share its floating-point units and caches and each runs at little over half
 * speed, so QC counts cores, not CPUs, and pins every run that uses more than one process to cores of its own:
 *   - the run's shell is pinned (taskset) to one thread of each of its cores, so threaded tools (CalculiX's OpenMP,
 *     snappyHexMesh, decomposePar) stay on them;
 *   - Open MPI ignores an inherited CPU set and binds from core 0 (checked with Open MPI 4.1.6: two runs at once both
 *     landed on cores 0..n-1), so the run gets a rankfile (OMPI_MCA_rmaps_rank_file_path): rank i on core i of its set.
 *     That also covers an Allrun's runParallel. Ranks past the run's core count wrap round its own cores.
 * Cores held by the app's other runs, and by any of the user's processes already pinned (a run started before the app
 * restarted), are left out. */
#ifndef CPUCORES_H
#define CPUCORES_H
#include <stdbool.h>
#include <sys/types.h>

#define CPU_MAX 1024              /* logical CPUs read */
#define CPU_RANKS 256             /* rankfile lines: ranks past a run's cores wrap round them */

typedef struct {
    int   nCpus;                  /* logical CPUs online */
    int   nCores;                 /* physical cores (Open MPI / hwloc order: by their lowest CPU) */
    short coreOf[CPU_MAX];        /* logical CPU -> core index, -1 = offline or absent */
    short first[CPU_MAX];         /* core index -> its lowest logical CPU */
    bool  smt;                    /* some core has more than one CPU */
} CpuTopo;

/* read sysRoot (normally /sys/devices/system/cpu): cpuN/online and cpuN/topology/thread_siblings_list. Without the
   topology each CPU is its own core. false when nothing was found (t then holds `fallback` single-thread cores). */
bool cpu_topo_load(CpuTopo *t, const char *sysRoot, int fallback);
const CpuTopo *cpu_topo(void);    /* this machine's, read once */

/* "0-3,8,10-11" -> set[cpu] = true; the count set (-1 on a malformed list) */
int  cpu_parse_list(const char *s, bool *set, int max);
/* mark busy[core] for the cores the user's (uid's) pinned processes under procRoot (normally /proc) may run on:
   a process whose Cpus_allowed_list is not every online CPU. Returns the cores marked. */
int  cpu_pinned_cores(const CpuTopo *t, const char *procRoot, uid_t uid, bool *busy);
/* the n lowest free cores into out; false (nothing taken) when fewer than n are free */
bool cpu_pick(const CpuTopo *t, const bool *busy, int n, short *out);
/* text for a set of cores: "16,20,24" (one thread of each, for taskset), and an Open MPI rankfile (CPU_RANKS lines,
   "rank i=localhost slot=<core>", wrapping round the cores) */
void cpu_list_text(const CpuTopo *t, const short *cores, int n, char *out, int cap);
void cpu_rankfile_text(const short *cores, int n, char *out, int cap);
/* core numbers for people, runs joined: "0-3", "4-5, 8" */
void cpu_cores_text(const short *cores, int n, char *out, int cap);
/* the rankfile for these cores, written once under cacheDir/cores/ (named by its cores, so reused); false on failure */
bool cpu_rankfile_write(const char *cacheDir, const short *cores, int n, char *path, int cap);

#endif
