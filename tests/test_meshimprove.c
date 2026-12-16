/* test_meshimprove.c -- iterative meshing (meshimprove.h): the passes read from the user's intake's logs (2026-12-14:
   4 layers 3.1 wall cells thick, 1207 illegal faces after the layer stage, checkMesh failing 5 checks; the same layer
   stage with one layer 0.74 of the cell: none), compared, and the changes chosen */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "meshimprove.h"
#include "meshagent.h"
#include "pl_util.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b, rel, what) CHECK(fabs((double)(a) - (double)(b)) <= (rel) * fabs((double)(b)), "%s: %.6g, expected %.6g", what, (double)(a), (double)(b))

static char *rd(const char *dir, const char *name)
{
    char p[1024]; snprintf(p, sizeof p, "%s/%s", dir, name);
    char *t = pl_read_file(p, NULL);
    if (!t) { printf("FAIL: cannot read %s\n", p); exit(1); }
    return t;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "tests/data/meshimprove";
    char *snap = rd(dir, "snap_clean.log"), *l4 = rd(dir, "layers_4.log"), *l1 = rd(dir, "layers_1.log"), *ck = rd(dir, "check_4layers.log");

    /* snappy's own final checks */
    CHECK(mi_illegal(snap) == 0, "snap stage clean: %ld", mi_illegal(snap));
    CHECK(mi_illegal(l4) == 1207, "4 layers: %ld illegal faces, expected 1207", mi_illegal(l4));
    /* of those, defects: pyramid volume 42, tet quality 104, concavity 1, weights 3, volume ratio 1, twist 1 = 152 (the other
       1055: non-orthogonality over snappy's 65, left to checkMesh's numbers) */
    CHECK(mi_defects(l4) == 152, "4 layers: %ld defects, expected 152", mi_defects(l4));
    CHECK(mi_defects(snap) == 0 && mi_defects(NULL) == -1, "snap clean: no defects; no log: -1");
    CHECK(mi_illegal(l1) == 0, "1 layer: %ld", mi_illegal(l1));
    CHECK(mi_illegal("no such line") == -1, "no final check: -1");

    /* layer coverage, faces-weighted: wall_1 223698 faces 3.81 of 4, wall_6 19772 1.76 ... */
    double a, g;
    CHECK(mi_layer_cover(l4, &a, &g), "4-layer table read");
    NEAR(a, 4, 1e-9, "layers asked");
    double fw = 223698 + 31648 + 30960 + 30274 + 29588 + 19772;
    double gw = (223698 * 3.81 + 31648 * 3.79 + 30960 * 3.57 + 30274 * 3.78 + 29588 * 3.64 + 19772 * 1.76) / fw;
    NEAR(g, gw, 1e-6, "layers grown, faces-weighted");
    CHECK(mi_layer_cover(l1, &a, &g) && fabs(a - 1) < 1e-9 && g > 0.99, "1 layer: %g of %g", g, a);

    /* the passes */
    MeshPass bad, good;
    mi_read(snap, l4, ck, &bad);
    CHECK(bad.have && !bad.meshOk && bad.failed == 5, "4 layers: checkMesh failed %d, expected 5", bad.failed);
    CHECK(bad.inside == 40 + 281, "inside out: %ld (40 cells + 281 pyramids)", bad.inside);
    CHECK(bad.cells == 2970756, "cells %ld", bad.cells);
    NEAR(bad.nonOrtho, 173.5, 0.01, "worst non-orthogonality");
    CHECK(!mi_clean(&bad), "4 layers not clean");
    mi_read(snap, l1, "    cells:            1997446\n\nMesh OK.\n", &good);
    CHECK(mi_clean(&good), "1 layer clean");
    CHECK(mi_cmp(&good, &bad) < 0 && mi_cmp(&bad, &good) > 0, "the clean pass is the better");
    char s[300];
    mi_summary(&bad, s, sizeof s);
    CHECK(strstr(s, "5 failed checks") && strstr(s, "321 inside out") && strstr(s, "152 illegal faces") && strstr(s, "2.97 M cells"), "summary: %s", s);
    mi_summary(&good, s, sizeof s);
    CHECK(!strncmp(s, "Mesh OK", 7) && strstr(s, "1 of 1 layers"), "summary: %s", s);

    /* the ladder on the intake's settings: base 2.5 mm, 4 layers 98.96 % of it at 1.2, walls 0.625 mm (even).
       Stack 2.474 / 0.625 = 3.96 cells asked; the writer holds the outer layer to 1 cell: 1 / outer share
       (1.2^3 x 0.2 / (1.2^4 - 1) = 0.3219) = 3.107 cells, first 3.107 x 0.2 / 1.0736 = 0.5787 cell (0.3617 mm).
       Held to one cell keeping it: 2 layers would be 0.5787 x 2.2 = 1.273 > 1, so one, 0.5787 of the cell */
    MeshCfg m; memset(&m, 0, sizeof m);
    m.mesher = MESHER_SNAPPY; m.base = 0.0025; m.targetPct = 100; m.minPct = 25; m.prism = true; m.layers = 4;
    m.prismPct = 98.9607; m.stretch = 1.2; m.evenLayers = -1; m.evenAuto = true; m.maxNonOrtho = 65; m.maxSkew = 4;
    double h = mesher_layer_cell(&m);
    NEAR(h, 0.000625, 1e-9, "wall cell");
    MeshOverrides ov; mo_init(&ov);
    MiChange ch;
    CHECK(mi_next(&bad, 0, &m, h, true, &ov, NULL, &ch), "a change after the bad pass");
    CHECK(ch.step == MI_STACK_1 && ch.layersOnly, "first: stack to one cell, layers only (step %d)", ch.step);
    CHECK(m.layers == 1, "one layer fits: %d", m.layers);
    NEAR(m.prismPct * m.base / 100 / h, 0.5787, 0.002, "the first layer kept (0.5787 of the cell)");
    CHECK(m.evenLayers == 1, "even surface cells pinned, so the snapped mesh still fits");
    CHECK(strstr(ch.what, "1 layer from 362 µm"), "what: %s", ch.what);
    unsigned tried = 1u << MI_STACK_1;
    /* the next: 0.75 of a cell is met, one layer 0.5 to 0.75 too: snappy's skewness held to checkMesh's (a layers-only pass)
       before the layers go */
    MeshOverrides ovs; mo_init(&ovs);
    { MeshCfg mm = m; CHECK(mi_next(&bad, tried, &mm, h, true, &ovs, NULL, &ch) && ch.step == MI_QUAL_SKEW && ch.layersOnly, "then skewness held (step %d)", ch.step); }
    mo_free(&ovs);
    tried |= 1u << MI_QUAL_SKEW;
    CHECK(mi_next(&bad, tried, &m, h, true, &ov, NULL, &ch) && ch.step == MI_LAYERS_OFF, "then no layers (step %d)", ch.step);
    /* from 4 layers 3.1 cells thick, with the stack steps tried: one layer of 0.5787 of the cell (kept: in 0.5 to 0.75) */
    MeshCfg m4 = m; m4.prism = true; m4.layers = 4; m4.prismPct = 98.9607; m4.stretch = 1.2;
    CHECK(mi_next(&bad, 1u << MI_STACK_1 | 1u << MI_STACK_06, &m4, h, true, &ov, NULL, &ch) && ch.step == MI_ONE_LAYER && m4.layers == 1, "one layer (step %d)", ch.step);
    NEAR(m4.prismPct * m4.base / 100 / h, 0.5787, 0.002, "one layer, its thickness kept");
    m.prism = true;
    tried |= 1u << MI_STACK_06 | 1u << MI_ONE_LAYER;
    CHECK(mi_next(&bad, tried, &m, h, true, &ov, NULL, &ch) && ch.step == MI_LAYERS_OFF && !m.prism && !ch.layersOnly, "then no layers");
    tried |= 1u << MI_LAYERS_OFF;
    CHECK(!mi_next(&bad, tried, &m, h, true, &ov, NULL, &ch), "nothing left for the layers (snapping can't mend them)");
    /* a clean mesh: quality (m has no layers now: the whole mesh with non-orthogonality held lower) */
    { MeshOverrides og; mo_init(&og); MeshCfg mg = m;
      CHECK(mi_next(&good, 0, &mg, h, true, &og, NULL, &ch) && ch.step == MI_QUAL_WHOLE && !ch.layersOnly, "a clean mesh: quality next (step %d)", ch.step);
      mo_free(&og); }

    /* the mini intake (t_mesh_improve): 5 mm cells (not even), 10 layers 300 % of the base at 1.2. As written: outer share
       1.2^9 x 0.2 / (1.2^10 - 1) = 0.1988, outer 3 x 0.1988 = 0.596 (no clamp), first 3 x 0.2 / 5.1917 = 0.1156 cell
       (578 µm). Held to one cell: 5 layers at 1.2 would be 0.860 but their outer 0.1156 x 1.2^4 = 0.240 is under 0.3
       (the writer would thicken it and the first with it); growing by 1.27: outer 0.3007, stack 0.1156 x (1.27^5 - 1)
       / 0.27 = 0.986 cell; 6 layers don't fit even at 1.2 (1.148) */
    MeshCfg m3; memset(&m3, 0, sizeof m3);
    m3.mesher = MESHER_SNAPPY; m3.base = 0.005; m3.targetPct = 100; m3.minPct = 25; m3.prism = true; m3.layers = 10;
    m3.prismPct = 300; m3.stretch = 1.2; m3.evenLayers = 0;
    double h3 = mesher_layer_cell(&m3);
    NEAR(h3, 0.005, 1e-9, "mini intake wall cell");
    double first0 = mesher_layer_rel(&m3, NULL) * 0.2 / (pow(1.2, 10) - 1);
    NEAR(first0, 0.1156, 0.002, "mini intake first layer, cells");
    CHECK(mi_next(&bad, 0, &m3, h3, false, &ov, NULL, &ch) && ch.step == MI_STACK_1, "mini intake: stack to one cell");
    CHECK(m3.layers == 5 && fabs(m3.stretch - 1.27) < 1e-6, "5 layers growing by 1.27: %d, %g", m3.layers, m3.stretch);
    double out3; double T3 = mesher_layer_rel(&m3, &out3);
    NEAR(T3, 0.986, 0.003, "as written: the stack");
    NEAR(T3 * 0.27 / (pow(1.27, 5) - 1), first0, 0.002, "as written: the first layer kept");
    CHECK(out3 >= 0.3, "as written: the outer layer %g at 0.3 or more (not thickened)", out3);

    /* the intake with one layer 0.58 of the cell (iterative meshing's pass 2 there, 2026-12-14): checkMesh fails only on
       5 skewed faces (8.96), nothing inside out. Not severe: better than the 4 layers, and the layers are not given up for
       it (the run then had removed them all for a "Mesh OK") */
    char *sk = rd(dir, "check_1layer_skew.log");
    MeshPass one;
    mi_read(snap, l1, sk, &one);
    CHECK(one.have && !one.meshOk && one.failed == 1 && one.inside == 0 && !one.severe, "one layer: 1 failed check, not severe");
    CHECK(bad.severe, "4 layers: severe (cells inside out)");
    CHECK(mi_cmp(&one, &bad) < 0, "one layer beats four");
    MeshCfg m5 = m4;                                       /* one layer of 0.5787 */
    /* the intake's one layer with 5 skewed boundary faces: snappy held to checkMesh's skewness first (measured: Mesh OK, the
       layers kept), the layer stage only */
    MeshOverrides o1; mo_init(&o1);
    CHECK(mi_next(&one, 0, &m5, h, true, &o1, NULL, &ch) && ch.step == MI_QUAL_SKEW && ch.layersOnly, "skewed faces: skewness held (step %d)", ch.step);
    CHECK(mo_get(&o1, "system/meshQualityDict", "maxBoundarySkewness") && !strcmp(mo_get(&o1, "system/meshQualityDict", "maxBoundarySkewness"), "4"), "maxBoundarySkewness 4");
    CHECK(mi_strict(&o1), "held tighter than OpenFOAM's: strict");
    /* held already: the stack (no change: 0.58 of a cell), one layer (in 0.5-0.75), no layers (not severe): nothing left */
    CHECK(!mi_next(&one, 0, &m5, h, true, &o1, NULL, &ch), "nothing more to try: no layers is not for a skewed face (step %d)", ch.step);
    /* the same pass passing checkMesh with snappy's 2 illegal faces against its own tighter limits: clean, and a quality round
       lowers maxNonOrtho: 5 under 65 = 60, or 2 under the worst 64.7 = 62: 60 */
    MeshPass q = one; q.meshOk = true; q.failed = 0; q.skew = 3.69; q.layerIllegal = 0; q.strict = true;
    CHECK(mi_clean(&q), "clean: checkMesh OK, no defects, nothing over 70°");
    { MeshPass q70 = q; q70.nonOrtho = 72.4; CHECK(!mi_clean(&q70), "a face over 70°: not clean"); }
    MeshCfg m6 = m5;
    CHECK(mi_next(&q, 0, &m6, h, true, &o1, NULL, &ch) && ch.step == MI_QUAL_NONORTHO && ch.layersOnly, "quality: non-orthogonality (step %d)", ch.step);
    CHECK(!strcmp(mo_get(&o1, "system/meshQualityDict", "maxNonOrtho"), "60"), "maxNonOrtho 60: %s", mo_get(&o1, "system/meshQualityDict", "maxNonOrtho"));
    /* again from the result (worst 56.4): min(60 - 5, 56.4 - 2) = 54 */
    MeshPass q2 = q; q2.nonOrtho = 56.4;
    CHECK(mi_next(&q2, 0, &m6, h, true, &o1, NULL, &ch) && ch.step == MI_QUAL_NONORTHO && !strcmp(mo_get(&o1, "system/meshQualityDict", "maxNonOrtho"), "54"),
          "again: 54 (%s)", mo_get(&o1, "system/meshQualityDict", "maxNonOrtho"));
    /* the layer stage's change spent: the whole mesh */
    CHECK(mi_next(&q2, 1u << MI_QUAL_NONORTHO, &m6, h, true, &o1, NULL, &ch) && ch.step == MI_QUAL_WHOLE && !ch.layersOnly, "then the whole mesh (step %d)", ch.step);
    CHECK(mi_next(&q2, 1u << MI_QUAL_NONORTHO | 1u << MI_QUAL_WHOLE, &m6, h, true, &o1, NULL, &ch) && ch.step == MI_SNAP_ITERS, "then more snapping (step %d)", ch.step);
    /* down to 45 and no further */
    mo_set(&o1, "system/meshQualityDict", "maxNonOrtho", "45");
    /* 45 (its floor) and snapping already more: smoother transitions, 1.2 to 1.1 (3 to 5 cells between levels), then 1.07 */
    m6.volGrowth = 1.2;
    CHECK(mi_next(&q2, 0, &m6, h, true, &o1, NULL, &ch) && ch.step == MI_SMOOTH && fabs(m6.volGrowth - 1.1) < 1e-12 && !ch.layersOnly && strstr(ch.what, "5 cells"),
          "smoother transitions: %s", ch.what);
    CHECK(mi_next(&q2, 0, &m6, h, true, &o1, NULL, &ch) && ch.step == MI_SMOOTH && fabs(m6.volGrowth - 1.07) < 1e-12, "then 1.07");
    CHECK(!mi_next(&q2, 0, &m6, h, true, &o1, NULL, &ch), "then nothing left (step %d)", ch.step);
    /* quality passes compared: non-orthogonality 1° apart, coverage first when layers are lost */
    MeshPass qa = q2, qb = q;
    CHECK(mi_cmp(&qa, &qb) < 0, "56.4° beats 64.7°");
    qa.layersGrown = 0.8;
    CHECK(mi_cmp(&qa, &qb) > 0, "but not when 20 %% of the layers went");
    mo_free(&o1);
    MeshPass nol = good; nol.layersAsked = nol.layersGrown = 0; nol.layerIllegal = -1;
    CHECK(mi_cmp(&one, &bad) < 0 && mi_cmp(&nol, &one) < 0, "a clean mesh still beats a flagged one");
    free(sk);

    /* the snap stage at fault: more snapping (overrides), then finer minimum cells */
    MeshPass sb = bad; sb.snapIllegal = 12;
    mo_free(&ov); mo_init(&ov);
    MeshCfg m2; memset(&m2, 0, sizeof m2); m2.mesher = MESHER_SNAPPY; m2.base = 0.0025; m2.targetPct = 100; m2.minPct = 25;
    CHECK(mi_next(&sb, 0, &m2, h, false, &ov, NULL, &ch) && ch.step == MI_SNAP_ITERS && !ch.layersOnly, "snap: more iterations");
    CHECK(mo_get(&ov, "system/snappyHexMeshDict", "snapControls/nSolveIter") && !strcmp(mo_get(&ov, "system/snappyHexMeshDict", "snapControls/nSolveIter"), "100"),
          "nSolveIter override");
    CHECK(mi_next(&sb, 1u << MI_SNAP_ITERS, &m2, h, false, &ov, NULL, &ch) && ch.step == MI_SNAP_FINER && fabs(m2.minPct - 12.5) < 1e-9, "snap: finer minimum");
    mo_free(&ov);

    /* the intake's 5 skewed faces (checkMesh's skewFaces, by foamToVTK): their centres, in 2 groups 4 wall cells apart or
       more? Faces at y 0.142, 0.1346, 0.1302 (z 0.018-0.033), 0.1351 (z 0.059), 0.178: 0.625 mm cells, link 2.5 mm: 5 alone.
       (skewFaces.vtk: the file's first 18 points as foamToVTK wrote them; the fifth face's last two corners filled in near
       its others, the copy having been cut) */
    char *vt = rd(dir, "skewFaces.vtk");
    MiFlagged fl; memset(&fl, 0, sizeof fl);
    CHECK(mi_flagged_add(&fl, vt) && fl.n == 5, "5 flagged faces read (%d)", fl.n);
    NEAR(fl.pt[0][1], 0.142391, 2e-4, "first face's centre y");
    MiCluster cl[8];
    int nc = mi_clusters(&fl, 4 * 0.000625, cl, 8);
    CHECK(nc == 5, "5 groups 2.5 mm apart (%d)", nc);
    /* 20 mm: the first three (10.6 and 9.2 mm apart) together; the fourth 26 mm from them, the fifth 43 mm: alone */
    nc = mi_clusters(&fl, 0.02, cl, 8);
    CHECK(nc == 3 && cl[0].n == 3 && cl[1].n == 1 && cl[2].n == 1, "at 20 mm: 3 + 1 + 1 (%d: %d)", nc, nc ? cl[0].n : 0);
    CHECK(!mi_flagged_add(&fl, "not a vtk file"), "other text refused");
    /* refinement there: a failing pass (5 skewed faces) whose skewness is held already and has no layers to change */
    MeshCfg mr = m5; mr.prism = false; mr.nZones = 6;
    MeshOverrides orf; mo_init(&orf); mo_set(&orf, "system/meshQualityDict", "maxBoundarySkewness", "4");
    MeshPass sk1 = one; sk1.layerIllegal = -1;             /* no layer stage: the snap stage's mesh */
    CHECK(mi_next(&sk1, 1u << MI_SNAP_ITERS, &mr, h, true, &orf, &fl, &ch) && ch.step == MI_REFINE && !ch.layersOnly, "refine (step %d)", ch.step);
    CHECK(mr.nZones == 8 && mr.zone[6].improve && mr.zone[6].kind == ZONE_SPHERE, "2 zones in the 2 free (%d)", mr.nZones);
    NEAR(mr.zone[6].sizePct * mr.base / 100, 0.0003125, 1e-9, "half the wall cell");
    CHECK(mr.zone[6].r >= 3 * h - 1e-12, "at least 3 cells across (%g)", mr.zone[6].r);
    /* again: the zones holding the faces a level finer, then one more, then no more (2 under the wall cell) */
    CHECK(mi_next(&sk1, 1u << MI_SNAP_ITERS, &mr, h, true, &orf, &fl, &ch) && ch.step == MI_REFINE && mr.nZones == 8, "again: deeper");
    NEAR(mr.zone[6].sizePct * mr.base / 100, 0.00015625, 1e-9, "a quarter of the wall cell");
    CHECK(!mi_next(&sk1, 1u << MI_SNAP_ITERS | 1u << MI_SNAP_FINER | 1u << MI_QUAL_WHOLE | 1u << MI_SMOOTH, &mr, h, true, &orf, &fl, &ch), "no deeper than 2 levels (step %d)", ch.step);
    mo_free(&orf); mi_flagged_free(&fl); free(vt);

    /* Ask Claude: an answer as the CLI gives it (--output-format json, structured_output), each change checked */
    char *aj = rd(dir, "agent_reply.json");
    MaReply ar;
    MeshCfg ma = m5; ma.nZones = 0;
    CHECK(ma_parse(aj, &ma, &ar) && ar.n == 8, "8 changes read (%d: %s)", ar.n, ar.err);
    NEAR(ar.cost, 0.4812, 1e-9, "the cost");
    CHECK(ar.ch[0].ok && ar.ch[1].ok && ar.ch[2].ok && !strcmp(ar.ch[2].value, "1.15"), "the good ones (a number value too)");
    CHECK(!ar.ch[3].ok && !ar.ch[4].ok && !ar.ch[5].ok && !ar.ch[6].ok, "controlDict, an unlisted key, out of range, a ';' refused: %s / %s / %s / %s",
          ar.ch[3].err, ar.ch[4].err, ar.ch[5].err, ar.ch[6].err);
    CHECK(ar.ch[7].ok && ar.nOk == 4, "the zone (%d ok)", ar.nOk);
    CHECK(!ar.layersOnly, "a zone: not layers only");
    MeshOverrides oa; mo_init(&oa); char aw[600];
    CHECK(ma_apply(&ar, &ma, &oa, aw, sizeof aw) == 4 && ma.layers == 3 && fabs(ma.stretch - 1.15) < 1e-12 && ma.nZones == 1 && ma.zone[0].improve,
          "applied: %s", aw);
    CHECK(!strcmp(mo_get(&oa, "system/meshQualityDict", "maxBoundarySkewness"), "4"), "the override");
    mo_free(&oa);
    CHECK(!ma_parse("{\"is_error\":true,\"result\":\"Not logged in\"}", &ma, &ar) && strstr(ar.err, "Not logged in"), "an error said: %s", ar.err);
    CHECK(!ma_parse("not json", &ma, &ar), "not json refused");
    free(aj);
    { Str b; str_init(&b); ma_brief(&b, &m5, h, "1. The mesh on disk: 5 failed checks\n"); CHECK(strstr(b.s, "prism_layers") && strstr(b.s, "5 failed"), "the brief"); str_free(&b); }

    /* the layers and the y+ (2026-12-16): the user's manifold, 5 layers at 1.3 that end at the corners (13 % whole there) */
    {
        MeshPass p; memset(&p, 0, sizeof p);
        p.have = p.meshOk = true; p.nonOrtho = 64.5; p.lay = true; p.full = 0.885; p.bare = 0.005; p.corner = 0.42; p.grown = 4.6;
        MeshPass w = p; w.full = 0.991; w.bare = 0.001; w.corner = 0.94; w.grown = 4.97; w.nonOrtho = 69;
        CHECK(mi_clean(&p) && !mi_layers_ok(&p, NULL) && mi_layers_ok(&w, NULL) && mi_yplus_ok(&w, NULL), "which run on");
        CHECK(mi_cmp(&w, &p) < 0 && mi_cmp(&p, &w) > 0, "layers round the corners win over 5 degrees");
        MeshPass bad2 = w; bad2.meshOk = false; bad2.failed = 5; CHECK(mi_cmp(&p, &bad2) < 0, "a mesh that fails never wins");
        MeshPass one = w; one.grown = 1; one.full = 1; CHECK(mi_cmp(&w, &one) < 0, "nor one layer everywhere over five");
        MeshCfg q; memset(&q, 0, sizeof q);
        q.mesher = MESHER_SNAPPY; q.base = 0.0025; q.targetPct = 100; q.minPct = 25; q.prism = true; q.layers = 5; q.prismPct = 95; q.stretch = 1.3; q.maxNonOrtho = 65; q.maxSkew = 4;
        double hq = mesher_layer_cell(&q); MeshOverrides o2; mo_init(&o2); MiChange c2; unsigned sp = 0;
        MiGoal tune = { .layersOnly = true }, gen = { 0 }, press = { .quality = true, .even = true, .finer = 2 };
        CHECK(mi_next_goal(&p, &tune, 0, &q, hq, false, &o2, NULL, &c2) && c2.step == MI_LAY_WRAP && c2.layersOnly && q.layerWrap && q.layers == 5, "round the corners first (step %d)", c2.step);
        sp |= 1u << c2.step;
        /* the tuner only ever changes the layer stage, and ends */
        int k = 0; MeshCfg z = q;
        while (mi_next_goal(&p, &tune, sp, &z, hq, false, &o2, NULL, &c2) && k < 40) { CHECK(c2.layersOnly && z.layers >= 1, "layers only (step %d)", c2.step); sp |= 1u << c2.step; k++; }
        CHECK(k < 40, "the tuner ends");
        z = q; CHECK(!mi_next_goal(&w, &gen, 0, &z, hq, false, &o2, NULL, &c2), "a Generate with its layers right goes no further");
        /* y+ 4 for resolved walls: a first layer a quarter as thick; these cells hold 0.12, so finer wall cells, when asked for */
        MeshPass y = w; y.yHave = y.yRes = true; y.yGoal = 1; y.yMed = 4; y.yOn = 0.1;
        CHECK(!mi_yplus_ok(&y, NULL) && mi_layer_score(&y) < mi_layer_score(&w), "the y+ counts");
        z = q; CHECK(mi_next_goal(&y, &press, 1u << MI_LAY_WRAP | 1u << MI_LAY_FIT, &z, hq, false, &o2, NULL, &c2) && c2.step == MI_LAY_CELLS && !c2.layersOnly && z.targetPct < 100, "finer wall cells (step %d)", c2.step);
        z = q; CHECK(!mi_next_goal(&y, &tune, 1u << MI_LAY_WRAP | 1u << MI_LAY_FIT | 1u << MI_LAY_FEWER, &z, hq, false, &o2, NULL, &c2) || c2.layersOnly, "the tuner doesn't refine");
        /* t_yfix's remesh: 6 layers together, y+ 2.1, corners bare; one at a time the first would be thicker: y+ 5.9 */
        MeshCfg b6 = q; b6.layerWrap = false; b6.layers = 6; b6.stretch = 1.3; b6.prismPct = 95;
        MeshPass y2 = p; y2.corner = 0.09; y2.full = 0.96; y2.yHave = y2.yRes = true; y2.yGoal = 1; y2.yMed = 2.1; y2.yOn = 0.17;
        z = b6; CHECK(!mi_next_goal(&y2, &gen, 0, &z, hq, false, &o2, NULL, &c2) || c2.step != MI_LAY_WRAP, "a Generate's own pass doesn't trade the y+ for the corners");
        z = b6; CHECK(mi_next_goal(&y2, &press, 1u << MI_LAY_FIT | 1u << MI_LAY_FEWER, &z, hq, false, &o2, NULL, &c2) && c2.step == MI_LAY_CELLS && z.layerWrap && z.targetPct < 100, "Improve: both, on finer cells (step %d)", c2.step);
        z = b6; CHECK(mi_next_goal(&y2, &tune, 0, &z, hq, false, &o2, NULL, &c2) && c2.step == MI_LAY_WRAP, "the tuner: the layers first");
        mo_free(&o2);
    }

    /* what is good enough, as the user has it (2026-12-16) */
    {   MeshPass p; memset(&p, 0, sizeof p);
        p.have = p.meshOk = true; p.nonOrtho = 66; p.skew = 3; p.layerIllegal = 0; p.lay = true; p.full = 0.885; p.bare = 0.005; p.corner = 0.42; p.grown = 4.6;
        p.yHave = p.yRes = true; p.yGoal = 1; p.yMed = 4; p.yOn = 0.1;
        MiWant any = { 0, 0, 0, 70 }, some = { 0.85, 0.4, 0, 70 }, flat = { 0, 0, 0, 60 }, half = { 0.5, 0, 0, 70 };
        CHECK(!mi_good(&p, NULL) && mi_good(&p, &any) && mi_good(&p, &some) && !mi_good(&p, &flat), "the targets decide");
        MeshPass b = p; b.bare = 0.04; CHECK(!mi_good(&b, &some) && mi_good(&b, &half), "bare wall goes with how much was asked");
        MeshPass f = p; f.meshOk = false; f.failed = 1; CHECK(!mi_good(&f, &any), "checkMesh has to pass whatever was asked");
        MeshCfg q; memset(&q, 0, sizeof q);
        q.mesher = MESHER_SNAPPY; q.base = 0.0025; q.targetPct = 100; q.minPct = 25; q.prism = true; q.layers = 5; q.prismPct = 95; q.stretch = 1.3; q.maxNonOrtho = 65; q.maxSkew = 4;
        double h = mesher_layer_cell(&q); MeshOverrides o; mo_init(&o); MiChange c; MeshCfg z = q;
        MiGoal g = { .want = &any }; CHECK(!mi_next_goal(&p, &g, 0, &z, h, false, &o, NULL, &c), "nothing asked for: nothing to change");
        g.want = &flat; z = q; CHECK(mi_next_goal(&p, &g, 0, &z, h, false, &o, NULL, &c) && c.step == MI_QUAL_NONORTHO && c.layersOnly, "flatter faces asked for (step %d)", c.step);
        g.layersOnly = true; z = q; CHECK(!mi_next_goal(&p, &g, 1u << MI_QUAL_NONORTHO, &z, h, false, &o, NULL, &c), "the tuner leaves the rest of the mesh");
        mo_free(&o);
    }

    /* an older case's mesher.ini: the 4 it was given isn't a choice, another number is; the targets round-trip */
    {   char d[] = "/tmp/qc-mi-XXXXXX", p[PL_PATH], md[PL_PATH];
        CHECK(mkdtemp(d) != NULL, "a folder");
        pl_join(md, sizeof md, d, "mesher"); pl_mkdirs(md); pl_join(p, sizeof p, md, "mesher.ini");
        static const struct { const char *s; bool on; int n; } OLD[] = { { "improve_passes = 4\n", false, 4 }, { "improve_passes = 0\n", false, 4 }, { "improve_passes = 7\n", true, 7 }, { "", false, 4 } };
        for (int i = 0; i < 4; i++) {
            char t[200]; int n = snprintf(t, sizeof t, "[mesher]\nstl = x.stl\nbase_size = 0.01\n%s", OLD[i].s);
            pl_write_file(p, t, (size_t)n);
            MeshCfg m; memset(&m, 0, sizeof m);
            CHECK(mesher_load(d, &m) && m.improveOn == OLD[i].on && m.improve == OLD[i].n && m.wantFull == 90 && m.wantOrtho == 70, "old file %d: on %d, %d passes", i, m.improveOn, m.improve);
            m.improveOn = !m.improveOn; m.improve = 4; m.wantFull = 0; m.wantCorner = 55; m.wantY = 100; m.wantOrtho = 62.5;
            MeshCfg r; memset(&r, 0, sizeof r);
            CHECK(mesher_save(d, &m) && mesher_load(d, &r) && r.improveOn == m.improveOn && r.improve == 4 && r.wantFull == 0 && r.wantCorner == 55 && r.wantY == 100 && r.wantOrtho == 62.5, "kept as set");
        }
        remove(p); rmdir(md); rmdir(d);
    }

    free(snap); free(l4); free(l1); free(ck);
    if (fails) { printf("%d failed\n", fails); return 1; }
    printf("ok\n");
    return 0;
}
