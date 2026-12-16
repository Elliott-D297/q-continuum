/* layercheck.c -- the prism layers that really stand on each wall face, where they are missing and why (layercheck.h) */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "layercheck.h"
#include "xsection.h"
#include "pl_util.h"

const char *const LC_PLACE[LC__PLACES] = { "At sharp corners", "Next to openings", "Where the cell size steps", "Plain wall" };

void lc_free(LayerCheck *r)
{
    free(r->layers); free(r->place_of); free(r->cellLayer); free(r->patch_of); free(r->firstH); free(r->faceA);
    memset(r, 0, sizeof *r);
}

/* ---- snappy's log */
bool lc_log_asked(const char *log, const char *patch, long faces, int *asked)
{
    if (!log) return false;
    size_t L = strlen(patch);
    for (const char *h = log; (h = strstr(h, "\npatch ")); h++) {
        const char *p = strstr(h, "\n-----");              /* the rows start after the dashes */
        if (!p || p - h > 400) continue;
        p = strchr(p + 1, '\n');
        while (p) {
            p++;                                           /* past the line's end: the next row */
            if (!*p || *p == '\n' || *p == '\r') break;
            long f; int n;
            if (!strncmp(p, patch, L) && p[L] == ' ' && sscanf(p + L, " %ld %d", &f, &n) == 2 && f == faces && n >= 0) { *asked = n; return true; }
            p = strchr(p, '\n');
        }
    }
    return false;
}

long lc_log_first_try(const char *log, char *what, int cap)
{
    if (cap > 0) what[0] = 0;
    const char *p = log ? strstr(log, "Checking mesh with layer") : NULL;
    if (p) p = strstr(p, "Checking faces in error");
    if (p) p = strchr(p, '\n');
    long best = 0;
    while (p) {
        p++;
        if (!*p) break;
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char line[256]; if (n >= sizeof line) n = sizeof line - 1;
        memcpy(line, p, n); line[n] = 0;
        char *colon = strrchr(line, ':');
        if (!colon || line[0] != ' ') break;
        long k = strtol(colon + 1, NULL, 10);
        if (k > best) {
            static const char *const W[] = { "determinant", "pyramid", "tet quality", "non-orthogonality", "weights", "volume ratio", "skewness", "twist", "concavity" };
            best = k;
            snprintf(what, (size_t)cap, "other");
            for (size_t i = 0; i < sizeof W / sizeof W[0]; i++) if (strstr(line, W[i])) { snprintf(what, (size_t)cap, "%s", W[i]); break; }
        }
        p = e;
    }
    return best;
}

/* ---- the mesh */
typedef struct {
    double *pt; long np, nf, nOwn, nNei, nCells; long *off, *idx, *own, *nei;
    int nb; FrPatch b[LC_MAX_PATCHES];
    long *cstart, *cface;                   /* each cell's faces */
} Msh;

static void msh_free(Msh *m) { free(m->pt); free(m->off); free(m->idx); free(m->own); free(m->nei); free(m->cstart); free(m->cface); }

