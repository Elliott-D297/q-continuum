/* fecfd.c -- see fecfd.h */
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "fecfd.h"
#include "viz.h"
#include "simsetup.h"
#include "pl_util.h"

/* the latest time folder (a number, not 0) */
static bool latest_time(const char *casePath, char *out, size_t cap)
{
    DIR *d = opendir(casePath);
    if (!d) return false;
    double best = -1; struct dirent *e;
    while ((e = readdir(d))) {
        char *end; double t = strtod(e->d_name, &end);
        if (end == e->d_name || *end) continue;
        char p[PL_PATH]; pl_join(p, sizeof p, casePath, e->d_name);
        if (!pl_is_dir(p)) continue;
        if (t > best && strlen(e->d_name) < cap) { best = t; memcpy(out, e->d_name, strlen(e->d_name) + 1); }
    }
    closedir(d);
    return best >= 0;
}

static bool wanted(const char *patches, const char *name, const char *type)
{
    if (!patches || !*patches) return !strcmp(type, "wall");
    char b[512]; snprintf(b, sizeof b, "%s", patches);
    for (char *t = strtok(b, " ,;"); t; t = strtok(NULL, " ,;")) if (!strcmp(t, name)) return true;
    return false;
}

bool fe_cfd_import(const char *casePath, const char *field, const char *time, const char *patches, double rho, double mmPerUnit,
                   double ref, const char *outCsv, FeCfdInfo *info, char *err, int cap)
{
    memset(info, 0, sizeof *info);
    bool isP = !strcmp(field, "p");
    if (time && *time) snprintf(info->time, sizeof info->time, "%s", time);
    else if (!latest_time(casePath, info->time, sizeof info->time)) { snprintf(err, (size_t)cap, "No results in %s: run the CFD case first", casePath); return false; }
    char pm[PL_PATH]; pl_join(pm, sizeof pm, casePath, "constant/polyMesh");
    VzMesh m;
    if (!vz_mesh_load(&m, pm)) { snprintf(err, (size_t)cap, "%s", m.err); return false; }
    VzField f;
    if (!vz_field_load(&f, &m, casePath, info->time, field) || f.nc != 1) {
        snprintf(err, (size_t)cap, "No %s at time %s in %s", field, info->time, pl_basename(casePath));
        vz_mesh_free(&m); return false;
    }
    info->kinematic = isP && strstr(f.dims, "[0 2 -2") != NULL;
    if (info->kinematic) {
        if (rho <= 0) { SimSetup ss; rho = sim_load(casePath, &ss, 0) && ss.rho > 0 ? ss.rho : 1.204; }
        info->rho = rho;
    } else info->rho = 1;
    Str o; str_init(&o);
    str_catf(&o, "# %s from %s at time %s, sampled at its patch faces by Q-Continuum: x y z (mm), %s\n", isP ? "Pressure" : "Temperature",
             casePath, info->time, isP ? "pressure (MPa, gauge)" : "temperature (K)");
    info->lo = 1e300; info->hi = -1e300;
    for (int p = 0; p < m.nPatch; p++) {
        if (!wanted(patches, m.patch[p].name, m.patch[p].type)) continue;
        if (info->nPatch < 16) snprintf(info->patch[info->nPatch++], sizeof info->patch[0], "%s", m.patch[p].name);
        for (long fa = m.patch[p].start; fa < m.patch[p].start + m.patch[p].nFaces; fa++) {
            double v = vz_bnd(&f, VQ_VALUE, fa - m.nInternal);
            if (isnan(v)) continue;
            if (isP) {
                double pa = v * (info->kinematic ? rho : 1) - ref;
                for (int k = 0; k < 3; k++) info->force[k] += pa * m.fArea[3 * fa + k];   /* the face's area vector points out of the fluid */
                v = pa * 1e-6;                                                           /* Pa -> MPa */
            }
            const double *c = &m.fCtr[3 * fa];
            str_catf(&o, "%.9g %.9g %.9g %.9g\n", c[0] * mmPerUnit, c[1] * mmPerUnit, c[2] * mmPerUnit, v);
            info->lo = fmin(info->lo, v); info->hi = fmax(info->hi, v);
            info->n++;
        }
    }
    vz_field_free(&f); vz_mesh_free(&m);
    if (!info->n) { str_free(&o); snprintf(err, (size_t)cap, patches && *patches ? "None of the patches %s is in the case" : "The case has no wall patches", patches); return false; }
    char dir[PL_PATH]; pl_dirname(dir, sizeof dir, outCsv); pl_mkdirs(dir);
    bool ok = pl_write_file(outCsv, o.s, o.len);
    str_free(&o);
    if (!ok) { snprintf(err, (size_t)cap, "Could not write %s", outCsv); return false; }
    return true;
}

