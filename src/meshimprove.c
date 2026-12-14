/* meshimprove.c -- iterative meshing: passes read, compared, and the next change chosen (see meshimprove.h) */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "meshimprove.h"
#include "quality.h"

const char *const MI_STEP_NAME[MI__STEPS] = {
    "Layers held to one wall cell", "Layers held to 0.75 of a wall cell", "One layer", "No layers",
    "More snapping", "Finer surface cells", "Skewness held to checkMesh's limit", "Non-orthogonality held lower",
    "Non-orthogonality held lower, snapping too", "Refined where checkMesh flags faces",
    "Smoother refinement transitions",
};

bool mi_repeatable(int step) { return step == MI_QUAL_NONORTHO || step == MI_QUAL_WHOLE || step == MI_REFINE || step == MI_SMOOTH; }

#define MQD "system/meshQualityDict"

static double ov_num(const MeshOverrides *ov, const char *path, double dflt)
{
    const char *v = ov ? mo_get(ov, MQD, path) : NULL;
    char *e; double x = v ? strtod(v, &e) : 0;
    return v && e != v ? x : dflt;
}

bool mi_strict(const MeshOverrides *ov)
{
    return ov_num(ov, "maxNonOrtho", 65) < 65 - 1e-9 || ov_num(ov, "maxInternalSkewness", 4) < 4 - 1e-9 ||
           ov_num(ov, "maxBoundarySkewness", 20) < 20 - 1e-9;
}

long mi_illegal(const char *t)
{
    if (!t) return -1;
    long n = -1;
    for (const char *p = t; (p = strstr(p, "Finished meshing ")); p++) {
        const char *q = p + strlen("Finished meshing ");
        if (!strncmp(q, "without any errors", 18)) n = 0;
        else if (!strncmp(q, "with ", 5)) n = strtol(q + 5, NULL, 10);
    }
    return n;
}

long mi_defects(const char *t)
{
    long n = mi_illegal(t);
    if (n <= 0) return n;
    /* the last "Checking faces in error" block: each criterion's count; non-orthogonality and skewness are left to
       checkMesh's own numbers (snappy counts them against its limits, which Improve tightens) */
    const char *h = NULL;
    for (const char *p = t; (p = strstr(p, "Checking faces in error")); p++) h = p;
    if (!h) return n;
    long d = 0;
    const char *p = strchr(h, '\n');
    while (p && *++p) {
        const char *e = strchr(p, '\n');
        size_t L = e ? (size_t)(e - p) : strlen(p);
        const char *colon = memchr(p, ':', L);
        if (!colon || !strncmp(p, "Finished", 8)) break;
        char line[256]; size_t k = L < sizeof line - 1 ? L : sizeof line - 1; memcpy(line, p, k); line[k] = 0;
        if (!strstr(line, "non-orthogonality") && !strstr(line, "skewness")) d += strtol(colon + 1, NULL, 10);
        p = e;
    }
    return d;
}

bool mi_layer_cover(const char *t, double *asked, double *grown)
{
    *asked = *grown = 0;
    if (!t) return false;
    /* the last table: "patch  faces  layers  overall thickness" / "target  mesh  [m]  [%]" / "-----" / rows / blank */
    const char *h = NULL;
    for (const char *p = t; (p = strstr(p, "target   mesh")); p++) h = p;
    if (!h) return false;
    const char *p = strchr(h, '\n');
    if (p) p = strchr(p + 1, '\n');                        /* past the dashes */
    double fa = 0, sa = 0, sg = 0;
    while (p && *++p && *p != '\n') {
        char name[256]; double faces, target, mesh;
        if (sscanf(p, "%255s %lf %lf %lf", name, &faces, &target, &mesh) == 4 && faces > 0) { fa += faces; sa += faces * target; sg += faces * mesh; }
        p = strchr(p, '\n');
    }
    if (!(fa > 0)) return false;
    *asked = sa / fa; *grown = sg / fa;
    return true;
}