static bool msh_load(Msh *m, const char *casePath, char *err, size_t cap)
{
    char d[PL_PATH], p[PL_PATH];
    memset(m, 0, sizeof *m);
    pl_join(d, sizeof d, casePath, "constant/polyMesh");
    pl_join(p, sizeof p, d, "boundary"); m->nb = fr_boundary(p, m->b, LC_MAX_PATCHES);
    if (m->nb <= 0) { snprintf(err, cap, "No mesh yet, or its files are compressed."); return false; }
    pl_join(p, sizeof p, d, "points"); m->pt = fr_points(p, &m->np);
    pl_join(p, sizeof p, d, "faces"); bool f = m->pt && fr_faces(p, &m->off, &m->idx, &m->nf);
    pl_join(p, sizeof p, d, "owner"); m->own = f ? fr_labels(p, &m->nOwn) : NULL;
    pl_join(p, sizeof p, d, "neighbour"); m->nei = m->own ? fr_labels(p, &m->nNei) : NULL;
    if (!m->own || m->nOwn != m->nf || m->nNei > m->nf || (!m->nei && m->nNei)) { snprintf(err, cap, "The mesh files could not be read."); return false; }
    for (long i = 0; i < m->nf; i++) {
        if (m->own[i] < 0) { snprintf(err, cap, "The mesh files could not be read."); return false; }
        if (m->own[i] >= m->nCells) m->nCells = m->own[i] + 1;
    }
    for (long i = 0; i < m->nNei; i++) {                   /* the last cell may own no face: it is only a neighbour then */
        if (m->nei[i] < 0 || m->nei[i] >= m->nf) { snprintf(err, cap, "The mesh files don't belong together."); return false; }
        if (m->nei[i] >= m->nCells) m->nCells = m->nei[i] + 1;
    }
    for (long i = 0; i < m->off[m->nf]; i++) if (m->idx[i] < 0 || m->idx[i] >= m->np) { snprintf(err, cap, "The mesh files don't belong together."); return false; }
    for (int i = 0; i < m->nb; i++) if (m->b[i].start < m->nNei || m->b[i].start + m->b[i].nFaces > m->nf) { snprintf(err, cap, "The mesh files don't belong together."); return false; }
    m->cstart = calloc((size_t)m->nCells + 1, sizeof(long));
    m->cface = malloc(sizeof(long) * (size_t)(m->nf + m->nNei + 1));
    if (!m->cstart || !m->cface) { snprintf(err, cap, "Not enough memory to read the mesh."); return false; }
    for (long i = 0; i < m->nf; i++) m->cstart[m->own[i] + 1]++;
    for (long i = 0; i < m->nNei; i++) m->cstart[m->nei[i] + 1]++;
    for (long c = 0; c < m->nCells; c++) m->cstart[c + 1] += m->cstart[c];
    long *at = malloc(sizeof(long) * (size_t)(m->nCells + 1));
    if (!at) { snprintf(err, cap, "Not enough memory to read the mesh."); return false; }
    memcpy(at, m->cstart, sizeof(long) * (size_t)(m->nCells + 1));
    for (long i = 0; i < m->nf; i++) { m->cface[at[m->own[i]]++] = i; if (i < m->nNei) m->cface[at[m->nei[i]]++] = i; }
    free(at);
    return true;
}

/* a face's centre (its points' mean), unit normal and area */
static double face_geo(const Msh *m, long f, double c[3], double n[3])
{
    long a = m->off[f], z = m->off[f + 1];
    c[0] = c[1] = c[2] = n[0] = n[1] = n[2] = 0;
    for (long k = a; k < z; k++) for (int q = 0; q < 3; q++) c[q] += m->pt[m->idx[k] * 3 + q] / (double)(z - a);
    for (long k = a; k < z; k++) {
        double p[3], s[3];
        for (int q = 0; q < 3; q++) { p[q] = m->pt[m->idx[k] * 3 + q] - c[q]; s[q] = m->pt[m->idx[k + 1 < z ? k + 1 : a] * 3 + q] - c[q]; }
        n[0] += (p[1] * s[2] - p[2] * s[1]) / 2; n[1] += (p[2] * s[0] - p[0] * s[2]) / 2; n[2] += (p[0] * s[1] - p[1] * s[0]) / 2;
    }
    double A = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (A > 0) for (int q = 0; q < 3; q++) n[q] /= A;
    return A;
}

static int shared(const Msh *m, long f, long g)
{
    int s = 0;
    for (long i = m->off[f]; i < m->off[f + 1]; i++) for (long j = m->off[g]; j < m->off[g + 1]; j++) if (m->idx[i] == m->idx[j]) s++;
    return s;
}

/* the face of cell c across from its face f: the one sharing the fewest points with it (none, in a whole layer cell; where
   the layers taper off it is pinched to f at an edge), and of those the most parallel; none turned from f by more than
   minPar's angle (its cosine). *h: the distance between them. Layers are walked with 0.8: on the user's manifold that
   counts each of snappy's 263136 added cells once, while 0.35 stepped sideways into a neighbour's stack here and there */
