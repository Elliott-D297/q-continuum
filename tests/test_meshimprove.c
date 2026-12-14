/* test_meshimprove.c -- iterative meshing (meshimprove.h): the passes read from the user's intake's logs (2026-12-14:
   4 layers 3.1 wall cells thick, 1207 illegal faces after the layer stage, checkMesh failing 5 checks; the same layer
   stage with one layer 0.74 of the cell: none), compared, and the changes chosen */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "meshimprove.h"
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
    CHECK(strstr(s, "5 failed checks") && strstr(s, "321 inside out") && strstr(s, "1207 illegal faces") && strstr(s, "2.97 M cells"), "summary: %s", s);
    mi_summary(&good, s, sizeof s);
    CHECK(!strncmp(s, "Mesh OK", 7) && strstr(s, "1 of 1 layers"), "summary: %s", s);

    /* the ladder on the intake's settings: base 2.5 mm, 4 layers 98.96 % of it at 1.2, walls 0.625 mm (even).
       Stack 2.474 / 0.625 = 3.96 cells asked; the writer holds the outer layer to 1 cell: 1 / outer share
       (1.2^3 x 0.2 / (1.2^4 - 1) = 0.3219) = 3.107 cells, first 3.107 x 0.2 / 1.0736 = 0.5787 cell (0.3617 mm).
       Held to one cell keeping it: 2 layers would be 0.5787 x 2.2 = 1.273 > 1, so one, 0.5787 of the cell */
    MeshCfg m; memset(&m, 0, sizeof m);
    m.mesher = MESHER_SNAPPY; m.base = 0.0025; m.targetPct = 100; m.minPct = 25; m.prism = true; m.layers = 4;
    m.prismPct = 98.9607; m.stretch = 1.2; m.evenLayers = -1; m.evenAuto = true;
    double h = mesher_layer_cell(&m);
    NEAR(h, 0.000625, 1e-9, "wall cell");
    MeshOverrides ov; mo_init(&ov);
    MiChange ch;
    CHECK(mi_next(&bad, 0, &m, h, true, &ov, &ch), "a change after the bad pass");
    CHECK(ch.step == MI_STACK_1 && ch.layersOnly, "first: stack to one cell, layers only (step %d)", ch.step);
    CHECK(m.layers == 1, "one layer fits: %d", m.layers);
    NEAR(m.prismPct * m.base / 100 / h, 0.5787, 0.002, "the first layer kept (0.5787 of the cell)");
    CHECK(m.evenLayers == 1, "even surface cells pinned, so the snapped mesh still fits");
    CHECK(strstr(ch.what, "1 layer from 362 µm"), "what: %s", ch.what);
    /* the next: 0.75 of a cell is already met, and one layer 0.5 to 0.75 of the cell too (0.5787): no layers */
    unsigned tried = 1u << MI_STACK_1;
    CHECK(mi_next(&bad, tried, &m, h, true, &ov, &ch) && ch.step == MI_LAYERS_OFF, "then no layers (step %d)", ch.step);
    /* from 4 layers 3.1 cells thick, with the stack steps tried: one layer of 0.5787 of the cell (kept: in 0.5 to 0.75) */
    MeshCfg m4 = m; m4.prism = true; m4.layers = 4; m4.prismPct = 98.9607; m4.stretch = 1.2;
    CHECK(mi_next(&bad, 1u << MI_STACK_1 | 1u << MI_STACK_06, &m4, h, true, &ov, &ch) && ch.step == MI_ONE_LAYER && m4.layers == 1, "one layer (step %d)", ch.step);
    NEAR(m4.prismPct * m4.base / 100 / h, 0.5787, 0.002, "one layer, its thickness kept");
    m.prism = true;
    tried |= 1u << MI_STACK_06 | 1u << MI_ONE_LAYER;
    CHECK(mi_next(&bad, tried, &m, h, true, &ov, &ch) && ch.step == MI_LAYERS_OFF && !m.prism && !ch.layersOnly, "then no layers");
    tried |= 1u << MI_LAYERS_OFF;
    CHECK(!mi_next(&bad, tried, &m, h, true, &ov, &ch), "nothing left for the layers (snapping can't mend them)");
    CHECK(!mi_next(&good, 0, &m, h, true, &ov, &ch), "nothing to do on a clean mesh");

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
    CHECK(mi_next(&bad, 0, &m3, h3, false, &ov, &ch) && ch.step == MI_STACK_1, "mini intake: stack to one cell");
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
    CHECK(!mi_next(&one, 1u << MI_STACK_1, &m5, h, true, &ov, &ch), "nothing more to try: no layers is not for a skewed face (step %d)", ch.step);
    MeshPass nol = good; nol.layersAsked = nol.layersGrown = 0; nol.layerIllegal = -1;
    CHECK(mi_cmp(&one, &bad) < 0 && mi_cmp(&nol, &one) < 0, "a clean mesh still beats a flagged one");
    free(sk);

    /* the snap stage at fault: more snapping (overrides), then finer minimum cells */
    MeshPass sb = bad; sb.snapIllegal = 12;
    MeshCfg m2; memset(&m2, 0, sizeof m2); m2.mesher = MESHER_SNAPPY; m2.base = 0.0025; m2.targetPct = 100; m2.minPct = 25;
    CHECK(mi_next(&sb, 0, &m2, h, false, &ov, &ch) && ch.step == MI_SNAP_ITERS && !ch.layersOnly, "snap: more iterations");
    CHECK(mo_get(&ov, "system/snappyHexMeshDict", "snapControls/nSolveIter") && !strcmp(mo_get(&ov, "system/snappyHexMeshDict", "snapControls/nSolveIter"), "100"),
          "nSolveIter override");
    CHECK(mi_next(&sb, 1u << MI_SNAP_ITERS, &m2, h, false, &ov, &ch) && ch.step == MI_SNAP_FINER && fabs(m2.minPct - 12.5) < 1e-9, "snap: finer minimum");
    mo_free(&ov);

    free(snap); free(l4); free(l1); free(ck);
    if (fails) { printf("%d failed\n", fails); return 1; }
    printf("ok\n");
    return 0;
}