void fe_cloud_free(FeCloud *c) { free(c->x); free(c->v); free(c->gOff); free(c->gIdx); memset(c, 0, sizeof *c); }

bool fe_cloud_load(const char *csv, FeCloud *c)
{
    memset(c, 0, sizeof *c);
    char *t = pl_read_file(csv, NULL);
    if (!t) return false;
    long cap = 1024;
    c->x = calloc(3 * (size_t)cap, sizeof(double)); c->v = calloc((size_t)cap, sizeof(double));   /* zeroed: the analyzer can't tie n to the writes */
    for (char *l = t; l && *l && c->x && c->v; ) {
        char *e = strchr(l, '\n'); if (e) *e = 0;
        double a, b, d, v;
        if (*l != '#' && sscanf(l, "%lf %lf %lf %lf", &a, &b, &d, &v) == 4) {
            if (c->n == cap) {
                cap *= 2;
                double *nx = realloc(c->x, sizeof(double) * 3 * (size_t)cap);
                if (!nx) { free(t); fe_cloud_free(c); return false; }
                c->x = nx;
                double *nv = realloc(c->v, sizeof(double) * (size_t)cap);
                if (!nv) { free(t); fe_cloud_free(c); return false; }
                c->v = nv;
            }
            c->x[3 * c->n] = a; c->x[3 * c->n + 1] = b; c->x[3 * c->n + 2] = d; c->v[c->n] = v; c->n++;
        }
        l = e ? e + 1 : NULL;
    }
    free(t);
    if (!c->n || !c->x || !c->v) { fe_cloud_free(c); return false; }
    for (int k = 0; k < 3; k++) { c->lo[k] = 1e300; c->hi[k] = -1e300; }
    for (long i = 0; i < c->n; i++) for (int k = 0; k < 3; k++) { c->lo[k] = fmin(c->lo[k], c->x[3 * i + k]); c->hi[k] = fmax(c->hi[k], c->x[3 * i + k]); }
    /* a grid of about 4 samples a bin */
    double L[3], vol = 1; int nz = 0;
    for (int k = 0; k < 3; k++) { L[k] = c->hi[k] - c->lo[k]; if (L[k] > 0) { vol *= L[k]; nz++; } }
    c->h = nz ? pow(vol / fmax(1, c->n / 4.0), 1.0 / nz) : 1;
    if (!(c->h > 0)) c->h = 1;
    long nb = 1;
    for (int k = 0; k < 3; k++) { c->gn[k] = (int)fmin(200, fmax(1, ceil(L[k] / c->h))); nb *= c->gn[k]; }
    c->gOff = calloc((size_t)nb + 1, sizeof(long)); c->gIdx = malloc(sizeof(long) * (size_t)c->n);
    long *fill = calloc((size_t)nb, sizeof(long)), *bin = malloc(sizeof(long) * (size_t)c->n);
    if (!c->gOff || !c->gIdx || !fill || !bin) { free(fill); free(bin); fe_cloud_free(c); return false; }
    for (long i = 0; i < c->n; i++) {
        int ix[3];
        for (int k = 0; k < 3; k++) { ix[k] = L[k] > 0 ? (int)((c->x[3 * i + k] - c->lo[k]) / L[k] * c->gn[k]) : 0; if (ix[k] >= c->gn[k]) ix[k] = c->gn[k] - 1; if (ix[k] < 0) ix[k] = 0; }
        bin[i] = ((long)ix[2] * c->gn[1] + ix[1]) * c->gn[0] + ix[0];
        c->gOff[bin[i] + 1]++;
    }
    for (long b = 0; b < nb; b++) c->gOff[b + 1] += c->gOff[b];
    for (long i = 0; i < c->n; i++) c->gIdx[c->gOff[bin[i]] + fill[bin[i]]++] = i;
    free(fill); free(bin);
    return true;
}