static long opposite(const Msh *m, long c, long f, double minPar, double *h)
{
    double cf[3], nf[3], best = -1; long g = -1; int bs = 1 << 20;
    face_geo(m, f, cf, nf);
    *h = 0;
    for (long k = m->cstart[c]; k < m->cstart[c + 1]; k++) {
        long q = m->cface[k];
        if (q == f) continue;
        double cq[3], nq[3];
        face_geo(m, q, cq, nq);
        double par = fabs(nf[0] * nq[0] + nf[1] * nq[1] + nf[2] * nq[2]);
        if (par < minPar) continue;                        /* a side, whatever it shares */
        int s = shared(m, f, q);
        if (s < bs || (s == bs && par > best)) {
            bs = s; best = par; g = q;
            *h = fabs((cq[0] - cf[0]) * nf[0] + (cq[1] - cf[1]) * nf[1] + (cq[2] - cf[2]) * nf[2]);
        }
    }
    return g;
}

static long across(const Msh *m, long g, long c) { return g >= m->nNei ? -1 : m->own[g] == c ? m->nei[g] : m->own[g]; }

typedef struct { long a, b, f; } Edge;
static int edge_cmp(const void *x, const void *y)
{
    const Edge *a = x, *b = y;
    return a->a != b->a ? (a->a > b->a) - (a->a < b->a) : a->b != b->b ? (a->b > b->b) - (a->b < b->b) : (a->f > b->f) - (a->f < b->f);
}
static int dbl_cmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

static long log_cells_of(const char *log, const char *key)
{
    const char *l = NULL;
    for (const char *p = log; p && (p = strstr(p, key)); p++) l = p;
    l = l ? strstr(l, "cells:") : NULL;
    return l ? strtol(l + 6, NULL, 10) : 0;
}

/* walk the wall's layers: cells[] from the wall, up to cap; by: the layer cells, or NULL by shape */
#define RUN_MAX 64
static int run(const Msh *m, long f, const unsigned char *by, double side, long *cells, double *h)
{
    int n = 0;
    long c = m->own[f], g = f;
    double hh[RUN_MAX];
    while (c >= 0 && n < RUN_MAX) {
        if (by && !by[c]) break;
        double t; long o = opposite(m, c, g, 0.8, &t);
        if (o < 0) { if (by) { cells[n] = c; h[n++] = 0; } break; }
        if (!by) {                                         /* flat, and growing no faster than layers do */
            if (t > 0.7 * side || (n > 0 && (t > 2.2 * hh[n - 1] || t < 0.5 * hh[n - 1]))) break;
        }
        cells[n] = c; hh[n] = h[n] = t; n++;
        long nx = across(m, o, c);
        if (nx < 0) break;
        for (int k = 0; k < n; k++) if (cells[k] == nx) { nx = -1; break; }
        c = nx; g = o;
    }
    /* by shape: cells all one height are a uniform mesh squashed or sheared, not layers; a single one has to be clearly flat */
    if (!by && (n == 1 ? h[0] > 0.4 * side : n > 1 && h[n - 1] < 1.05 * h[0])) n = 0;
    return n;
}

/* a cellSet's labels: OpenFOAM writes them as text whatever the header's format says */
static long *set_labels(const char *path, long *n)
{
    char *t = pl_read_file(path, NULL), *q = t ? strstr(t, "FoamFile") : NULL;
    long *v = NULL; *n = 0;
    if (q) q = strchr(q, '}');
    for (q = q ? q + 1 : NULL; q && *q; ) {                /* past the comment line */
        while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t') q++;
        if (q[0] == '/' && q[1] == '/') { q = strchr(q, '\n'); continue; }
        break;
    }
    char *e; long k = q ? strtol(q, &e, 10) : 0;
    if (k > 0 && (q = strchr(e, '(')) && (v = malloc(sizeof(long) * (size_t)k))) {
        q++;
        for (long i = 0; i < k; i++) { v[i] = strtol(q, &e, 10); if (e == q) { free(v); v = NULL; break; } q = e; }
    }
    free(t);
    if (v) *n = k;
    return v;
}