void mi_read(const char *snapLog, const char *layerLog, const char *checkLog, MeshPass *p)
{
    memset(p, 0, sizeof *p);
    p->nonOrtho = p->skew = NAN;
    p->snapIllegal = mi_defects(snapLog);
    p->layerIllegal = mi_defects(layerLog);
    mi_layer_cover(layerLog, &p->layersAsked, &p->layersGrown);
    if (!checkLog) return;
    QualReport q;
    qual_read(checkLog, &q);
    p->have = q.have; p->meshOk = q.meshOk; p->cells = q.cells;
    for (int k = 0; k < QM__N; k++) if (q.state[k] == QV_FAILED) p->failed++;
    p->inside = q.count[QM_VOLUME] + q.count[QM_PYRAMID];
    p->nonOrtho = q.value[QM_NONORTHO]; p->skew = q.value[QM_SKEW];
    p->severe = p->inside > 0 || q.state[QM_VOLUME] == QV_FAILED || q.state[QM_PYRAMID] == QV_FAILED || q.state[QM_OPEN] == QV_FAILED ||
                (!isnan(p->nonOrtho) && p->nonOrtho >= 89);
}

static long illegal_sum(const MeshPass *p)
{
    return (p->snapIllegal > 0 ? p->snapIllegal : 0) + (p->layerIllegal > 0 ? p->layerIllegal : 0);
}

bool mi_clean(const MeshPass *p)
{
    return p->have && p->meshOk && p->failed == 0 && illegal_sum(p) == 0 && !(p->nonOrtho > 70);   /* checkMesh's severe faces */
}

int mi_cmp(const MeshPass *a, const MeshPass *b)
{
    if (a->have != b->have) return a->have ? -1 : 1;
    if (a->severe != b->severe) return a->severe ? 1 : -1;
    if (a->inside != b->inside) return a->inside < b->inside ? -1 : 1;
    if (a->failed != b->failed) return a->failed < b->failed ? -1 : 1;
    long ia = illegal_sum(a), ib = illegal_sum(b);
    if (ia != ib) return ia < ib ? -1 : 1;
    double asked = fmax(a->layersAsked, b->layersAsked);
    if (asked > 0 && fabs(a->layersGrown - b->layersGrown) > 0.05 * asked) return a->layersGrown > b->layersGrown ? -1 : 1;
    double na = isnan(a->nonOrtho) ? 0 : a->nonOrtho, nb = isnan(b->nonOrtho) ? 0 : b->nonOrtho;
    if (fabs(na - nb) >= 1) return na < nb ? -1 : 1;
    double sa = isnan(a->skew) ? 0 : a->skew, sb = isnan(b->skew) ? 0 : b->skew;
    if (fabs(sa - sb) >= 0.2) return sa < sb ? -1 : 1;
    if (fabs(a->layersGrown - b->layersGrown) > 0.005) return a->layersGrown > b->layersGrown ? -1 : 1;
    return 0;
}

void mi_summary(const MeshPass *p, char *out, int cap)
{
    int k = 0;
    if (!p->have) { snprintf(out, (size_t)cap, "No checkMesh result"); return; }
    if (mi_clean(p)) k += snprintf(out + k, (size_t)(cap - k), "Mesh OK");
    else {
        if (p->failed) k += snprintf(out + k, (size_t)(cap - k), "%d failed check%s", p->failed, p->failed == 1 ? "" : "s");
        else if (p->meshOk && p->nonOrtho > 70) k += snprintf(out + k, (size_t)(cap - k), "checkMesh OK, faces over 70° non-orthogonal");
        else k += snprintf(out + k, (size_t)(cap - k), "checkMesh %s", p->meshOk ? "OK" : "flags it");
        if (p->inside) k += snprintf(out + k, (size_t)(cap - k), ", %ld inside out", p->inside);
        long il = illegal_sum(p);
        if (il) k += snprintf(out + k, (size_t)(cap - k), ", %ld illegal faces", il);
    }
    if (p->cells >= 1000000) k += snprintf(out + k, (size_t)(cap - k), ", %.2f M cells", p->cells / 1e6);
    else if (p->cells > 0) k += snprintf(out + k, (size_t)(cap - k), ", %.0f k cells", p->cells / 1e3);
    if (p->layersAsked > 0) k += snprintf(out + k, (size_t)(cap - k), ", %.2g of %.0f layers", p->layersGrown, p->layersAsked);
    if (!isnan(p->nonOrtho)) k += snprintf(out + k, (size_t)(cap - k), ", non-orthogonality %.1f°", p->nonOrtho);
    if (!isnan(p->skew) && k < cap) snprintf(out + k, (size_t)(cap - k), ", skewness %.2f", p->skew);
}

