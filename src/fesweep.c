/* fesweep.c -- see fesweep.h */
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "fesweep.h"
#include "fereport.h"
#include "femesh.h"

const char *const SW_WORD[SW__N] = { "load", "material", "size" };
const char *const SW_NAME[SW__N] = { "Load", "Material", "Element size" };
const char *const SQ_NAME[SQ__N] = { "Largest von Mises stress", "Largest displacement", "Least safety factor", "First natural frequency",
                                     "First buckling factor", "Highest temperature", "Peak displacement" };
const char *const SQ_UNIT[SQ__N] = { "MPa", "mm", "", "Hz", "", "K", "mm" };

void fe_sweep_dir(const char *proj, const FeSweep *w, char *out, size_t cap)
{
    char rel[128]; snprintf(rel, sizeof rel, "studies/%s", w->name);
    pl_join(out, cap, proj, rel);
}
void fe_sweep_variant(const char *proj, const FeSweep *w, int i, char *out, size_t cap)
{
    char d[PL_PATH], v[16]; fe_sweep_dir(proj, w, d, sizeof d); snprintf(v, sizeof v, "v%d", i + 1);
    pl_join(out, cap, d, v);
}

static bool copy_file(const char *from, const char *to)
{
    size_t n = 0; char *b = pl_read_file_max(from, &n, 1LL << 33);
    if (!b) return false;
    bool ok = pl_write_file(to, b, n);
    free(b);
    return ok;
}

static bool sweep_save(const char *dir, const FeSweep *w)
{
    Str o; str_init(&o);
    str_catf(&o, "# A study of the part one directory up, written by Q-Continuum: each v<k> is it with the %s changed.\nkind = %s\n",
             SW_NAME[w->kind], SW_WORD[w->kind]);
    for (int i = 0; i < w->n; i++) str_catf(&o, "value = %s\n", w->val[i]);
    char p[PL_PATH]; pl_join(p, sizeof p, dir, "sweep.ini");
    bool ok = pl_write_file(p, o.s, o.len);
    str_free(&o);
    return ok;
}

static bool sweep_load(const char *dir, FeSweep *w)
{
    memset(w, 0, sizeof *w);
    char p[PL_PATH]; pl_join(p, sizeof p, dir, "sweep.ini");
    char *t = pl_read_file(p, NULL);
    if (!t) return false;
    snprintf(w->name, sizeof w->name, "%s", pl_basename(dir));
    for (char *l = t; l && *l; ) {
        char *e = strchr(l, '\n'); if (e) *e = 0;
        char k[32] = "", v[64] = "";
        if (sscanf(l, " %31[^= ] = %63[^\n]", k, v) == 2) {
            if (!strcmp(k, "kind")) for (int i = 0; i < SW__N; i++) if (!strcmp(v, SW_WORD[i])) w->kind = i;
            if (!strcmp(k, "value") && w->n < SW_MAXV) snprintf(w->val[w->n++], sizeof w->val[0], "%s", v);
        }
        l = e ? e + 1 : NULL;
    }
    free(t);
    return w->n > 0;
}