/* which cells are layers, from snappy: its own set, or (serial) those past the snapped mesh's; NULL when neither fits this mesh */
static unsigned char *layer_cells(const char *casePath, const Msh *m, const char *log, int *source)
{
    long after = log_cells_of(log, "Layer mesh"), kept = 0;
    if (after != m->nCells) return NULL;                   /* the mesh was changed since (extruded, mirrored, another one) */
    unsigned char *by = NULL;
    char p[PL_PATH]; pl_join(p, sizeof p, casePath, "constant/polyMesh/sets/addedCells");
    long n = 0, *s = pl_is_file(p) ? set_labels(p, &n) : NULL;
    if (s && n > 0) {
        by = calloc((size_t)m->nCells, 1);
        bool ok = by != NULL;
        for (long i = 0; ok && i < n; i++) { if (s[i] < 0 || s[i] >= m->nCells) ok = false; else by[s[i]] = 1; }
        if (ok) { free(s); *source = LC_SRC_SET; return by; }
        free(by); by = NULL;
    }
    free(s);
    pl_join(p, sizeof p, casePath, "mesher/snapped/polyMesh/owner");
    long no = 0, *o = pl_is_file(p) ? fr_labels(p, &no) : NULL;
    for (long i = 0; o && i < no; i++) if (o[i] >= kept) kept = o[i] + 1;
    free(o);
    if (!(kept > 0 && kept <= m->nCells)) return NULL;
    by = calloc((size_t)m->nCells, 1);
    if (by) { memset(by + kept, 1, (size_t)(m->nCells - kept)); *source = LC_SRC_SNAPPED; }
    return by;
}

/* marks faces near the points marked: two rings of faces out */
static void near_marked(const Msh *m, const long *wf, long nw, unsigned char *pm, unsigned char *pm2, unsigned char *out, unsigned char bit)
{
    for (int ring = 0; ring < 2; ring++) {
        memcpy(pm2, pm, (size_t)m->np);
        for (long i = 0; i < nw; i++) {
            bool hit = false;
            for (long k = m->off[wf[i]]; k < m->off[wf[i] + 1] && !hit; k++) hit = pm[m->idx[k]];
            if (!hit) continue;
            out[i] |= bit;
            for (long k = m->off[wf[i]]; k < m->off[wf[i] + 1]; k++) pm2[m->idx[k]] = 1;
        }
        memcpy(pm, pm2, (size_t)m->np);
    }
}