static long nearest(const FeCloud *c, const double x[3], double *dist);
double fe_cloud_nearest(const FeCloud *c, const double x[3], double *dist)
{
    long i = nearest(c, x, dist);
    return i >= 0 ? c->v[i] : NAN;
}
long fe_cloud_nearest_i(const FeCloud *c, const double x[3]) { return nearest(c, x, NULL); }
static long nearest(const FeCloud *c, const double x[3], double *dist)
{
    if (!c || !c->n) { if (dist) *dist = INFINITY; return -1; }
    int ix[3];
    for (int k = 0; k < 3; k++) {
        double L = c->hi[k] - c->lo[k];
        ix[k] = L > 0 ? (int)floor((x[k] - c->lo[k]) / L * c->gn[k]) : 0;
        if (ix[k] < 0) ix[k] = 0;
        if (ix[k] >= c->gn[k]) ix[k] = c->gn[k] - 1;
    }
    long best = -1; double bd = INFINITY;
    int maxR = c->gn[0] > c->gn[1] ? c->gn[0] : c->gn[1]; if (c->gn[2] > maxR) maxR = c->gn[2];
    for (int r = 0; r <= maxR; r++) {
        /* the shell of bins at Chebyshev distance r; stop once a point found is nearer than the shell can hold */
        for (int a = ix[0] - r; a <= ix[0] + r; a++) for (int b = ix[1] - r; b <= ix[1] + r; b++) for (int d = ix[2] - r; d <= ix[2] + r; d++) {
            if (a < 0 || b < 0 || d < 0 || a >= c->gn[0] || b >= c->gn[1] || d >= c->gn[2]) continue;
            if (abs(a - ix[0]) != r && abs(b - ix[1]) != r && abs(d - ix[2]) != r) continue;
            long bin = ((long)d * c->gn[1] + b) * c->gn[0] + a;
            for (long q = c->gOff[bin]; q < c->gOff[bin + 1]; q++) {
                long i = c->gIdx[q];
                double dx = c->x[3 * i] - x[0], dy = c->x[3 * i + 1] - x[1], dz = c->x[3 * i + 2] - x[2], dd = dx * dx + dy * dy + dz * dz;
                if (dd < bd) { bd = dd; best = i; }
            }
        }
        double binMin = INFINITY; for (int k = 0; k < 3; k++) { double L = c->hi[k] - c->lo[k]; if (L > 0) binMin = fmin(binMin, L / c->gn[k]); }
        if (best >= 0 && (isinf(binMin) || sqrt(bd) <= r * binMin)) break;
    }
    if (dist) *dist = best >= 0 ? sqrt(bd) : INFINITY;
    return best;
}

const FeCloud *fe_cloud_get(const char *csv)
{
    static struct { char path[PL_PATH]; long long sig; FeCloud c; bool ok; } C[4];
    static int next;
    struct stat st; long long sig = stat(csv, &st) ? 0 : (long long)st.st_mtime * 1000003LL + st.st_size;
    for (int i = 0; i < 4; i++) if (!strcmp(C[i].path, csv) && C[i].sig == sig) return C[i].ok ? &C[i].c : NULL;
    int k = next++ % 4;
    if (C[k].ok) fe_cloud_free(&C[k].c);
    snprintf(C[k].path, sizeof C[k].path, "%s", csv); C[k].sig = sig;
    C[k].ok = sig && fe_cloud_load(csv, &C[k].c);
    return C[k].ok ? &C[k].c : NULL;
}