bool fe_sweep_create(const char *proj, int kind, char vals[][64], int n, FeSweep *out, char *err, int cap)
{
    if (n < 2) { snprintf(err, (size_t)cap, "Give at least two values"); return false; }
    if (n > SW_MAXV) n = SW_MAXV;
    FeStudy s;
    if (!fe_study_load(proj, &s)) { snprintf(err, (size_t)cap, "No study.ini in %s", proj); return false; }
    memset(out, 0, sizeof *out);
    out->kind = kind; out->n = n;
    for (int i = 0; i < n; i++) snprintf(out->val[i], sizeof out->val[0], "%s", vals[i]);
    char sd[PL_PATH]; pl_join(sd, sizeof sd, proj, "studies");
    for (int k = 1; k < 1000; k++) {
        snprintf(out->name, sizeof out->name, "%s-%d", SW_WORD[kind], k);
        char d[PL_PATH]; fe_sweep_dir(proj, out, d, sizeof d);
        if (!pl_exists(d)) break;
    }
    char dir[PL_PATH]; fe_sweep_dir(proj, out, dir, sizeof dir);
    if (!pl_mkdirs(dir) || !sweep_save(dir, out)) { snprintf(err, (size_t)cap, "Could not write %s", dir); return false; }
    char part[PL_PATH], mesh[PL_PATH]; pl_join(part, sizeof part, proj, s.part); pl_join(mesh, sizeof mesh, proj, "part.qcmesh");
    for (int i = 0; i < n; i++) {
        char vd[PL_PATH], to[PL_PATH]; fe_sweep_variant(proj, out, i, vd, sizeof vd);
        if (!pl_mkdirs(vd)) { snprintf(err, (size_t)cap, "Could not make %s", vd); return false; }
        pl_join(to, sizeof to, vd, s.part);
        if (!copy_file(part, to)) { snprintf(err, (size_t)cap, "Could not copy %s", s.part); return false; }
        FeStudy v = s;
        double x = atof(vals[i]);
        if (kind == SW_LOAD) for (int j = 0; j < v.nLoad; j++) v.load[j].value *= x;
        else if (kind == SW_MATERIAL) { snprintf(v.material, sizeof v.material, "%s", vals[i]); v.custom = false; }
        else if (kind == SW_SIZE) v.size = x;
        if (kind != SW_SIZE && pl_is_file(mesh)) {             /* the same mesh: its face names are the study's */
            pl_join(to, sizeof to, vd, "part.qcmesh"); copy_file(mesh, to);
            char kp[PL_PATH], kd[PL_PATH]; pl_join(kd, sizeof kd, vd, ".qc-mesh"); pl_mkdirs(kd);
            pl_join(kp, sizeof kp, proj, ".qc-mesh/mesh.key");
            char kt[PL_PATH]; pl_join(kt, sizeof kt, kd, "mesh.key");
            if (pl_is_file(kp)) copy_file(kp, kt);
            else { char key[400]; snprintf(key, sizeof key, "size %g order %d scale %g part %s refine %d\n", v.size, v.order, v.scale, v.part, v.nRef); pl_write_file(kt, key, strlen(key)); }
        }
        char cd[PL_PATH]; pl_join(cd, sizeof cd, proj, "cfd");              /* plan B9: the CFD samples a load or temperature uses */
        NameList cl = { 0 };
        if (pl_is_dir(cd) && pl_list_dir(cd, &cl, false, true) > 0) {
            char vcd[PL_PATH]; pl_join(vcd, sizeof vcd, vd, "cfd"); pl_mkdirs(vcd);
            for (int k = 0; k < cl.n; k++) { char a[PL_PATH], b[PL_PATH]; pl_join(a, sizeof a, cd, cl.names[k]); pl_join(b, sizeof b, vcd, cl.names[k]); copy_file(a, b); }
        }
        names_free(&cl);
        if (!fe_study_save(vd, &v)) { snprintf(err, (size_t)cap, "Could not write %s/study.ini", vd); return false; }
    }
    return true;
}

static int cmp_sweep(const void *a, const void *b) { return strcmp(((const FeSweep *)a)->name, ((const FeSweep *)b)->name); }
int fe_sweep_list(const char *proj, FeSweep *out, int max)
{
    char sd[PL_PATH]; pl_join(sd, sizeof sd, proj, "studies");
    DIR *d = opendir(sd);
    if (!d) return 0;
    int n = 0; struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        if (e->d_name[0] == '.') continue;
        char p[PL_PATH]; pl_join(p, sizeof p, sd, e->d_name);
        if (pl_is_dir(p) && sweep_load(p, &out[n])) n++;
    }
    closedir(d);
    qsort(out, (size_t)n, sizeof *out, cmp_sweep);
    return n;
}

bool fe_sweep_delete(const char *proj, const FeSweep *w)
{
    char d[PL_PATH]; fe_sweep_dir(proj, w, d, sizeof d);
    if (!strstr(d, "/studies/")) return false;                 /* only ever a sweep's own folder */
    pl_remove_tree(d);
    return !pl_exists(d);
}

bool fe_sweep_result(const char *vdir, FeSweepRes *r)
{
    memset(r, 0, sizeof *r);
    for (int k = 0; k < SQ__N; k++) r->q[k] = NAN;
    char lp[PL_PATH]; pl_join(lp, sizeof lp, vdir, "log.calculix.study");
    char *log = pl_read_file(lp, NULL);
    if (log && strstr(log, "*ERROR")) r->failed = true;
    free(log);
    FeStudy s; char mp[PL_PATH], fp[PL_PATH];
    pl_join(mp, sizeof mp, vdir, "part.qcmesh"); pl_join(fp, sizeof fp, vdir, "study.frd");
    if (!fe_study_load(vdir, &s) || !pl_is_file(mp) || !pl_is_file(fp) || r->failed) return false;
    FeMesh m; char err[200];
    if (!femesh_load(mp, &m, err, sizeof err)) return false;
    FeReport rp;
    bool ok = fe_report_make(vdir, &s, &m, &rp);
    r->nodes = m.n; r->elems = m.ne;
    femesh_free(&m);
    if (!ok) return false;
    r->done = true;
    if (rp.hasS && !rp.nModes && !rp.nBuck) { r->q[SQ_VM] = rp.vmMax; if (rp.sfMin > 0) r->q[SQ_SF] = rp.sfMin; }
    if (rp.hasU && !rp.hasPeak && !rp.nModes && !rp.nBuck) r->q[SQ_U] = rp.uMax;
    if (rp.nModes) r->q[SQ_F1] = rp.hz[0];
    if (rp.nBuck) r->q[SQ_BF] = rp.bf[0];
    if (rp.hasT) r->q[SQ_TMAX] = rp.tMax;
    if (rp.hasPeak) r->q[SQ_PEAK] = rp.peakU;
    return true;
}

double fe_sweep_x(const FeSweep *w, int i) { return w->kind == SW_MATERIAL ? i + 1 : atof(w->val[i]); }