static bool places(const Msh *m, const long *wf, const double *area, const double *nrm, long nw, const unsigned char *checked, unsigned char *out)
{
    long ne = 0;
    for (long i = 0; i < nw; i++) ne += m->off[wf[i] + 1] - m->off[wf[i]];
    Edge *e = malloc(sizeof(Edge) * (size_t)(ne + 1));
    unsigned char *pm = calloc((size_t)m->np + 1, 1), *pm2 = malloc((size_t)m->np + 1), *corner = calloc((size_t)m->np + 1, 1), *step = calloc((size_t)m->np + 1, 1);
    bool ok = e && pm && pm2 && corner && step;
    if (ok) {
        long n = 0;
        for (long i = 0; i < nw; i++)
            for (long a = m->off[wf[i]], z = m->off[wf[i] + 1], k = a; k < z; k++) {
                long u = m->idx[k], v = m->idx[k + 1 < z ? k + 1 : a];
                e[n++] = (Edge){ u < v ? u : v, u < v ? v : u, i };
            }
        qsort(e, (size_t)n, sizeof *e, edge_cmp);
        double cmax = cos(LC_CORNER_DEG * M_PI / 180);
        for (long i = 0; i + 1 < n; i++) {
            if (e[i].a != e[i + 1].a || e[i].b != e[i + 1].b) continue;
            const double *p = &nrm[e[i].f * 3], *q = &nrm[e[i + 1].f * 3];
            if (p[0] * q[0] + p[1] * q[1] + p[2] * q[2] < cmax) corner[e[i].a] = corner[e[i].b] = 1;
            double r = area[e[i].f] / fmax(area[e[i + 1].f], 1e-300);
            if (r > 2.5 || r < 0.4) step[e[i].a] = step[e[i].b] = 1;       /* a refinement level: four times the area */
        }
        /* openings: the points of the boundary faces not checked */
        for (long f = m->nNei; f < m->nf; f++) if (!checked[f - m->nNei]) for (long k = m->off[f]; k < m->off[f + 1]; k++) pm[m->idx[k]] = 1;
        near_marked(m, wf, nw, pm, pm2, out, 2);
        near_marked(m, wf, nw, corner, pm2, out, 1);
        near_marked(m, wf, nw, step, pm2, out, 4);
        for (long i = 0; i < nw; i++) out[i] = out[i] & 1 ? LC_CORNER : out[i] & 2 ? LC_OPENING : out[i] & 4 ? LC_STEP : LC_PLAIN;
    }
    free(e); free(pm); free(pm2); free(corner); free(step);
    return ok;
}

/* the value with the fraction at of the weight under it (by the wall's area: a fine patch's many small faces don't outvote the rest) */
typedef struct { double v, w; } VW;
static double quantile(VW *q, long n, double at)
{
    double W = 0, s = 0;
    if (n < 1) return NAN;
    qsort(q, (size_t)n, sizeof *q, dbl_cmp);               /* (v first in the struct) */
    for (long i = 0; i < n; i++) W += q[i].w;
    for (long i = 0; i < n; i++) { s += q[i].w; if (s >= at * W) return q[i].v; }
    return q[n - 1].v;
}

