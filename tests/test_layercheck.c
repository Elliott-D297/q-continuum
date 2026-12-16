/* test_layercheck.c -- the prism layer check (layercheck.h) on a small mesh written here: a 12 x 12 plate of 1 mm columns, each
   with three flat cells on the wall (0.1, 0.15, 0.225 mm) under full-size ones. By their shape every column has three layers;
   with snappy's log and its set of added cells, a bare stripe and a thinned one, the counts are those of the set. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "layercheck.h"
#include "pl_util.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b, rel, what) CHECK(fabs((double)(a) - (double)(b)) <= (rel) * fabs((double)(b)), "%s: %.6g, expected %.6g", what, (double)(a), (double)(b))

#define N 12
#define K 6
static double Z[K + 1] = { 0, 0.1e-3, 0.25e-3, 0.475e-3, 1.4e-3, 2.4e-3, 3.4e-3 };
static int P(int i, int j, int k) { return i + (N + 1) * (j + (N + 1) * k); }
/* the last cell is an inner one whose neighbours all own the faces between (a decomposed and merged mesh can be so): swapped
   with the one in the middle, and its faces given to the neighbours (add) */
static int C(int i, int j, int k)
{
    int c = i + N * (j + N * k), mid = 5 + N * (5 + N * 4), last = N * N * K - 1;
    return c == mid ? last : c == last ? mid : c;
}

static FILE *op(const char *dir, const char *name, const char *cls)
{
    char p[1200]; snprintf(p, sizeof p, "%s/constant/polyMesh/%s", dir, name);
    FILE *f = fopen(p, "w");
    if (!f) { printf("FAIL: cannot write %s\n", p); exit(1); }
    fprintf(f, "FoamFile\n{\n    version 2.0;\n    format ascii;\n    class %s;\n    object %s;\n}\n// * * * //\n\n", cls, name);
    return f;
}

typedef struct { int v[4], own, nei; } Fc;
static Fc fc[8 * N * N * K]; static int nf, nInt, start[4];
static void add(int a, int b, int c, int d, int own, int nei)
{
    if (nei >= 0 && own == N * N * K - 1) fc[nf++] = (Fc){ { d, c, b, a }, nei, own };
    else fc[nf++] = (Fc){ { a, b, c, d }, own, nei };
}