/* the layer stack as the writer makes it (relative to the wall cell): its total and its first layer */
static void stack_of(const MeshCfg *m, double *total, double *first)
{
    double r = m->stretch > 1.0001 ? m->stretch : 1.0001;
    *total = mesher_layer_rel(m, NULL);
    *first = *total * (r - 1) / (pow(r, m->layers) - 1);
}

/* layers keeping the first one, as many as fit in S cells (one, thinned to S, when even one doesn't) */
static bool hold_stack(MeshCfg *m, double h, double S);
bool mi_hold_stack(MeshCfg *m, double h, double S) { return hold_stack(m, h, S); }

static bool hold_stack(MeshCfg *m, double h, double S)
{
    double T0, f1, r = m->stretch > 1.0001 ? m->stretch : 1.0001;
    stack_of(m, &T0, &f1);
    if (T0 <= S * 1.0001) return false;                    /* already that thin */
    /* the most layers from f1 that fit in S with the outer one at LAYER_OUTER_MIN of the cell or more (thinner, the writer
       thickens it and the first layer with it: the mini intake's 10 layers held to one cell came out 1.1 cells from a
       first layer 25 % thicker), growing by r or more, up to 1.3 */
    for (int k = 60; k >= 1; k--) {
        for (double g = r; g <= 1.3 + 1e-9; g += 0.01) {
            double T = f1 * (pow(g, k) - 1) / (g - 1);
            if (T > S) break;                              /* faster growth only thickens it */
            if (f1 * pow(g, k - 1) < LAYER_OUTER_MIN && k > 1) continue;
            m->layers = k; m->stretch = g;
            m->prismPct = 100 * T * h / m->base;
            return true;
        }
    }
    m->layers = 1;                                         /* not even one layer of f1 fits: one, S thick */
    m->prismPct = 100 * fmax(S, LAYER_OUTER_MIN) * h / m->base;
    return true;
}

static void pin_even(MeshCfg *m, bool even) { if (m->evenLayers < 0) m->evenLayers = even ? 1 : 0; }

static void len_txt(char *b, size_t cap, double v)
{
    if (v < 1e-3) snprintf(b, cap, "%.3g µm", v * 1e6); else snprintf(b, cap, "%.3g mm", v * 1e3);
}

static void layer_what(const MeshCfg *m, double h, const char *head, char *out, size_t cap)
{
    double T, f1; char a[32], b[32], c[32];
    stack_of(m, &T, &f1);
    len_txt(a, sizeof a, f1 * h); len_txt(b, sizeof b, T * h); len_txt(c, sizeof c, h);
    snprintf(out, cap, "%s: %d layer%s from %s, %s in all (%.2g of the %s wall cell)", head, m->layers, m->layers == 1 ? "" : "s", a, b, T, c);
}

void mi_flagged_free(MiFlagged *f) { free(f->pt); memset(f, 0, sizeof *f); }

bool mi_flagged_add(MiFlagged *f, const char *t)
{
    if (!t || !strstr(t, "ASCII") || !strstr(t, "POLYDATA")) return false;
    const char *p = strstr(t, "\nPOINTS ");
    if (!p) return false;
    char *e; long np = strtol(p + 8, &e, 10);
    if (np <= 0 || np > 10000000) return false;
    e = strchr(e, '\n');
    double *xyz = malloc(sizeof(double) * 3 * (size_t)np);
    if (!xyz) return false;
    for (long i = 0; i < 3 * np; i++) { xyz[i] = strtod(e, &e); }
    const char *q = strstr(e, "POLYGONS ");
    if (!q) { free(xyz); return false; }
    long nf = strtol(q + 9, &e, 10);
    strtol(e, &e, 10);                                     /* the size of the list */
    for (long i = 0; i < nf; i++) {
        long k = strtol(e, &e, 10);
        double c[3] = { 0, 0, 0 };
        int got = 0;
        for (long j = 0; j < k; j++) {
            long v = strtol(e, &e, 10);
            if (v >= 0 && v < np) { c[0] += xyz[3 * v]; c[1] += xyz[3 * v + 1]; c[2] += xyz[3 * v + 2]; got++; }
        }
        if (!got) continue;
        if (f->n == f->cap) {
            int nc = f->cap ? 2 * f->cap : 256;
            void *g = realloc(f->pt, sizeof *f->pt * (size_t)nc);
            if (!g) break;
            f->pt = g; f->cap = nc;
        }
        f->pt[f->n][0] = c[0] / got; f->pt[f->n][1] = c[1] / got; f->pt[f->n][2] = c[2] / got;
        f->n++;
    }
    free(xyz);
    return true;
}