bool lc_check(const char *casePath, LayerCheck *r)
{
    memset(r, 0, sizeof *r);
    Msh m;
    char p[PL_PATH];
    if (!msh_load(&m, casePath, r->err, sizeof r->err)) { msh_free(&m); return false; }
    pl_join(p, sizeof p, casePath, "log.snappyLayers");
    char *log = pl_read_file(p, NULL);
    if (!log) { pl_join(p, sizeof p, casePath, "log.snappyHexMesh"); log = pl_read_file(p, NULL); }
    if (log && log_cells_of(log, "Layer mesh") == 0) { free(log); log = NULL; }       /* it made no layers */

    r->nInternal = m.nNei; r->nBnd = m.nf - m.nNei; r->nCells = m.nCells;
    r->layers = malloc((size_t)r->nBnd + 1); r->place_of = malloc((size_t)r->nBnd + 1); r->cellLayer = calloc((size_t)m.nCells + 1, 1);
    r->patch_of = calloc((size_t)r->nBnd + 1, 1); r->firstH = calloc((size_t)r->nBnd + 1, sizeof(float)); r->faceA = calloc((size_t)r->nBnd + 1, sizeof(float));
    unsigned char *checked = calloc((size_t)r->nBnd + 1, 1), *by = NULL, *pl = NULL;
    long *wf = malloc(sizeof(long) * (size_t)(r->nBnd + 1));
    double *area = malloc(sizeof(double) * (size_t)(r->nBnd + 1)), *nrm = malloc(sizeof(double) * 3 * (size_t)(r->nBnd + 1)),
           *first = malloc(sizeof(double) * (size_t)(r->nBnd + 1));
    VW *tmp = malloc(sizeof(VW) * (size_t)(r->nBnd + 1));
    bool ok = r->patch_of && r->firstH && r->faceA && r->layers && r->place_of && r->cellLayer && checked && wf && area && nrm && first && tmp;
    if (!ok) { snprintf(r->err, sizeof r->err, "Not enough memory to check the layers."); goto done; }
    memset(r->layers, LC_NOT_WALL, (size_t)r->nBnd); memset(r->place_of, LC_PLAIN, (size_t)r->nBnd);

    /* the walls to check: those snappy was asked for layers on; without its log, every wall */
    int asked[LC_MAX_PATCHES]; bool known = false;
    for (int i = 0; i < m.nb; i++) {
        asked[i] = 0;
        if (m.b[i].nFaces > 0 && lc_log_asked(log, m.b[i].name, m.b[i].nFaces, &asked[i]) && asked[i] > 0) known = true;
    }
    r->askedKnown = known;
    long nw = 0;
    for (int i = 0; i < m.nb; i++) {
        bool wall = known ? asked[i] > 0 : !strcmp(m.b[i].type, "wall") && m.b[i].nFaces > 0;
        if (!wall) continue;
        r->nPatch++;
        for (long f = m.b[i].start; f < m.b[i].start + m.b[i].nFaces; f++) {
            checked[f - m.nNei] = 1; wf[nw] = f;
            double c[3]; area[nw] = face_geo(&m, f, c, &nrm[nw * 3]);
            nw++;
        }
    }
    r->nWall = nw;
    if (!nw) { snprintf(r->err, sizeof r->err, "The mesh has no walls."); ok = false; goto done; }
    pl = calloc((size_t)nw + 1, 1);
    if (!pl || !places(&m, wf, area, nrm, nw, checked, pl)) { snprintf(r->err, sizeof r->err, "Not enough memory to check the layers."); ok = false; goto done; }
    r->source = LC_SRC_SHAPE;
    if (known) by = layer_cells(casePath, &m, log, &r->source);

    long w = 0; int np = 0; double grownSum = 0;
    for (int i = 0; i < m.nb; i++) {
        if (w >= nw || m.b[i].nFaces < 1 || !checked[m.b[i].start - m.nNei]) continue;
        LcPatch *q = &r->p[np++];
        pl_strlcpy(q->name, m.b[i].name, sizeof q->name);
        q->faces = m.b[i].nFaces;
        long w0 = w, nt = 0; int most = 0;
        double sumT = 0, sumN = 0, sumH = 0;
        for (long f = m.b[i].start; f < m.b[i].start + m.b[i].nFaces; f++, w++) {
            long cells[RUN_MAX]; double h[RUN_MAX], T = 0;
            int n = run(&m, f, by, sqrt(area[w]), cells, h);
            if (!by && known && n > asked[i]) n = asked[i];    /* by shape, a flat cell past the stack can look like one more */
            for (int k = 0; k < n; k++) { T += h[k]; if (!r->cellLayer[cells[k]]) r->cellLayer[cells[k]] = (unsigned char)(k + 1); }
            if (n > 0) { first[w] = h[0]; sumT += T; nt++; } else opposite(&m, m.own[f], f, 0.35, &first[w]);   /* a bare wall: its cell, however bent */
            r->layers[f - m.nNei] = (unsigned char)n; r->place_of[f - m.nNei] = pl[w];
            r->patch_of[f - m.nNei] = (unsigned char)(np - 1); r->firstH[f - m.nNei] = (float)first[w]; r->faceA[f - m.nNei] = (float)area[w];
            sumH += first[w];
            r->hist[n]++; sumN += n; if (n > most) most = n;
        }
        q->asked = known ? asked[i] : most;
        q->grown = sumN / (double)q->faces; grownSum += sumN;
        q->firstMean = sumH / (double)q->faces;
        q->thick = nt ? sumT / (double)nt : 0;
        if (q->asked > r->asked) r->asked = q->asked;
        for (long k = w0; k < w; k++) {
            int n = r->layers[wf[k] - m.nNei]; double A = area[k];
            LcPlace *P = &r->place[pl[k]];
            q->area += A; P->area += A; P->grown += n * A;
            if (n == 0) { q->none += A; P->none += A; }
            else if (n >= q->asked) { q->full += A; P->full += A; }
            else q->part += A;
            if (first[k] > q->firstMax) q->firstMax = first[k];
        }
        for (long k = w0; k < w; k++) tmp[k - w0] = (VW){ first[k], area[k] };
        q->firstMed = quantile(tmp, w - w0, 0.5);
        r->area += q->area; r->full += q->full; r->part += q->part; r->none += q->none;
        if (q->firstMax > r->firstMax) r->firstMax = q->firstMax;
    }
    r->grown = grownSum / (double)nw;
    for (long k = 0; k < nw; k++) tmp[k] = (VW){ first[k], area[k] };
    r->firstMed = quantile(tmp, nw, 0.5);
    for (long k = 0; k < nw; k++) tmp[k] = (VW){ sqrt(area[k]), area[k] };
    r->cellMed = quantile(tmp, nw, 0.5);
done:
    free(log); free(checked); free(by); free(pl); free(wf); free(area); free(nrm); free(first); free(tmp);
    msh_free(&m);
    if (!ok) { char e[200]; pl_strlcpy(e, r->err, sizeof e); lc_free(r); pl_strlcpy(r->err, e, sizeof r->err); return false; }
    r->ok = true;
    return true;
}

