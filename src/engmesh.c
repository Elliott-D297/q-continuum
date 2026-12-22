/* engmesh.c -- the cylinder's mesh from the engine definition; see engmesh.h and docs/ENGINE_PLAN.md (E1). The blocks follow
 * the X15 cases' own (X15_H2_Engine/tools/make_case2d.py and make_case3d_les.py), which ran in XiDyMFoam. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engmesh.h"
#include "pl_util.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CORE   0.38        /* half the core square's side over the radius it sits in; its sides bow out by BULGE */
#define BULGE  1.12
#define ARC    1.0536      /* cells along a quarter arc = ARC R / cell: the plane's mean cell is then `cell` across */
#define RADIAL 1.07        /* the rings' cells, radially, over `cell` (the core's are finer: together they average `cell`) */

static int count(double v) { return v < 1 ? 1 : v > 100000 ? 100000 : (int)lround(v); }

double eng_gap_min(const EngineDef *e)
{
    double t = fmin(eng_travel(e, e->start), eng_travel(e, e->end));
    if (e->start <= 0 && e->end >= 0) t = 0;
    if (e->start <= -360 || e->end >= 360) t = 0;                     /* the gas-exchange TDC */
    return eng_clearance(e) + t;
}
double eng_gap_max(const EngineDef *e)
{
    double t = fmax(eng_travel(e, e->start), eng_travel(e, e->end));
    if ((e->start <= -180 && e->end >= -180) || (e->start <= 180 && e->end >= 180)) t = e->stroke;
    return eng_clearance(e) + t;
}

bool eng_mesh_info(const EngineDef *e, EngMeshInfo *in, char *err, int cap)
{
    memset(in, 0, sizeof *in);
    bool bowl = e->crown == ECROWN_BOWL;
    double R = e->bore / 2, rb = bowl ? e->bowlDia / 2 : R, d = e->cell, gap;
#define NO(...) do { snprintf(err, (size_t)cap, __VA_ARGS__); return false; } while (0)
    if (!(e->bore > 0 && e->stroke > 0 && e->cr > 1)) NO("The bore, the stroke and a compression ratio above 1 come first.");
    if (!(e->rod > e->stroke / 2)) NO("The connecting rod must be longer than half the stroke (%.1f mm).", e->stroke * 500);
    if (!(e->start < e->end)) NO("The crank window must end after it starts.");
    if (bowl && !(e->bowlDia > 0 && e->bowlDepth > 0 && e->bowlDia < e->bore)) NO("The bowl needs a depth, and a diameter smaller than the bore.");
    if (bowl && e->bowlDia > 0.95 * e->bore) NO("The bowl leaves less than 2.5 %% of the bore as a rim: make it narrower.");
    gap = eng_clearance(e);
    if (!(gap > 0)) NO("The bowl (%.1f cc) holds more than the clearance volume (%.1f cc): lower the compression ratio or make the bowl smaller.", eng_bowl_volume(e) * 1e6, eng_vc(e) * 1e6);
    if (!(d >= ENM_CELL_LO && d <= ENM_CELL_HI)) NO("Give a cell size from %g to %g mm.", ENM_CELL_LO * 1e3, ENM_CELL_HI * 1e3);
    if (d > R / 4) NO("Cells of %.3g mm leave fewer than 4 across the radius: make them smaller.", d * 1e3);
    in->gapStart = eng_clearance(e) + eng_travel(e, e->start);
    in->gapMin = eng_gap_min(e); in->gapMax = eng_gap_max(e);
    /* square on (geometric) average between the start and the smallest gap: a start far from TDC gives cells taller than
       wide there and flatter at TDC, by the same factor */
    in->nGap = count(sqrt(in->gapStart * in->gapMin) / d);
    if (in->nGap < 4) NO("Cells of %.3g mm leave %d between the crown and the head: use %.2g mm or less.", d * 1e3, in->nGap, sqrt(in->gapStart * in->gapMin) / 4 * 1e3);
    in->hStart = in->gapStart / in->nGap; in->hMin = in->gapMin / in->nGap; in->hMax = in->gapMax / in->nGap;
    in->nBowl = bowl ? count(e->bowlDepth / d) : 0;
    double side;
    if (e->mesh == EMESH_2D) {
        in->nRad = count((rb - ENM_AXIS_HOLE) / d);
        in->nRing = bowl ? count((R - rb) / d) : 0;
        side = (rb - ENM_AXIS_HOLE) / in->nRad;
        if (bowl) side = fmin(side, (R - rb) / in->nRing);
        in->cells = (double)in->nRad * (in->nGap + in->nBowl) + (double)in->nRing * in->nGap;
    } else {
        /* with a bowl the core sits inside it, and the arc's cells are shared between its edge and the liner */
        in->nCore = 2 * count(ARC * sqrt(rb * R) / d / 2);
        in->nRad = count((1 - 0.5 * CORE * (BULGE + sqrt(2))) * rb / (RADIAL * d));
        in->nRing = bowl ? count((R - rb) / (RADIAL * d)) : 0;
        side = 2 * CORE * rb / in->nCore;
        side = fmin(side, (1 - CORE * sqrt(2)) * rb / in->nRad);
        if (bowl) side = fmin(side, (R - rb) / in->nRing);
        double plane = (double)in->nCore * in->nCore + 4.0 * in->nCore * in->nRad;
        in->cells = plane * (in->nGap + in->nBowl) + 4.0 * in->nCore * in->nRing * in->nGap;
    }
    in->smallest = fmin(side, in->hMin);
    if (bowl) in->smallest = fmin(in->smallest, e->bowlDepth / in->nBowl);
    if (in->cells > 2e9) NO("That is %.3g cells: make them larger.", in->cells);
    return true;
#undef NO
}