static int uf_find(int *p, int i) { while (p[i] != i) i = p[i] = p[p[i]]; return i; }
static int cl_cmp(const void *a, const void *b) { return ((const MiCluster *)b)->n - ((const MiCluster *)a)->n; }

int mi_clusters(const MiFlagged *f, double link, MiCluster *out, int cap)
{
    int n = f && f->n < 4000 ? f->n : f ? 4000 : 0;       /* the first 4000: enough to place zones */
    if (n <= 0 || cap <= 0) return 0;
    int *par = malloc(sizeof(int) * (size_t)n);
    if (!par) return 0;
    for (int i = 0; i < n; i++) par[i] = i;
    double l2 = link * link;
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) {
            double dx = f->pt[i][0] - f->pt[j][0], dy = f->pt[i][1] - f->pt[j][1], dz = f->pt[i][2] - f->pt[j][2];
            if (dx * dx + dy * dy + dz * dz <= l2) { int a = uf_find(par, i), b = uf_find(par, j); if (a != b) par[a] = b; }
        }
    MiCluster *all = calloc((size_t)n, sizeof *all);
    int *slot = malloc(sizeof(int) * (size_t)n), m = 0;
    if (!all || !slot) { free(par); free(all); free(slot); return 0; }
    for (int i = 0; i < n; i++) slot[i] = -1;
    for (int i = 0; i < n; i++) {
        int r = uf_find(par, i);
        if (slot[r] < 0) slot[r] = m++;
        MiCluster *c = &all[slot[r]];
        for (int k = 0; k < 3; k++) c->c[k] += f->pt[i][k];
        c->n++;
    }
    for (int i = 0; i < m; i++) for (int k = 0; k < 3; k++) all[i].c[k] /= all[i].n;
    for (int i = 0; i < n; i++) {
        MiCluster *c = &all[slot[uf_find(par, i)]];
        double dx = f->pt[i][0] - c->c[0], dy = f->pt[i][1] - c->c[1], dz = f->pt[i][2] - c->c[2];
        double d = sqrt(dx * dx + dy * dy + dz * dz);
        if (d > c->r) c->r = d;
    }
    qsort(all, (size_t)m, sizeof *all, cl_cmp);
    if (m > cap) m = cap;
    memcpy(out, all, sizeof *out * (size_t)m);
    free(par); free(all); free(slot);
    return m;
}

/* refinement at the flagged faces: zones one level under the cell there (new), or one more level in an Improve zone that
   holds them already, at most 2 levels under it; up to 4 groups, in the zones free. false: nothing to refine */
static bool refine_step(MeshCfg *t, double h, const MiFlagged *fl, char *what, size_t cap)
{
    if (!fl || fl->n <= 0 || !(h > 0) || !(t->base > 0)) return false;
    MiCluster cl[16];
    int nc = mi_clusters(fl, 4 * h, cl, 16);
    double halfPct = 100 * h / 2 / t->base, floorPct = 100 * h / 4 / t->base;
    int added = 0, deeper = 0;
    double rmax = 0;
    for (int i = 0; i < nc && added + deeper < 4; i++) {
        int in = -1;
        for (int z = 0; z < t->nZones; z++) {
            const MeshZone *Z = &t->zone[z];
            if (!Z->improve || Z->kind != ZONE_SPHERE) continue;
            double dx = cl[i].c[0] - Z->a[0], dy = cl[i].c[1] - Z->a[1], dz = cl[i].c[2] - Z->a[2];
            if (sqrt(dx * dx + dy * dy + dz * dz) < Z->r) { in = z; break; }
        }
        if (in >= 0) {
            MeshZone *Z = &t->zone[in];
            if (Z->sizePct / 2 < floorPct * 0.999) continue;          /* 2 levels under the wall cell already */
            Z->sizePct /= 2; deeper++;
            if (Z->r > rmax) rmax = Z->r;
            continue;
        }
        if (t->nZones >= STL_MAX_ZONES) continue;
        MeshZone *Z = &t->zone[t->nZones++];
        memset(Z, 0, sizeof *Z);
        Z->kind = ZONE_SPHERE; Z->improve = true;
        memcpy(Z->a, cl[i].c, sizeof Z->a);
        Z->r = fmax(cl[i].r + 2 * h, 3 * h);
        Z->sizePct = halfPct;
        if (Z->r > rmax) rmax = Z->r;
        added++;
    }
    if (!added && !deeper) return false;
    char r[32], c[32];
    len_txt(r, sizeof r, rmax); len_txt(c, sizeof c, h / 2);
    if (added && deeper) snprintf(what, cap, "%s: %d new zone%s (cells %s) and %d a level finer, spheres up to %s across the flagged faces",
                                  MI_STEP_NAME[MI_REFINE], added, added == 1 ? "" : "s", c, deeper, r);
    else if (added) snprintf(what, cap, "%s: %d sphere zone%s with cells %s (half the wall cell), up to %s radius, the whole mesh again",
                             MI_STEP_NAME[MI_REFINE], added, added == 1 ? "" : "s", c, r);
    else snprintf(what, cap, "%s: %d Improve zone%s a level finer, the whole mesh again", MI_STEP_NAME[MI_REFINE], deeper, deeper == 1 ? "" : "s");
    return true;
}