/* ---- why, and what to change */
double lc_round_corners(const LayerCheck *r)
{
    const LcPlace *c = &r->place[LC_CORNER];
    if (!(r->area > 0) || r->asked < 1) return 0;
    double all = 0;
    for (int k = 0; k < LC__PLACES; k++) all += r->place[k].grown;
    return c->area > 0.001 * r->area ? c->grown / (c->area * r->asked) : all / (r->area * r->asked);
}

bool lc_yplus(const LayerCheck *r, const double *utau, double nu, double target, bool resolved, LcYplus *o)
{
    memset(o, 0, sizeof *o);
    if (!r || !r->ok || !(nu > 0) || !(target > 0) || r->nWall < 1) return false;
    VW *q = malloc(sizeof(VW) * (size_t)r->nWall);
    if (!q) return false;
    double lo = resolved ? 0 : 30, hi = resolved ? 2 * target : 300, A = 0, on = 0;
    for (int one = -1; one < r->nPatch; one++) {           /* every wall together, then each */
        long n = 0;
        for (int layered = 1; layered >= 0 && n == 0; layered--)
            for (long f = 0; f < r->nBnd; f++) {
                if (r->layers[f] == LC_NOT_WALL || (layered && r->layers[f] == 0) || (one >= 0 && r->patch_of[f] != one)) continue;
                if (utau[r->patch_of[f]] > 0) q[n++] = (VW){ 0.5 * r->firstH[f] * utau[r->patch_of[f]] / nu, r->faceA[f] };
            }
        double med = quantile(q, n, 0.5);
        if (one < 0) o->med = n ? med : 0; else o->patch[one] = n ? med : 0;
    }
    long n = 0;
    for (long f = 0; f < r->nBnd; f++) {
        if (r->layers[f] == LC_NOT_WALL || !(utau[r->patch_of[f]] > 0)) continue;
        double y = 0.5 * r->firstH[f] * utau[r->patch_of[f]] / nu;
        q[n++] = (VW){ y, r->faceA[f] }; A += r->faceA[f];
        if (y >= lo && y <= hi) on += r->faceA[f];
    }
    o->p95 = n ? quantile(q, n, 0.95) : 0; o->on = A > 0 ? on / A : 0;
    free(q);
    return n > 0;
}

void lc_stack(const MeshCfg *m, LcStack *s)
{
    double r = m->stretch > 1.0001 ? m->stretch : 1.0001;
    int n = m->layers > 0 ? m->layers : 1;
    s->h = mesher_layer_cell(m); s->lim = *lc_limits(m);
    s->stack = mesher_layer_rel(m, NULL);
    s->first = s->stack * (r - 1) / (pow(r, n) - 1);
}