double eng_mesh_cell_for(const EngineDef *e, double cells)
{
    EngineDef t = *e; EngMeshInfo in; char err[256];
    double lo = ENM_CELL_LO, hi = ENM_CELL_HI;
    if (!(cells > 0)) return 0;
    /* the largest size that can be meshed, then the finest within the budget: the count falls as the size grows */
    for (int i = 0; i < 60; i++) {
        double mid = sqrt(lo * hi);
        t.cell = mid;
        bool ok = eng_mesh_info(&t, &in, err, sizeof err);
        bool tooCoarse = !ok && (mid > e->bore / 8 || (in.nGap > 0 && in.nGap < 4));
        if (tooCoarse || (ok && in.cells <= cells)) hi = mid; else lo = mid;
    }
    /* up to four figures: the search ends on the edge where a count changes, and a size there comes back from engine.ini
       (8 figures) on the other side of it, as another mesh */
    double u = pow(10, floor(log10(hi)) - 3);
    char num[32]; snprintf(num, sizeof num, "%.4g", ceil(hi / u * (1 - 1e-12)) * u);
    t.cell = strtod(num, NULL);
    return eng_mesh_info(&t, &in, err, sizeof err) && in.cells <= cells ? t.cell : 0;
}

/* The X15 runs, 16 cores: XiDyMFoam on 992 800 hexes took 2.92 s a step (47 core-us per cell and step) at 5 us, an acoustic
   Courant number of about 10 on its smallest cells; larger ones went unstable in some of the 2-D runs. The step is the
   smaller of that and a flow Courant number of 0.2 at four times the mean piston speed. */
void eng_mesh_cost(const EngineDef *e, const EngMeshInfo *in, EngCost *c)
{
    memset(c, 0, sizeof *c);
    if (!(e->rpm > 0 && in->smallest > 0 && e->end > e->start)) return;
    EngMixture mx; eng_mixture(e, &mx);
    double T, p; eng_motored(e, fmax(e->start, fmin(0, e->end)), &T, &p);
    if (e->study != ES_MOTORED && mx.cv > 0) T += mx.qIn / mx.cv;
    double sound = sqrt(e->k * mx.R * T);
    c->dt = fmin(10 * in->smallest / sound, 0.2 * in->smallest / (4 * eng_mean_speed(e)));
    c->steps = (e->end - e->start) / (6 * e->rpm) / c->dt;
    c->coreHours = c->steps * in->cells * 47e-6 / 3600;
}