/* one layer-stack change (MI_STACK_1 .. MI_LAYERS_OFF) on t; false: it changes nothing here */
static bool stack_step(int s, const MeshPass *p, MeshCfg *t, double h)
{
    if (s == MI_STACK_1) return hold_stack(t, h, 1.0);
    if (s == MI_STACK_06) return hold_stack(t, h, 0.75);    /* the intake: 4 layers 0.8 cells thick, none illegal */
    if (s == MI_ONE_LAYER) {
        double T, f1; stack_of(t, &T, &f1);
        /* the user's intake: one layer 0.58 or 0.74 of the cell grew clean, 0.3 left 40 illegal faces */
        double one = fmin(fmax(f1, 0.5), 0.75);
        bool changed = t->layers != 1 || T > one * 1.0001;
        t->layers = 1; t->prismPct = 100 * one * h / t->base;
        return changed;
    }
    t->prism = false;                                      /* MI_LAYERS_OFF */
    return p->severe;
}

/* a quality-limit change (MI_QUAL_*) in ov; false: nothing to change */
static bool qual_step(int s, const MeshPass *p, const MeshCfg *m, MeshOverrides *ov, char *what, size_t cap)
{
    if (s == MI_QUAL_SKEW) {
        double bs = ov_num(ov, "maxBoundarySkewness", m->maxSkew * 5), is = ov_num(ov, "maxInternalSkewness", m->maxSkew);
        if (bs <= 4 + 1e-9 && is <= 4 + 1e-9) return false;
        if (bs > 4) mo_set(ov, MQD, "maxBoundarySkewness", "4");
        if (is > 4) mo_set(ov, MQD, "maxInternalSkewness", "4");
        snprintf(what, cap, "%s: snappy's maxBoundarySkewness 4 (was %.3g) as checkMesh flags at 4 (meshQualityDict, Advanced panel)",
                 MI_STEP_NAME[s], bs);
        return true;
    }
    double cur = ov_num(ov, "maxNonOrtho", m->maxNonOrtho), worst = isnan(p->nonOrtho) ? cur : p->nonOrtho;
    double v = floor(fmin(cur - 5, worst - 2));
    if (v < 45) v = 45;
    if (v >= cur - 0.5) return false;
    char b[32]; snprintf(b, sizeof b, "%g", v);
    mo_set(ov, MQD, "maxNonOrtho", b);
    snprintf(what, cap, "%s: snappy's maxNonOrtho %g (was %g; the worst face %.1f°)%s", MI_STEP_NAME[s], v, cur, worst,
             s == MI_QUAL_WHOLE ? ", the whole mesh again" : ", the layer stage again");
    return true;
}