static void write_mesh(const char *dir)
{
    char p[1200]; snprintf(p, sizeof p, "%s/constant/polyMesh/sets", dir); pl_mkdirs(p);
    nf = 0;
    for (int k = 0; k < K; k++) for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
        if (i + 1 < N) add(P(i + 1, j, k), P(i + 1, j + 1, k), P(i + 1, j + 1, k + 1), P(i + 1, j, k + 1), C(i, j, k), C(i + 1, j, k));
        if (j + 1 < N) add(P(i, j + 1, k), P(i, j + 1, k + 1), P(i + 1, j + 1, k + 1), P(i + 1, j + 1, k), C(i, j, k), C(i, j + 1, k));
        if (k + 1 < K) add(P(i, j, k + 1), P(i + 1, j, k + 1), P(i + 1, j + 1, k + 1), P(i, j + 1, k + 1), C(i, j, k), C(i, j, k + 1));
    }
    nInt = nf;
    start[0] = nf;                                         /* floor: the wall */
    for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) add(P(i, j, 0), P(i, j + 1, 0), P(i + 1, j + 1, 0), P(i + 1, j, 0), C(i, j, 0), -1);
    start[1] = nf;                                         /* the rest: open */
    for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) add(P(i, j, K), P(i + 1, j, K), P(i + 1, j + 1, K), P(i, j + 1, K), C(i, j, K - 1), -1);
    for (int k = 0; k < K; k++) for (int j = 0; j < N; j++) {
        add(P(0, j, k), P(0, j, k + 1), P(0, j + 1, k + 1), P(0, j + 1, k), C(0, j, k), -1);
        add(P(N, j, k), P(N, j + 1, k), P(N, j + 1, k + 1), P(N, j, k + 1), C(N - 1, j, k), -1);
        add(P(j, 0, k), P(j + 1, 0, k), P(j + 1, 0, k + 1), P(j, 0, k + 1), C(j, 0, k), -1);
        add(P(j, N, k), P(j, N, k + 1), P(j + 1, N, k + 1), P(j + 1, N, k), C(j, N - 1, k), -1);
    }
    FILE *f = op(dir, "points", "vectorField");
    fprintf(f, "%d\n(\n", (N + 1) * (N + 1) * (K + 1));
    for (int k = 0; k <= K; k++) for (int j = 0; j <= N; j++) for (int i = 0; i <= N; i++) fprintf(f, "(%g %g %g)\n", i * 1e-3, j * 1e-3, Z[k]);
    fprintf(f, ")\n"); fclose(f);
    f = op(dir, "faces", "faceList"); fprintf(f, "%d\n(\n", nf);
    for (int i = 0; i < nf; i++) fprintf(f, "4(%d %d %d %d)\n", fc[i].v[0], fc[i].v[1], fc[i].v[2], fc[i].v[3]);
    fprintf(f, ")\n"); fclose(f);
    f = op(dir, "owner", "labelList"); fprintf(f, "%d\n(\n", nf); for (int i = 0; i < nf; i++) fprintf(f, "%d\n", fc[i].own);
    fprintf(f, ")\n"); fclose(f);
    f = op(dir, "neighbour", "labelList"); fprintf(f, "%d\n(\n", nInt); for (int i = 0; i < nInt; i++) fprintf(f, "%d\n", fc[i].nei);
    fprintf(f, ")\n"); fclose(f);
    f = op(dir, "boundary", "polyBoundaryMesh");
    fprintf(f, "2\n(\n    floor { type wall; nFaces %d; startFace %d; }\n    open { type patch; nFaces %d; startFace %d; }\n)\n", N * N, start[0], nf - start[1], start[1]);
    fclose(f);
}

