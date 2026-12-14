/* cpucores.c -- physical cores and per-run core sets; see cpucores.h */
#define _DEFAULT_SOURCE
#include "cpucores.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "pl_util.h"

int cpu_parse_list(const char *s, bool *set, int max)
{
    int n = 0;
    while (s && *s) {
        while (*s == ' ' || *s == '\t' || *s == ',' || *s == '\n') s++;
        if (!*s) break;
        if (!isdigit((unsigned char)*s)) return -1;
        char *e; long a = strtol(s, &e, 10), b = a;
        s = e;
        if (*s == '-') { s++; if (!isdigit((unsigned char)*s)) return -1; b = strtol(s, &e, 10); s = e; }
        if (b < a) return -1;
        for (long i = a; i <= b; i++) if (i >= 0 && i < max && !set[i]) { set[i] = true; n++; }
        if (*s && *s != ',' && *s != '\n' && *s != ' ') return -1;
    }
    return n;
}

static bool read_small(const char *path, char *buf, int cap)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    size_t n = fread(buf, 1, (size_t)cap - 1, f);
    fclose(f);
    buf[n] = 0;
    return true;
}

bool cpu_topo_load(CpuTopo *t, const char *sysRoot, int fallback)
{
    memset(t, 0, sizeof *t);
    for (int i = 0; i < CPU_MAX; i++) t->coreOf[i] = -1;
    static short rep[CPU_MAX];                       /* each CPU's representative: the lowest CPU of its core */
    int maxCpu = 0, gap = 0;
    for (int c = 0; c < CPU_MAX && gap < 64; c++) {
        char p[PL_PATH], b[512];
        rep[c] = -1;
        snprintf(p, sizeof p, "%s/cpu%d", sysRoot, c);
        if (!pl_is_dir(p)) { gap++; continue; }
        gap = 0;
        snprintf(p, sizeof p, "%s/cpu%d/online", sysRoot, c);
        if (read_small(p, b, sizeof b) && atoi(b) == 0) continue;   /* offline (cpu0 has no online file) */
        rep[c] = (short)c;
        snprintf(p, sizeof p, "%s/cpu%d/topology/thread_siblings_list", sysRoot, c);
        if (read_small(p, b, sizeof b)) {
            static bool sib[CPU_MAX];
            memset(sib, 0, sizeof sib);
            if (cpu_parse_list(b, sib, CPU_MAX) > 0) for (int k = 0; k < CPU_MAX; k++) if (sib[k]) { rep[c] = (short)k; break; }
        }
        t->nCpus++;
        maxCpu = c + 1;
    }
    if (!t->nCpus) {                                 /* no sysfs: single-thread cores */
        int n = fallback > 0 ? fallback : 1;
        if (n > CPU_MAX) n = CPU_MAX;
        for (int i = 0; i < n; i++) { t->coreOf[i] = (short)i; t->first[i] = (short)i; }
        t->nCpus = t->nCores = n;
        return false;
    }
    /* cores in order of their representative, which is how hwloc (and so Open MPI's rankfile slots) numbers them */
    for (int r = 0; r < maxCpu; r++) {
        bool used = false;
        for (int c = 0; c < maxCpu; c++) if (rep[c] == r) { used = true; break; }
        if (!used) continue;
        int core = t->nCores++;
        t->first[core] = -1;
        int members = 0;
        for (int c = 0; c < maxCpu; c++) if (rep[c] == r) { t->coreOf[c] = (short)core; if (t->first[core] < 0) t->first[core] = (short)c; members++; }
        if (members > 1) t->smt = true;
    }
    return true;
}

const CpuTopo *cpu_topo(void)
{
    static CpuTopo t; static bool done;
    if (!done) {
        long n = sysconf(_SC_NPROCESSORS_ONLN);
        cpu_topo_load(&t, "/sys/devices/system/cpu", n > 0 ? (int)n : 1);
        done = true;
    }
    return &t;
}