bool mi_next(const MeshPass *p, unsigned spent, MeshCfg *m, double h, bool even, MeshOverrides *ov, const MiFlagged *fl, MiChange *out)
{
    memset(out, 0, sizeof *out);
    bool layered = p->layerIllegal >= 0;                   /* the pass had a layer stage (its logs say) */
    bool canLayer = layered && m->prism && m->layers >= 1 && h > 0;   /* and the settings still have layers to change */
    bool clean = mi_clean(p);
    bool snapAtFault = !clean && (p->snapIllegal > 0 || (!layered && p->have && !p->meshOk));
    bool skewBad = !isnan(p->skew) && p->skew > 4, orthoBad = !isnan(p->nonOrtho) && p->nonOrtho > 70;
    int order[16], n = 0;
    if (clean) {                                           /* quality: the limits lower, the layer stage first */
        if (canLayer) order[n++] = MI_QUAL_NONORTHO;
        order[n++] = MI_QUAL_WHOLE;
        order[n++] = MI_SNAP_ITERS;
        order[n++] = MI_SMOOTH;
    } else if (!snapAtFault && layered) {
        if (!p->severe && canLayer) {                      /* a few flagged faces: held to checkMesh's limits first */
            if (skewBad) order[n++] = MI_QUAL_SKEW;
            if (orthoBad) order[n++] = MI_QUAL_NONORTHO;
        }
        if (canLayer) { order[n++] = MI_STACK_1; order[n++] = MI_STACK_06; }   /* the stack against its cells (measured) */
        if (!p->severe) order[n++] = MI_REFINE;
        if (canLayer) order[n++] = MI_ONE_LAYER;
        if (p->severe && skewBad && canLayer) order[n++] = MI_QUAL_SKEW;
        if (p->severe) order[n++] = MI_REFINE;
        if (canLayer) order[n++] = MI_LAYERS_OFF;
    } else {
        if (skewBad && !p->severe) order[n++] = MI_QUAL_SKEW;
        order[n++] = MI_SNAP_ITERS;
        order[n++] = MI_REFINE;
        if (orthoBad && !p->severe) order[n++] = MI_QUAL_WHOLE;
        if (!p->severe) order[n++] = MI_SMOOTH;
        order[n++] = MI_SNAP_FINER;
    }
    for (int i = 0; i < n; i++) {
        int s = order[i];
        if (spent & (1u << s)) continue;
        MeshCfg t = *m;
        char what[300] = "";
        bool lo = false, changed;
        if (s <= MI_LAYERS_OFF) {
            changed = stack_step(s, p, &t, h);
            lo = s != MI_LAYERS_OFF;                       /* no layers: the snapped mesh is the mesh (Generate whole) */
            if (changed) {
                if (s == MI_LAYERS_OFF) snprintf(what, sizeof what, "%s: the walls' first cell is their surface cell", MI_STEP_NAME[s]);
                else { pin_even(&t, even); layer_what(&t, h, MI_STEP_NAME[s], what, sizeof what); }
            }
        } else if (s == MI_SNAP_ITERS) {
            const char *a = mo_get(ov, "system/snappyHexMeshDict", "snapControls/nSolveIter");
            changed = !(a && atoi(a) >= 100);
            if (changed) {
                mo_set(ov, "system/snappyHexMeshDict", "snapControls/nSolveIter", "100");
                mo_set(ov, "system/snappyHexMeshDict", "snapControls/nRelaxIter", "8");
                mo_set(ov, "system/snappyHexMeshDict", "snapControls/nFeatureSnapIter", "15");
                snprintf(what, sizeof what, "%s: snapControls nSolveIter 100, nRelaxIter 8, nFeatureSnapIter 15 (Advanced panel)", MI_STEP_NAME[s]);
            }
        } else if (s == MI_SNAP_FINER) {
            changed = true;
            t.minPct /= 2;
            snprintf(what, sizeof what, "%s: minimum surface size %.3g %% of the base (was %.3g %%)", MI_STEP_NAME[s], t.minPct, 2 * t.minPct);
        } else if (s == MI_SMOOTH) {
            double g = t.volGrowth > 1 ? t.volGrowth : 1.2, ng = g > 1.105 ? 1.1 : g > 1.075 ? 1.07 : 0;
            changed = ng > 0;
            if (changed) {
                t.volGrowth = ng;
                snprintf(what, sizeof what, "%s: volume growth %g (was %g): %d cells between refinement levels (was %d), the whole mesh again",
                         MI_STEP_NAME[s], ng, g, (int)lround(0.5 / (ng - 1)), (int)lround(0.5 / (g - 1)));
            }
        } else if (s == MI_REFINE) {
            double hz = h > 0 ? h : t.base * t.minPct / 100;   /* no layers: the finest surface cell */
            changed = refine_step(&t, hz, fl, what, sizeof what);
        } else {
            changed = qual_step(s, p, m, ov, what, sizeof what);
            lo = s != MI_QUAL_WHOLE && canLayer && !snapAtFault;
            if (changed && lo) pin_even(&t, even);
        }
        if (!changed) continue;
        out->step = s; out->layersOnly = lo;
        pl_strlcpy(out->what, what, sizeof out->what);
        *m = t;
        return true;
    }
    return false;
}