int main(int argc, char **argv)
{
    char dir[1024], p[1200]; snprintf(dir, sizeof dir, "%s/layercheck", argc > 1 ? argv[1] : "/tmp");
    write_mesh(dir);
    snprintf(p, sizeof p, "%s/log.snappyLayers", dir); remove(p);
    snprintf(p, sizeof p, "%s/constant/polyMesh/sets/addedCells", dir); remove(p);

    /* no log: by their shape */
    LayerCheck r;
    CHECK(lc_check(dir, &r), "read: %s", r.err);
    CHECK(r.source == LC_SRC_SHAPE && !r.askedKnown && r.nPatch == 1 && r.nWall == N * N, "by shape, one wall of %d faces", N * N);
    CHECK(r.nCells == N * N * K, "the last cell owns no face: %ld cells, expected %d", r.nCells, N * N * K);
    CHECK(r.hist[3] == N * N, "three layers on every face: %ld", r.hist[3]);
    NEAR(r.p[0].thick, 0.475e-3, 1e-6, "stack"); NEAR(r.firstMed, 0.1e-3, 1e-6, "first cell"); NEAR(r.cellMed, 1e-3, 1e-6, "wall cell");
    NEAR(r.area, N * N * 1e-6, 1e-6, "area"); NEAR(r.full, r.area, 1e-6, "all full");
    CHECK(r.cellLayer[C(4, 4, 0)] == 1 && r.cellLayer[C(4, 4, 2)] == 3 && r.cellLayer[C(4, 4, 3)] == 0, "which layer each cell is");
    /* two faces in from the open sides are next to an opening, the middle is plain */
    NEAR(r.place[LC_PLAIN].area, (N - 4) * (N - 4) * 1e-6, 1e-6, "plain wall"); CHECK(r.place[LC_CORNER].area == 0, "no corners");
    lc_free(&r);

    /* snappy's log, and its set: columns i = 5 bare, i = 6 with one layer, the rest three */
    snprintf(p, sizeof p, "%s/log.snappyLayers", dir);
    FILE *f = fopen(p, "w");
    fprintf(f, "\npatch  faces    layers avg thickness[m]\n                       near-wall overall\n-----  -----    ------ --------- -------\n"
               "floor  %d      3      0.0001    0.000475\n\nChecking mesh with layer ...\nChecking faces in error :\n"
               "    non-orthogonality > 65  degrees                        : 7\n    faces on cells with determinant < 0.001                : 90\n"
               "Detected 97 illegal faces\n\nLayer mesh : cells:%d  faces:%d  points:1\n", N * N, N * N * K, nf);
    fclose(f);
    f = op(dir, "sets/addedCells", "cellSet");
    long n = 0; for (int i = 0; i < N; i++) n += N * (i == 5 ? 0 : i == 6 ? 1 : 3);
    fprintf(f, "%ld\n(\n", n);
    for (int k = 0; k < 3; k++) for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) if (i != 5 && (i != 6 || k == 0)) fprintf(f, "%d\n", C(i, j, k));
    fprintf(f, ")\n"); fclose(f);
    CHECK(lc_check(dir, &r), "read with the log: %s", r.err);
    CHECK(r.source == LC_SRC_SET && r.askedKnown && r.asked == 3, "from the set, 3 asked for (%d, %d)", r.source, r.asked);
    CHECK(r.hist[0] == N && r.hist[1] == N && r.hist[3] == N * (N - 2), "bare %ld, one %ld, three %ld", r.hist[0], r.hist[1], r.hist[3]);
    NEAR(r.grown, (double)n / (N * N), 1e-9, "every added cell counted once");
    NEAR(r.none, N * 1e-6, 1e-6, "bare area"); NEAR(r.part, N * 1e-6, 1e-6, "thinned area");
    /* the y+ the wall cells give: u_tau 0.3 m/s, nu 1.5e-5, first cell 0.1 mm -> 1 where layers stand */
    { double ut[LC_MAX_PATCHES] = { 0.3 }; LcYplus yp;
      CHECK(lc_yplus(&r, ut, 1.5e-5, 1, true, &yp), "y+ known"); NEAR(yp.med, 1, 1e-6, "median y+"); NEAR(yp.patch[0], 1, 1e-6, "the floor's");
      CHECK(yp.on > 0.85 && yp.on <= 1, "share on target %g", yp.on);
      CHECK(lc_yplus(&r, ut, 1.5e-5, 50, false, &yp) && yp.on == 0, "too fine for wall functions (%g)", yp.on);
      CHECK(!lc_yplus(&r, ut, 0, 1, true, &yp), "no viscosity"); }
    CHECK(lc_round_corners(&r) > 0.8 && lc_round_corners(&r) < 1, "no corners here: the whole wall's share (%g)", lc_round_corners(&r));
    CHECK(r.layers[5 + N * 3] == 0 && r.layers[6 + N * 3] == 1 && r.layers[7 + N * 3] == 3 && r.layers[N * N] == LC_NOT_WALL, "layers by face");
    lc_free(&r);

    /* a log of another mesh isn't believed */
    f = fopen(p, "w");
    fprintf(f, "\npatch  faces    layers avg thickness[m]\n-----  -----    ------\nfloor  9999      7      0.0001    0.000475\n\nLayer mesh : cells:5\n"); fclose(f);
    CHECK(lc_check(dir, &r) && r.source == LC_SRC_SHAPE && r.asked == 3, "another mesh's log: by shape"); lc_free(&r);
    remove(p);
    /* a uniform mesh of flat cells has no layers */
    for (int k = 0; k <= K; k++) Z[k] = k * 0.5e-3;
    write_mesh(dir); snprintf(p, sizeof p, "%s/constant/polyMesh/sets/addedCells", dir); remove(p);
    CHECK(lc_check(dir, &r) && r.hist[0] == N * N && r.asked == 0, "uniform flat cells aren't layers: %d", r.asked); lc_free(&r);
    CHECK(!lc_check("/nonexistent", &r) && r.err[0], "no mesh: said so");

    /* the log */
    char what[48];
    const char *log = "Checking mesh with layer ...\nChecking faces in error :\n    non-orthogonality > 65  degrees      : 537\n"
                      "    faces on cells with determinant < 0.001   : 112117\nDetected 145656 illegal faces\n";
    CHECK(lc_log_first_try(log, what, sizeof what) == 112117 && !strcmp(what, "determinant"), "first try: %s", what);
    CHECK(lc_log_first_try(NULL, what, sizeof what) == 0 && !what[0], "no log");

    /* why, and the fix: the user's manifold's settings (10 layers at 1.5, 0.25 % of a 2.5 mm base) */
    MeshCfg m; memset(&m, 0, sizeof m);
    m.mesher = MESHER_SNAPPY; m.base = 0.0025; m.targetPct = 100; m.minPct = 25; m.prism = true; m.layers = 10; m.prismPct = 0.25; m.stretch = 1.5;
    LcStack s; lc_stack(&m, &s);
    NEAR(s.h, 0.0025, 1e-9, "wall cell"); NEAR(s.first, 0.3 / pow(1.5, 9), 1e-6, "first layer over the cell");
    CHECK(lc_why(NULL, &s) == LY_THIN, "too thin");
    CHECK(lc_fix(&m, s.h) && m.layers == 5 && fabs(m.stretch - 1.3) < 1e-9, "fixed to 5 at 1.3: %d at %g", m.layers, m.stretch);
    lc_stack(&m, &s); NEAR(s.stack, 0.95, 0.01, "its stack"); CHECK(lc_why(NULL, &s) == LY_NONE && !lc_fix(&m, s.h), "then nothing to say");
    /* too thick: 4 layers 3.1 cells thick */
    m.layers = 4; m.stretch = 1.2; m.prismPct = 310; lc_stack(&m, &s);
    CHECK(lc_why(NULL, &s) == LY_THICK && lc_fix(&m, s.h), "too thick"); lc_stack(&m, &s);
    CHECK(s.stack <= LC_STACK_MAX * 1.05 && s.first >= LC_FIRST_GOOD && m.layers == 4, "held: %d layers, %g cells", m.layers, s.stack);
    /* thick layers asked for, never made more */
    m.layers = 1; m.prismPct = 400; lc_stack(&m, &s);
    CHECK(!lc_fix(&m, s.h) || m.layers == 1, "one layer stays one");

    /* grown one at a time: other limits (docs/CALCULATORS.md) */
    m.layers = 6; m.stretch = 1.3; m.prismPct = 80; m.layerWrap = true; lc_stack(&m, &s);
    CHECK(lc_why(NULL, &s) == LY_THIN && lc_fix(&m, s.h), "6 at 1.3 under 0.3: the first (0.081) too thin to grow alone"); lc_stack(&m, &s);
    CHECK(m.layers == 5 && s.first >= 0.139 && s.stack < LC_WRAP_STACK, "5 under 0.4: %d, first %g, stack %g", m.layers, s.first, s.stack);
    CHECK(!lc_fix(&m, s.h), "then nothing to say");
    m.mesher = MESHER_SNAPPY; m.twoD = true; CHECK(lc_limits(&m)->stack == LC_STACK_MAX, "2-D: not grown one at a time"); m.twoD = false;
    /* lc_plan: every first layer gives a stack within the limits, as thin as asked when that holds */
    for (int wr = 0; wr < 2; wr++) for (double f = 0.01; f < 1; f *= 1.013) {
        MeshCfg q = m; q.layerWrap = wr; LcStack t;
        CHECK(lc_plan(&q, s.h, f, 20), "planned %g", f); lc_stack(&q, &t);
        const LcLimits *L = lc_limits(&q);
        CHECK(t.first >= 0.99 * L->first && t.stack <= 1.01 * L->stack && q.stretch >= 1.199 && q.stretch <= 1.501, "wrap %d, %g: first %g stack %g growth %g", wr, f, t.first, t.stack, q.stretch);
        if (f >= L->first && f <= 0.75) NEAR(t.first, f, 0.01, "the first layer asked for");
    }

    printf("test_layercheck: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