/* ---------------------------------------------------------------- the blocks */
static int vert(BmModel *m, double x, double y, double z) { double *v = m->v[m->nv]; v[0] = x; v[1] = y; v[2] = z; return m->nv++; }

static void block(BmModel *m, const int v[8], int a, int b, int c)
{
    BmBlock *k = &m->b[m->nb++];
    memset(k, 0, sizeof *k);
    memcpy(k->v, v, sizeof k->v);
    k->n[0] = a; k->n[1] = b; k->n[2] = c; k->kind = BG_SIMPLE;
    for (int i = 0; i < 3; i++) { k->g[i].n = 1; k->g[i].len[0] = k->g[i].cells[0] = k->g[i].ratio[0] = 1; }
}

static int patch(BmModel *m, const char *name, const char *type)
{
    BmPatch *p = &m->p[m->np];
    memset(p, 0, sizeof *p);
    pl_strlcpy(p->name, name, sizeof p->name); pl_strlcpy(p->type, type, sizeof p->type);
    return m->np++;
}

static void face(BmModel *m, int p, int a, int b, int c, int d)
{
    int *f = m->p[p].f[m->p[p].nf++];
    f[0] = a; f[1] = b; f[2] = c; f[3] = d;
}

static void arc(BmModel *m, int a, int b, double x, double y, double z)
{
    BmEdge *e = &m->e[m->ne++];
    memset(e, 0, sizeof *e);
    e->kind = BE_ARC; e->a = a; e->b = b; e->np = 1;
    e->p[0][0] = x; e->p[0][1] = y; e->p[0][2] = z;
}

/* the wedge: columns r[0..nc] (axis hole, bowl edge, liner) at levels y (bowl floor, crown, head) */
static void wedge(const EngineDef *e, const EngMeshInfo *in, double yp, double yh, BmModel *m)
{
    bool bowl = e->crown == ECROWN_BOWL;
    double r[3] = { ENM_AXIS_HOLE, bowl ? e->bowlDia / 2 : e->bore / 2, e->bore / 2 }, y[3] = { yp - e->bowlDepth, yp, yh };
    double h = ENM_WEDGE_DEG * M_PI / 360;
    int nc = bowl ? 2 : 1, V[3][3][2];                                /* column, level, side (0 at z < 0) */
    memset(V, -1, sizeof V);
    for (int l = bowl ? 0 : 1; l < 3; l++) for (int c = 0; c <= nc; c++) {
        if (l == 0 && c == 2) continue;                               /* no gas under the rim */
        for (int s = 0; s < 2; s++) V[c][l][s] = vert(m, r[c] * cos(h), y[l], (s ? 1 : -1) * r[c] * sin(h));
    }
    int pi = patch(m, "piston", "wall"), hd = patch(m, "head", "wall"), ln = patch(m, "liner", "wall"), ax = patch(m, "axis", "patch");
    int fr = patch(m, "front", "wedge"), bk = patch(m, "back", "wedge");
    for (int l = bowl ? 0 : 1; l < 2; l++) for (int c = 0; c < nc; c++) {
        if (l == 0 && c == 1) continue;
        int a0 = V[c][l][0], b0 = V[c + 1][l][0], c0 = V[c + 1][l + 1][0], d0 = V[c][l + 1][0];
        int a1 = V[c][l][1], b1 = V[c + 1][l][1], c1 = V[c + 1][l + 1][1], d1 = V[c][l + 1][1];
        const int v[8] = { a0, b0, c0, d0, a1, b1, c1, d1 };
        block(m, v, c ? in->nRing : in->nRad, l ? in->nGap : in->nBowl, 1);
        face(m, bk, a0, d0, c0, b0); face(m, fr, a1, b1, c1, d1);
        if (c == 0) face(m, ax, a0, a1, d1, d0);
        if (l == 0) face(m, pi, b0, c0, c1, b1);                      /* the bowl's side */
        if (c == nc - 1 && l == 1) face(m, ln, b0, c0, c1, b1);
        if (l == 0 || c == 1 || !bowl) face(m, pi, a0, b0, b1, a1);   /* the bowl's floor, the rim, or the flat crown */
        if (l == 1) face(m, hd, d0, d1, c1, c0);
    }
}