int lc_why(const LayerCheck *r, const LcStack *s)
{
    if (r && (r->asked < 1 || !(r->area > 0) || r->full >= 0.9 * r->area)) return LY_NONE;
    if (s && s->first < s->lim.bad) return LY_THIN;
    if (s && s->stack > s->lim.stack * 1.05) return LY_THICK;
    if (!r) return LY_NONE;
    const LcPlace *pl = &r->place[LC_PLAIN], *st = &r->place[LC_STEP];
    double fp = pl->area > 0 ? pl->full / pl->area : 1, fs = st->area > 0 ? st->full / st->area : 1;
    double shortAll = r->area - r->full, shortStep = st->area - st->full,
           shortShape = r->place[LC_CORNER].area - r->place[LC_CORNER].full + r->place[LC_OPENING].area - r->place[LC_OPENING].full;
    if (fs < fp - 0.1 && shortStep > 0.3 * shortAll && shortStep >= shortShape) return LY_STEPS;
    if (shortShape > 0.4 * shortAll) return LY_SHAPE;
    if (s && s->first < 0.999 * s->lim.first) return LY_THIN;
    return LY_OTHER;
}

const LcLimits *lc_limits(const MeshCfg *m)
{
    static const LcLimits ALL = { LC_FIRST_GOOD, LAYER_OUTER_MIN, LC_STACK_MAX, LC_FIRST_BAD }, ONE = { LC_WRAP_FIRST, LC_WRAP_OUTER, LC_WRAP_STACK, LC_WRAP_BAD };
    return mesher_wrap_layers(m) ? &ONE : &ALL;
}

/* k layers growing by r under an outer one of o: their total */
static double stack_under(double o, double r, int k) { return o * (1 - pow(r, -k)) / (1 - 1 / r); }

bool lc_fix(MeshCfg *m, double h)
{
    LcStack s;
    if (!(h > 0) || m->layers < 1) return false;
    const LcLimits *L = lc_limits(m);
    lc_stack(m, &s);
    if (s.first >= L->first && s.stack <= L->stack * 1.05) return false;
    double r = fmin(1.3, fmax(1.2, m->stretch));
    int best = 1; double T = L->outer;
    for (int k = 2; k <= m->layers; k++) {                 /* from the outer layer in, each 1/r of the one above */
        double t = stack_under(L->outer, r, k);
        if (t > L->stack || L->outer / pow(r, k - 1) < L->first) break;
        best = k; T = t;
    }
    if (best == 1) T = fmin(0.75, fmax(0.5, s.stack));     /* a single layer: as Improve's (meshimprove.h) */
    m->layers = best; m->stretch = r; m->prismPct = 100 * T * h / m->base;
    return true;
}

bool lc_plan(MeshCfg *m, double h, double f, int nMax)
{
    const LcLimits *L = lc_limits(m);
    if (!(h > 0) || !(m->base > 0) || !(f > 0)) return false;
    f = fmin(0.75, fmax(L->first, f));
    for (int ri = 0; ri <= 6; ri++) {
        double r = 1.2 + 0.05 * ri;
        int best = 0; double T = 0;
        for (int k = 1; k <= nMax; k++) {
            double t = f * (pow(r, k) - 1) / (r - 1), o = f * pow(r, k - 1);
            if (t > L->stack * 1.0001 || o > LAYER_OUTER_MAX) break;
            if (o >= L->outer * 0.999 || (f >= LAYER_OUTER_MIN && k == 1)) { best = k; T = t; }
        }
        if (!best) continue;
        m->layers = best; m->stretch = r; m->prismPct = 100 * T * h / m->base;
        return true;
    }
    /* between those steps: the growth whose outer layer just reaches the limits', the slowest first */
    for (int k = nMax; k >= 2; k--) {
        double r = ceil(100 * pow(L->outer / f, 1.0 / (k - 1)) - 1e-9) / 100, T = f * (pow(r, k) - 1) / (r - 1);
        if (r < 1.2 || r > 1.5 || T > L->stack * 1.0001) continue;
        m->layers = k; m->stretch = r; m->prismPct = 100 * T * h / m->base;
        return true;
    }
    return false;
}
