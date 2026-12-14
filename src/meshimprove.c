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
    "More snapping", "Finer surface cells",
};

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
    p->snapIllegal = mi_illegal(snapLog);
    p->layerIllegal = mi_illegal(layerLog);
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

static long illegal_sum(const MeshPass *p) { return (p->snapIllegal > 0 ? p->snapIllegal : 0) + (p->layerIllegal > 0 ? p->layerIllegal : 0); }

bool mi_clean(const MeshPass *p) { return p->have && p->meshOk && p->failed == 0 && illegal_sum(p) == 0; }

int mi_cmp(const MeshPass *a, const MeshPass *b)
{
    if (a->have != b->have) return a->have ? -1 : 1;
    if (a->severe != b->severe) return a->severe ? 1 : -1;
    if (a->inside != b->inside) return a->inside < b->inside ? -1 : 1;
    if (a->failed != b->failed) return a->failed < b->failed ? -1 : 1;
    long ia = illegal_sum(a), ib = illegal_sum(b);
    if (ia != ib) return ia < ib ? -1 : 1;
    if (fabs(a->layersGrown - b->layersGrown) > 0.05) return a->layersGrown > b->layersGrown ? -1 : 1;
    double na = isnan(a->nonOrtho) ? 0 : a->nonOrtho, nb = isnan(b->nonOrtho) ? 0 : b->nonOrtho;
    return na < nb ? -1 : na > nb ? 1 : 0;
}

void mi_summary(const MeshPass *p, char *out, int cap)
{
    int k = 0;
    if (!p->have) { snprintf(out, (size_t)cap, "No checkMesh result"); return; }
    if (mi_clean(p)) k += snprintf(out + k, (size_t)(cap - k), "Mesh OK");
    else {
        if (p->failed) k += snprintf(out + k, (size_t)(cap - k), "%d failed check%s", p->failed, p->failed == 1 ? "" : "s");
        else k += snprintf(out + k, (size_t)(cap - k), "checkMesh %s", p->meshOk ? "OK" : "flags it");
        if (p->inside) k += snprintf(out + k, (size_t)(cap - k), ", %ld inside out", p->inside);
        long il = illegal_sum(p);
        if (il) k += snprintf(out + k, (size_t)(cap - k), ", %ld illegal faces", il);
    }
    if (p->cells >= 1000000) k += snprintf(out + k, (size_t)(cap - k), ", %.2f M cells", p->cells / 1e6);
    else if (p->cells > 0) k += snprintf(out + k, (size_t)(cap - k), ", %.0f k cells", p->cells / 1e3);
    if (p->layersAsked > 0) k += snprintf(out + k, (size_t)(cap - k), ", %.2g of %.0f layers", p->layersGrown, p->layersAsked);
    if (!isnan(p->nonOrtho)) snprintf(out + k, (size_t)(cap - k), ", non-orthogonality %.1f°", p->nonOrtho);
}

/* the layer stack as the writer makes it (relative to the wall cell): its total and its first layer */
static void stack_of(const MeshCfg *m, double *total, double *first)
{
    double r = m->stretch > 1.0001 ? m->stretch : 1.0001;
    *total = mesher_layer_rel(m, NULL);
    *first = *total * (r - 1) / (pow(r, m->layers) - 1);
}

/* layers keeping the first one, as many as fit in S cells (one, thinned to S, when even one doesn't) */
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

bool mi_next(const MeshPass *p, unsigned tried, MeshCfg *m, double h, bool even, MeshOverrides *ov, MiChange *out)
{
    memset(out, 0, sizeof *out);
    if (mi_clean(p)) return false;
    bool layered = p->layerIllegal >= 0;                   /* the pass had a layer stage (its log says, not the settings now) */
    bool snapAtFault = p->snapIllegal > 0 || (!layered && p->have && !p->meshOk);
    if (!snapAtFault && layered) {
        if (!(h > 0) || !m->prism || m->layers < 1) return false;
        for (int s = MI_STACK_1; s <= MI_LAYERS_OFF; s++) {
            if (tried & (1u << s)) continue;
            MeshCfg t = *m;
            bool changed = false;
            if (s == MI_STACK_1) changed = hold_stack(&t, h, 1.0);
            else if (s == MI_STACK_06) changed = hold_stack(&t, h, 0.75);   /* the intake: 4 layers 0.8 cells thick, none illegal */
            else if (s == MI_ONE_LAYER) {
                double T, f1; stack_of(&t, &T, &f1);
                /* the user's intake: one layer 0.58 or 0.74 of the cell grew clean, 0.3 left 40 illegal faces */
                double one = fmin(fmax(f1, 0.5), 0.75);
                changed = t.layers != 1 || T > one * 1.0001;
                t.layers = 1; t.prismPct = 100 * one * h / t.base;
            } else { changed = p->severe; t.prism = false; }
            if (!changed) continue;
            out->step = s;
            out->layersOnly = s != MI_LAYERS_OFF;          /* no layers: the snapped mesh is the mesh (Generate whole) */
            if (s == MI_LAYERS_OFF) snprintf(out->what, sizeof out->what, "%s: the walls' first cell is their surface cell", MI_STEP_NAME[s]);
            else { pin_even(&t, even); layer_what(&t, h, MI_STEP_NAME[s], out->what, sizeof out->what); }
            *m = t;
            return true;
        }
        return false;                                      /* the snap stage was clean: snapping won't mend the layers */
    }
    for (int s = MI_SNAP_ITERS; s <= MI_SNAP_FINER; s++) {
        if (tried & (1u << s)) continue;
        out->step = s; out->layersOnly = false;
        if (s == MI_SNAP_ITERS) {
            mo_set(ov, "system/snappyHexMeshDict", "snapControls/nSolveIter", "100");
            mo_set(ov, "system/snappyHexMeshDict", "snapControls/nRelaxIter", "8");
            mo_set(ov, "system/snappyHexMeshDict", "snapControls/nFeatureSnapIter", "15");
            snprintf(out->what, sizeof out->what, "%s: snapControls nSolveIter 100, nRelaxIter 8, nFeatureSnapIter 15 (Advanced panel)", MI_STEP_NAME[s]);
        } else {
            m->minPct /= 2;
            snprintf(out->what, sizeof out->what, "%s: minimum surface size %.3g %% of the base (was %.3g %%)", MI_STEP_NAME[s], m->minPct, 2 * m->minPct);
        }
        return true;
    }
    return false;
}