/* the O-grid: rings of four points at 45 degrees (core corners, bowl edge, liner) at the same levels. In the plane
   (p, q) = (x, -z), so p, q, y is right-handed and the blocks' third direction is up */
static void ogrid(const EngineDef *e, const EngMeshInfo *in, double yp, double yh, BmModel *m)
{
    bool bowl = e->crown == ECROWN_BOWL;
    double R = e->bore / 2, rb = bowl ? e->bowlDia / 2 : R, half = CORE * rb;
    double rad[3] = { half * sqrt(2), rb, R }, y[3] = { yp - e->bowlDepth, yp, yh };
    int nr = bowl ? 3 : 2, V[3][3][4];                                /* ring, level, corner */
    memset(V, -1, sizeof V);
    for (int l = bowl ? 0 : 1; l < 3; l++) for (int g = 0; g < nr; g++) {
        if (l == 0 && g == 2) continue;
        for (int k = 0; k < 4; k++) {
            double a = (225 + 90 * k) * M_PI / 180;
            V[g][l][k] = vert(m, rad[g] * cos(a), y[l], -rad[g] * sin(a));
        }
        for (int k = 0; k < 4; k++) {
            double a = (270 + 90 * k) * M_PI / 180, ra = g ? rad[g] : BULGE * half;
            arc(m, V[g][l][k], V[g][l][(k + 1) % 4], ra * cos(a), y[l], -ra * sin(a));
        }
    }
    int pi = patch(m, "piston", "wall"), hd = patch(m, "head", "wall"), ln = patch(m, "liner", "wall");
    for (int l = bowl ? 0 : 1; l < 2; l++) {
        int n3 = l ? in->nGap : in->nBowl, *lo = V[0][l], *hi = V[0][l + 1];
        const int v[8] = { lo[0], lo[1], lo[2], lo[3], hi[0], hi[1], hi[2], hi[3] };
        block(m, v, in->nCore, in->nCore, n3);
        if (l == 0 || !bowl) face(m, pi, lo[0], lo[3], lo[2], lo[1]);
        if (l == 1) face(m, hd, hi[0], hi[1], hi[2], hi[3]);
        for (int g = 0; g + 1 < nr; g++) {
            if (l == 0 && g == 1) continue;
            for (int k = 0; k < 4; k++) {
                int j = (k + 1) % 4;
                int a = V[g][l][j], b = V[g][l][k], c = V[g + 1][l][k], d = V[g + 1][l][j];
                int a1 = V[g][l + 1][j], b1 = V[g][l + 1][k], c1 = V[g + 1][l + 1][k], d1 = V[g + 1][l + 1][j];
                const int w[8] = { a, b, c, d, a1, b1, c1, d1 };
                block(m, w, in->nCore, g ? in->nRing : in->nRad, n3);
                if (l == 0 || g == 1 || !bowl) face(m, pi, a, d, c, b);
                if (l == 1) face(m, hd, a1, b1, c1, d1);
                if (l == 0) face(m, pi, c, d, d1, c1);                /* the bowl's side */
                else if (g == nr - 2) face(m, ln, c, d, d1, c1);
            }
        }
    }
}