int cpu_pinned_cores(const CpuTopo *t, const char *procRoot, uid_t uid, bool *busy)
{
    DIR *d = opendir(procRoot);
    if (!d) return 0;
    int marked = 0;
    static bool set[CPU_MAX];
    struct dirent *de;
    while ((de = readdir(d))) {
        if (!isdigit((unsigned char)de->d_name[0])) continue;
        char p[PL_PATH], b[4096];
        snprintf(p, sizeof p, "%s/%s/status", procRoot, de->d_name);
        if (!read_small(p, b, sizeof b)) continue;
        const char *u = strstr(b, "\nUid:");
        if (!u || (uid_t)strtoul(u + 5, NULL, 10) != uid) continue;
        const char *a = strstr(b, "\nCpus_allowed_list:");
        if (!a) continue;
        a += 19;
        char list[1024]; int k = 0;
        while (*a && *a != '\n' && k < (int)sizeof list - 1) list[k++] = *a++;
        list[k] = 0;
        memset(set, 0, sizeof set);
        if (cpu_parse_list(list, set, CPU_MAX) <= 0) continue;
        bool all = true;
        for (int c = 0; c < CPU_MAX; c++) if (t->coreOf[c] >= 0 && !set[c]) { all = false; break; }
        if (all) continue;                                   /* not pinned */
        for (int c = 0; c < CPU_MAX; c++) if (set[c] && t->coreOf[c] >= 0 && !busy[t->coreOf[c]]) { busy[t->coreOf[c]] = true; marked++; }
    }
    closedir(d);
    return marked;
}

bool cpu_pick(const CpuTopo *t, const bool *busy, int n, short *out)
{
    if (n < 1) return false;
    int k = 0;
    for (int c = 0; c < t->nCores && k < n; c++) if (!busy[c]) out[k++] = (short)c;
    return k == n;
}

void cpu_list_text(const CpuTopo *t, const short *cores, int n, char *out, int cap)
{
    int len = 0;
    out[0] = 0;
    for (int i = 0; i < n && len < cap - 1; i++) {
        int w = snprintf(out + len, (size_t)(cap - len), "%s%d", i ? "," : "", t->first[cores[i]]);
        if (w < 0 || w >= cap - len) { out[len] = 0; break; }
        len += w;
    }
}

void cpu_rankfile_text(const short *cores, int n, char *out, int cap)
{
    int len = 0;
    out[0] = 0;
    if (n < 1) return;
    for (int r = 0; r < CPU_RANKS && len < cap - 1; r++) {
        int w = snprintf(out + len, (size_t)(cap - len), "rank %d=localhost slot=%d\n", r, cores[r % n]);
        if (w < 0 || w >= cap - len) { out[len] = 0; break; }
        len += w;
    }
}

bool cpu_rankfile_write(const char *cacheDir, const short *cores, int n, char *path, int cap)
{
    if (n < 1) return false;
    char dir[PL_PATH]; pl_join(dir, sizeof dir, cacheDir, "cores");
    if (!pl_is_dir(dir) && !pl_mkdirs(dir)) return false;
    char abs[PL_PATH];                                    /* absolute: the run's steps cd into the case */
    if (realpath(dir, abs)) pl_strlcpy(dir, abs, sizeof dir);
    char name[2048] = "rank";
    int len = 4;
    for (int i = 0; i < n && len < (int)sizeof name - 16; i++) len += snprintf(name + len, sizeof name - (size_t)len, "-%d", cores[i]);
    if (len >= 200) {                                        /* long sets: named by a hash of the cores (FNV-1a) */
        unsigned h = 2166136261u;
        for (int i = 0; i < n; i++) { h ^= (unsigned)cores[i] & 0xffffu; h *= 16777619u; }
        snprintf(name, sizeof name, "rank-%d-%08x", n, h);
    }
    if (!pl_fmt(path, (size_t)cap, "%s/%s.txt", dir, name)) return false;
    static char text[CPU_RANKS * 40];
    cpu_rankfile_text(cores, n, text, sizeof text);
    char *old = pl_read_file(path, NULL);
    bool same = old && !strcmp(old, text);
    free(old);
    return same || pl_write_file(path, text, strlen(text));
}

void cpu_cores_text(const short *cores, int n, char *out, int cap)
{
    int len = 0;
    out[0] = 0;
    for (int i = 0; i < n && len < cap - 1;) {
        int j = i;
        while (j + 1 < n && cores[j + 1] == cores[j] + 1) j++;
        int w = j > i ? snprintf(out + len, (size_t)(cap - len), "%s%d-%d", i ? ", " : "", cores[i], cores[j])
                      : snprintf(out + len, (size_t)(cap - len), "%s%d", i ? ", " : "", cores[i]);
        if (w < 0 || w >= cap - len) { out[len] = 0; break; }
        len += w;
        i = j + 1;
    }
}