bool eng_mesh_model(const EngineDef *e, BmModel *m, char *err, int cap)
{
    EngMeshInfo in;
    bm_init(m);
    if (!eng_mesh_info(e, &in, err, cap)) return false;
    double yh = eng_clearance(e), yp = -eng_travel(e, e->start);
    if (e->mesh == EMESH_2D) wedge(e, &in, yp, yh, m); else ogrid(e, &in, yp, yh, m);
    return true;
}

char *eng_mesh_dict(const EngineDef *e, const BmModel *m)
{
    char note[600];
    int k = snprintf(note, sizeof note, "Engine cylinder at %g deg crank (0 = firing TDC), from engine.ini: bore %.5g mm, stroke %.5g mm, rod %.5g mm, CR %.4g, ",
                     e->start, e->bore * 1e3, e->stroke * 1e3, e->rod * 1e3, e->cr);
    if (e->crown == ECROWN_BOWL) k += snprintf(note + k, sizeof note - (size_t)k, "bowl %.4g x %.4g mm, ", e->bowlDia * 1e3, e->bowlDepth * 1e3);
    snprintf(note + k, sizeof note - (size_t)k, "cells %.4g mm. The axis is y; y = 0 is the crown at TDC, the head is at y = %.5g mm.", e->cell * 1e3, eng_clearance(e) * 1e3);
    return bm_write(m, note);
}

#define HDR(obj) "FoamFile { version 2.0; format ascii; class dictionary; object " obj "; }\n\n"
bool eng_case_write(const char *dir, const EngineDef *e, char *err, int cap)
{
    BmModel *m = malloc(sizeof *m);
    if (!m) { snprintf(err, (size_t)cap, "Out of memory"); return false; }
    bool ok = eng_mesh_model(e, m, err, cap);
    char *dict = ok ? eng_mesh_dict(e, m) : NULL;
    free(m);
    if (!ok) return false;
    char cd[900];
    double dt = 1 / (6 * e->rpm);                                     /* one degree */
    snprintf(cd, sizeof cd, HDR("controlDict") "// Time 0 is %g deg crank and the end is %g deg, at %g rpm (engine.ini).\napplication     XiDyMFoam;\n"
             "startFrom       latestTime;\nstartTime       0;\nstopAt          endTime;\nendTime         %.8g;\ndeltaT          1e-07;\n"
             "writeControl    adjustable;\nwriteInterval   %.8g;    // 5 deg crank\nwriteFormat     binary;\nwritePrecision  8;\nrunTimeModifiable true;\n"
             "adjustTimeStep  yes;\nmaxCo           0.2;\n", e->start, e->end, e->rpm, (e->end - e->start) * dt, 5 * dt);
    const char *F[][2] = {
        { "system/controlDict", cd },
        { "system/fvSchemes", HDR("fvSchemes") "ddtSchemes { default Euler; }\ngradSchemes { default Gauss linear; }\ndivSchemes { default none; }\n"
          "laplacianSchemes { default Gauss linear corrected; }\ninterpolationSchemes { default linear; }\nsnGradSchemes { default corrected; }\n" },
        { "system/fvSolution", HDR("fvSolution") "solvers {}\nPIMPLE {}\n" },
        { "system/blockMeshDict", dict },
        { "mesher/blocks.ini", "# Q-Continuum, Mesh > Block builder: system/blockMeshDict was written from engine.ini\ntemplate = engine\n" },
        { "constant/.keep", "" } };
    for (size_t i = 0; ok && i < sizeof F / sizeof F[0]; i++) {
        char p[PL_PATH], d[PL_PATH]; pl_join(p, sizeof p, dir, F[i][0]); pl_dirname(d, sizeof d, p);
        if (!pl_mkdirs(d) || !pl_write_file(p, F[i][1], strlen(F[i][1]))) { snprintf(err, (size_t)cap, "Could not write %s", F[i][0]); ok = false; }
    }
    free(dict);
    if (ok && !eng_save(dir, e)) { snprintf(err, (size_t)cap, "Could not write engine.ini"); ok = false; }
    return ok;
}
