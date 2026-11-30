/* test_fea_an.c -- every kind of part study (improvement plan B1) written by festudy.c, run in CalculiX 2.21 and checked
 * against its hand-worked answer, on a 100 x 10 x 10 mm steel bar of quadratic tetrahedra (E 210 GPa, nu 0.3, rho 7850,
 * k 50 W/(m K), alpha 12e-6 /K, yield 250 MPa, UTS 400 MPa at 21 % elongation):
 *   nonlinear   uniaxial, nominal 280 MPa: true stress sigma e^eps and log strain eps = sigma/E + (sigma - 250)/H   (3 %)
 *   frequency   a cantilever: 1.875^2 / (2 pi) sqrt(E I / (rho A L^4)) = 835.5 Hz                          (4 %)
 *   buckling    fixed-free under 1 N: pi^2 E I / (4 L^2) = 43 180                                         (5 %)
 *   heat        ends at 400 and 300 K: 350 K midway; 400 K and convection h 500 to 300 K: 350 K at the
 *               cooled end (h L / k = 1); 1e5 W/m² in at one end, 300 K at the other: 500 K; 1 W made inside,
 *               both ends at 300 K: 302.5 K midway (q L² / 8 k)                                           (0.5 %)
 *   thermal     held axially, 100 K warmer: -E alpha dT = -252 MPa, von Mises 252                          (2 %)
 *   dynamic     a step load on the cantilever, barely damped: about twice the static tip deflection        (10 %)
 *   harmonic    shaken at its tip, 2 % damped: the peak at the first frequency, about static / (2 zeta)    (3 %, 25 %)
 * test_femesh's static case covers linear static (0.1905 mm). Needs ccx on the PATH (exit 77 without). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "festudy.h"
#include "femesh.h"
#include "ccxmodel.h"
#include "ccxfrd.h"
#include "fereport.h"
#include "vizfe.h"
#include "fesweep.h"
#include "fehand.h"
#include "fecfd.h"
#include "pl_util.h"

static int fails;
#define CHECK(c, ...) do { if (c) { printf("ok    "); printf(__VA_ARGS__); printf("\n"); } else { printf("FAIL  "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

enum { NX = 20, NY = 2, NZ = 2 };
static const double LX = 100, LY = 10, LZ = 10;
static int lid(int i, int j, int k) { return 1 + i + (2 * NX + 1) * (j + (2 * NY + 1) * k); }

static void write_bar(const char *path)
{
    static const int PERM[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
    static const int E[6][2] = { { 0, 1 }, { 1, 2 }, { 2, 0 }, { 0, 3 }, { 1, 3 }, { 2, 3 } };
    int nt = NX * NY * NZ * 6, nl = (2 * NX + 1) * (2 * NY + 1) * (2 * NZ + 1);
    int (*tet)[10] = malloc(sizeof *tet * (size_t)nt);
    char *used = calloc((size_t)nl + 2, 1);
    int t = 0;
    for (int k = 0; k < NZ; k++) for (int j = 0; j < NY; j++) for (int i = 0; i < NX; i++)
        for (int p = 0; p < 6; p++, t++) {
            int c[4][3] = { { 0, 0, 0 } };
            for (int s = 1; s < 4; s++) { memcpy(c[s], c[s - 1], sizeof c[s]); if (s <= 2) c[s][PERM[p][s - 1]] = 1; else c[s][0] = c[s][1] = c[s][2] = 1; }
            int q[4][3], v[10];
            for (int s = 0; s < 4; s++) { q[s][0] = 2 * (i + c[s][0]); q[s][1] = 2 * (j + c[s][1]); q[s][2] = 2 * (k + c[s][2]); v[s] = lid(q[s][0], q[s][1], q[s][2]); }
            for (int e = 0; e < 6; e++) { int a = E[e][0], b = E[e][1]; v[4 + e] = lid((q[a][0] + q[b][0]) / 2, (q[a][1] + q[b][1]) / 2, (q[a][2] + q[b][2]) / 2); }
            memcpy(tet[t], v, sizeof v);
            for (int s = 0; s < 10; s++) used[v[s]] = 1;
        }
    FILE *f = fopen(path, "w");
    int nn = 0; for (int i = 1; i <= nl; i++) nn += used[i];
    fprintf(f, "QCMESH 1\nnodes %d\n", nn);
    for (int k = 0; k <= 2 * NZ; k++) for (int j = 0; j <= 2 * NY; j++) for (int i = 0; i <= 2 * NX; i++)
        if (used[lid(i, j, k)]) fprintf(f, "%d %.9g %.9g %.9g\n", lid(i, j, k), LX * i / (2 * NX), LY * j / (2 * NY), LZ * k / (2 * NZ));
    fprintf(f, "volumes %d\n", nt);
    for (int e = 0; e < nt; e++) { fprintf(f, "10"); for (int s = 0; s < 10; s++) fprintf(f, " %d", tet[e][s]); fprintf(f, "\n"); }
    fprintf(f, "faces 0\ngroups 0\n");
    fclose(f); free(tet); free(used);
}

static FeMesh M;
static char G[6][64];                           /* the faces: x = 0, x = L, y = 0, y = H, z = 0, z = H */
static const char *X0, *XL, *Y0, *YH, *Z0, *ZH;
static void find_faces(void)
{
    double where[6][2] = { { 0, 0 }, { 0, LX }, { 1, 0 }, { 1, LY }, { 2, 0 }, { 2, LZ } };
    for (int i = 0; i < 6; i++) for (int g = 0; g < M.ng; g++)
        if (fabs(M.gcen[3 * g + (int)where[i][0]] - where[i][1]) < 1e-6 && M.gplanar[g]) pl_strlcpy(G[i], M.gname[g], 64);
    X0 = G[0]; XL = G[1]; Y0 = G[2]; YH = G[3]; Z0 = G[4]; ZH = G[5];
}

static void fix(FeStudy *s, int kind, const char *face) { FeFixture *f = &s->fix[s->nFix++]; memset(f, 0, sizeof *f); f->kind = kind; f->nf = 1; pl_strlcpy(f->face[0], face, 64); }
static void load(FeStudy *s, int kind, const char *face, double v, int dir) { FeLoad *l = &s->load[s->nLoad++]; memset(l, 0, sizeof *l); l->kind = kind; l->value = v; l->dir = dir; if (face) { l->nf = 1; pl_strlcpy(l->face[0], face, 64); } }
static void therm(FeStudy *s, int kind, const char *face, double v, double v2) { FeThermal *t = &s->th[s->nTh++]; memset(t, 0, sizeof *t); t->kind = kind; t->value = v; t->value2 = v2; if (face) { t->nf = 1; pl_strlcpy(t->face[0], face, 64); } }

static char Dir[PL_PATH];
static char *file_of(const char *name, const char *f) { char d[PL_PATH], p[PL_PATH]; pl_join(d, sizeof d, Dir, name); pl_join(p, sizeof p, d, f); return pl_read_file(p, NULL); }
/* the run's log has no keyword or parameter CalculiX didn't know (plan B5: every one written is checked by running it) */
static bool log_clean(const char *name)
{
    char *t = file_of(name, "log.ccx");
    bool ok = t && !strstr(t, "not recognized") && !strstr(t, "*ERROR");
    free(t);
    return ok;
}
static bool run(const FeStudy *s, const char *name)
{
    char d[PL_PATH]; pl_join(d, sizeof d, Dir, name);
    pl_remove_tree(d); pl_mkdirs(d);
    char err[300];
    if (!fe_study_write(s, &M, d, err, sizeof err)) { printf("FAIL  %s: %s\n", name, err); fails++; return false; }
    char cmd[PL_PATH * 2]; snprintf(cmd, sizeof cmd, "cd '%s' && OMP_NUM_THREADS=2 CCX_NPROC_EQUATION_SOLVER=1 ccx study > log.ccx 2>&1", d);
    if (system(cmd)) { printf("FAIL  %s: ccx failed (%s/log.ccx)\n", name, d); fails++; return false; }
    if (!log_clean(name)) { printf("FAIL  %s: CalculiX objected (%s/log.ccx)\n", name, d); fails++; return false; }
    return true;
}
/* plan B5: the last total of a *NODE PRINT, TOTALS=ONLY block for a set in study.dat (component k of the line after its head) */
static double dat_total(const char *name, const char *set, int k)
{
    char *t = file_of(name, "study.dat"); double v[3] = { NAN, NAN, NAN };
    char head[64]; snprintf(head, sizeof head, "for set %s and time", set);
    for (const char *q = t ? strstr(t, head) : NULL; q; q = strstr(q + 1, head)) {
        const char *nl = strchr(q, '\n'); if (!nl) break;
        while (*nl == '\n' || *nl == ' ' || *nl == '\r') nl++;
        sscanf(nl, "%lf %lf %lf", &v[0], &v[1], &v[2]);
    }
    free(t);
    return v[k];
}

/* every value block of a name in a .frd: f(time, node, values) for each node of each increment */
typedef void (*BlockFn)(double t, int node, const double *v, int nv, void *u);
static int OnlyStep;                            /* > 0: blocks of that step only (step 1 of a dynamic study is its modes) */
static void frd_blocks(const char *name, const char *block, BlockFn fn, void *u)
{
    char p[PL_PATH], dp[PL_PATH]; pl_join(dp, sizeof dp, Dir, name); pl_join(p, sizeof p, dp, "study.frd");
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[512]; double t = 0; bool in = false; int step = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "    1PSTEP", 10)) { int a, b, c; if (sscanf(line + 10, "%d %d %d", &a, &b, &c) == 3) step = c; continue; }
        if (!strncmp(line, "  100C", 6)) { char a[32], b[32]; sscanf(line, "%31s %31s %lf", a, b, &t); continue; }
        if (!strncmp(line, " -4", 3)) { char nm[32]; sscanf(line + 3, "%31s", nm); in = !strcmp(nm, block) && (!OnlyStep || step == OnlyStep); continue; }
        if (!strncmp(line, " -3", 3)) { in = false; continue; }
        if (in && !strncmp(line, " -1", 3)) {
            char buf[16]; memcpy(buf, line + 3, 10); buf[10] = 0;
            int node = atoi(buf); double v[6]; int nv = 0;
            for (int k = 0; k < 6; k++) { size_t at = 13 + 12 * (size_t)k; if (strlen(line) < at + 12) break; memcpy(buf, line + at, 12); buf[12] = 0; v[nv++] = atof(buf); }
            fn(t, node, v, nv, u);
        }
    }
    fclose(f);
}

static int node_at(double x, double y, double z) { for (int i = 0; i < M.n; i++) if (fabs(M.x[3 * i] - x) < 1e-6 && fabs(M.x[3 * i + 1] - y) < 1e-6 && fabs(M.x[3 * i + 2] - z) < 1e-6) return M.id[i]; return -1; }
static double xOf(int id) { for (int i = 0; i < M.n; i++) if (M.id[i] == id) return M.x[3 * i]; return -1; }

typedef struct { double sum; int n; double x; int want; double mx, tmx; } Acc;
static void at_x(double t, int node, const double *v, int nv, void *u) { (void)t; (void)nv; Acc *a = u; if (fabs(xOf(node) - a->x) < 1e-6) { a->sum += v[0]; a->n++; } }
static void node_comp(double t, int node, const double *v, int nv, void *u) { Acc *a = u; if (node == a->want && nv >= 3) { double m = fabs(v[2]); if (m > a->mx) { a->mx = m; a->tmx = t; } } }
static void node_x(double t, int node, const double *v, int nv, void *u) { (void)t; (void)nv; Acc *a = u; if (node == a->want) a->sum = v[0]; }

/* a harmonic's amplitude at the tip per frequency: DISP real, DISPI imaginary parts */
#define MAXF 4096
static double HF[MAXF], HR[MAXF], HI[MAXF]; static int nH, tipNode;
static void h_re(double t, int node, const double *v, int nv, void *u) { (void)u; if (node == tipNode && nv >= 3 && nH < MAXF) { HF[nH] = t; HR[nH] = v[2]; HI[nH] = 0; nH++; } }
static int iH;
static void h_im(double t, int node, const double *v, int nv, void *u) { (void)u; (void)t; if (node == tipNode && nv >= 3 && iH < nH) HI[iH++] = v[2]; }

/* the mean first value of a block over the nodes, at the last increment that wrote it */
static void frd_last_mean(const char *name, const char *block, Acc *a)
{
    char p[PL_PATH], dp[PL_PATH]; pl_join(dp, sizeof dp, Dir, name); pl_join(p, sizeof p, dp, "study.frd");
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[512]; bool in = false; double sum = 0; int n = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, " -4", 3)) { char nm[32]; sscanf(line + 3, "%31s", nm); in = !strcmp(nm, block); if (in) { sum = 0; n = 0; } continue; }
        if (!strncmp(line, " -3", 3)) { if (in && n) { a->sum = sum / n; a->n = n; } in = false; continue; }
        if (in && !strncmp(line, " -1", 3) && strlen(line) >= 25) { char b[16]; memcpy(b, line + 13, 12); b[12] = 0; sum += atof(b); n++; }
    }
    fclose(f);
}

/* plan B9: a one-cell OpenFOAM case the size of the bar in metres (0.1 x 0.01 x 0.01), a wall patch on each side, with a
   kinematic p of 1000 m²/s² on the top (zmax) and T of 400 / 300 K on the ends */
static void put(const char *dir, const char *name, const char *cls, const char *body)
{
    char p[PL_PATH]; pl_join(p, sizeof p, dir, name);
    Str o; str_init(&o);
    str_catf(&o, "FoamFile\n{\n    version     2.0;\n    format      ascii;\n    class       %s;\n    object      %s;\n}\n\n%s\n", cls, pl_basename(name), body);
    pl_write_file(p, o.s, o.len); str_free(&o);
}
static void cfd_case(const char *cs)
{
    char pm[PL_PATH], t0[PL_PATH]; pl_join(pm, sizeof pm, cs, "constant/polyMesh"); pl_join(t0, sizeof t0, cs, "1"); pl_mkdirs(pm); pl_mkdirs(t0);
    char sys[PL_PATH]; pl_join(sys, sizeof sys, cs, "system"); pl_mkdirs(sys);
    put(sys, "controlDict", "dictionary", "application simpleFoam;\nstartTime 0;\nendTime 1;\ndeltaT 1;\n");
    put(pm, "points", "vectorField", "8\n(\n(0 0 0)\n(0.1 0 0)\n(0.1 0.01 0)\n(0 0.01 0)\n(0 0 0.01)\n(0.1 0 0.01)\n(0.1 0.01 0.01)\n(0 0.01 0.01)\n)\n");
    /* outward from the cell: xmin, xmax, ymin, ymax, zmin, zmax */
    put(pm, "faces", "faceList", "6\n(\n4(0 4 7 3)\n4(1 2 6 5)\n4(0 1 5 4)\n4(3 7 6 2)\n4(0 3 2 1)\n4(4 5 6 7)\n)\n");
    put(pm, "owner", "labelList", "6\n(\n0\n0\n0\n0\n0\n0\n)\n");
    put(pm, "neighbour", "labelList", "0\n(\n)\n");
    put(pm, "boundary", "polyBoundaryMesh", "6\n(\nxmin { type wall; nFaces 1; startFace 0; }\nxmax { type wall; nFaces 1; startFace 1; }\n"
        "ymin { type wall; nFaces 1; startFace 2; }\nymax { type wall; nFaces 1; startFace 3; }\nzmin { type wall; nFaces 1; startFace 4; }\nzmax { type wall; nFaces 1; startFace 5; }\n)\n");
    put(t0, "p", "volScalarField", "dimensions [0 2 -2 0 0 0 0];\ninternalField uniform 0;\nboundaryField\n{\n"   /* in the boundary's order, as solvers write it */
        "    xmin { type fixedValue; value uniform 0; }\n    xmax { type fixedValue; value uniform 0; }\n    ymin { type fixedValue; value uniform 0; }\n"
        "    ymax { type fixedValue; value uniform 0; }\n    zmin { type fixedValue; value uniform 0; }\n    zmax { type fixedValue; value uniform 1000; }\n}\n");
    put(t0, "T", "volScalarField", "dimensions [0 0 0 1 0 0 0];\ninternalField uniform 350;\nboundaryField\n{\n    xmin { type fixedValue; value uniform 400; }\n"
        "    xmax { type fixedValue; value uniform 300; }\n    ymin { type zeroGradient; }\n    ymax { type zeroGradient; }\n    zmin { type zeroGradient; }\n    zmax { type zeroGradient; }\n}\n");
}

int main(int argc, char **argv)
{
    setenv("CCX_NPROC_EQUATION_SOLVER", "1", 1);   /* SPOOLES on one thread: threaded, this ccx solves wrongly now and then */
    if (argc < 2) { printf("usage: test_fea_an <scratch>\n"); return 2; }
    if (system("command -v ccx >/dev/null 2>&1")) { printf("SKIP: no ccx on the PATH\n"); return 77; }
    pl_join(Dir, sizeof Dir, argv[1], "fea_an"); pl_remove_tree(Dir); pl_mkdirs(Dir);
    char mp[PL_PATH], err[300]; pl_join(mp, sizeof mp, Dir, "bar.qcmesh");
    write_bar(mp);
    if (!femesh_load(mp, &M, err, sizeof err)) { printf("FAIL  %s\n", err); return 1; }
    find_faces();
    CHECK(X0[0] && XL[0] && Y0[0] && YH[0] && Z0[0] && ZH[0], "the six faces found");
    const double E = 210000, nu = 0.3, rho = 7.85e-9, I = LY * LZ * LZ * LZ / 12, A = LY * LZ;
    (void)nu;
    tipNode = node_at(LX, LY / 2, LZ / 2);
    /* ---- plan B4: what the supports leave free (no solver: the rigid motions none of them stops) */
    {
        FeStudy s; FeFree fr;
        fe_study_default(&s); fix(&s, FX_FIXED, X0); fe_free_motions(&s, &M, &fr);
        CHECK(fr.n == 0, "free motions: one fixed face, %d free (0)", fr.n);
        /* a roller on x = 0 stops x and the turns about y and z (its nodes spread over y and z): y, z and a turn about x free */
        fe_study_default(&s); fix(&s, FX_ROLLER, X0); fe_free_motions(&s, &M, &fr);
        int nrot = 0; bool xturn = false; for (int i = 0; i < fr.n; i++) if (fr.m[i].rotation) { nrot++; if (fabs(fr.m[i].axis[0]) > 0.98) xturn = true; }
        CHECK(fr.n == 3 && nrot == 1 && xturn, "free motions: one roller, %d free (3: slides along y and z, turns about x)", fr.n);
        /* rollers on three faces square to each other hold it completely (the usual quarter-model symmetry planes) */
        fe_study_default(&s); fix(&s, FX_ROLLER, X0); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0); fe_free_motions(&s, &M, &fr);
        CHECK(fr.n == 0, "free motions: three square rollers, %d free (0)", fr.n);
        fe_study_default(&s); fix(&s, FX_FIXED, X0); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0); fe_free_motions(&s, &M, &fr);
        CHECK(fr.n == 0, "free motions: fixed end and rollers, %d free (0)", fr.n);
        /* held in z on z = 0 (stops z and the turns about x and y) and in x on x = 0 (x and the turns about y and z): y alone free */
        fe_study_default(&s); fix(&s, FX_Z, Z0); fix(&s, FX_X, X0); fe_free_motions(&s, &M, &fr);
        CHECK(fr.n == 1 && !fr.m[0].rotation && fabs(fr.m[0].axis[1]) > 0.98, "free motions: held in z on z = 0 and in x on x = 0: %d free, sliding along y (1)", fr.n);
        FePreflight pf; fe_preflight(&s, &M, 0, &pf);
        bool says = false; for (int i = 0; i < pf.n; i++) if (pf.it[i].sev == 2 && strstr(pf.it[i].text, "free to")) says = true;
        CHECK(says, "pre-flight: says what is free and stops the run");
    }

    /* ---- nonlinear: uniaxial, symmetric rollers, 280 MPa nominal */
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_NONLINEAR; s.inc = 0.05;
        fix(&s, FX_ROLLER, X0); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0);
        load(&s, LD_FORCE, XL, 280 * A, DIR_PX);
        if (run(&s, "nonlinear")) {
            double H = (400 - 250) / (0.21 - 400 / E), eps = 0;
            for (int it = 0; it < 200; it++) { double st = 280 * exp(eps); eps = st / E + (st > 250 ? (st - 250) / H : 0); }
            double want = LX * (exp(eps) - 1);
            Acc a = { 0 }; a.want = node_at(LX, 0, 0);
            frd_blocks("nonlinear", "DISP", node_x, &a);
            /* the curve is nearly flat (H / E = 0.3 %): 1 MPa of stress is 0.14 % of strain, so the end's movement is checked loosely
               and the stress itself closely: equilibrium (Cauchy stress = force / the area now, from the stretch) and the curve
               (stress against the plastic strain CalculiX reports) */
            CHECK(fabs(a.sum - want) < 0.05 * want, "nonlinear: end moves %.4f mm, by hand %.4f mm (true stress, log strain, bilinear)", a.sum, want);
            Acc sx = { 0 }, pe = { 0 }; sx.x = pe.x = -1;
            frd_last_mean("nonlinear", "STRESS", &sx); frd_last_mean("nonlinear", "PE", &pe);
            double lam = 1 + a.sum / LX, sEq = 280 * lam, sCurve = 250 + H * pe.sum;
            CHECK(fabs(sx.sum - sEq) < 0.005 * sEq, "nonlinear: stress %.2f MPa, force / the area now %.2f (NLGEOM)", sx.sum, sEq);
            CHECK(fabs(sx.sum - sCurve) < 0.005 * sCurve, "nonlinear: plastic strain %.5f on the curve gives %.2f MPa (the plastic data written)", pe.sum, sCurve);
        }
    }
    /* ---- frequency: cantilever */
    double f1fe = 0;
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_FREQUENCY; s.modes = 4;
        fix(&s, FX_FIXED, X0);
        if (run(&s, "frequency")) {
            char d[PL_PATH], lg[PL_PATH]; pl_join(d, sizeof d, Dir, "frequency"); pl_join(lg, sizeof lg, d, "log.ccx");
            CcxRun r; ccx_run_load(d, "study", lg, &r);
            double want = 1.875 * 1.875 / (2 * M_PI) * sqrt(E * I / (rho * A * pow(LX, 4)));
            f1fe = r.nModes ? r.hz[0] : 0;
            CHECK(r.nModes >= 1 && fabs(f1fe - want) < 0.04 * want, "frequency: f1 %.1f Hz, Euler-Bernoulli %.1f Hz", f1fe, want);
        }
    }
    /* ---- buckling: fixed-free under 1 N */
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_BUCKLE; s.modes = 2;
        fix(&s, FX_FIXED, X0);
        load(&s, LD_FORCE, XL, 1, DIR_MX);
        if (run(&s, "buckling")) {
            char p[PL_PATH], d[PL_PATH]; pl_join(d, sizeof d, Dir, "buckling"); pl_join(p, sizeof p, d, "study.dat");
            char *t = pl_read_file(p, NULL); double bf = 0;
            const char *q = t ? strstr(t, "B U C K L I N G   F A C T O R") : NULL;
            if (q) { q = strstr(q, "\n      1 "); if (q) sscanf(q, " %*d %lf", &bf); }
            free(t);
            double want = M_PI * M_PI * E * I / (4 * LX * LX);
            CHECK(fabs(bf - want) < 0.05 * want, "buckling: factor %.0f, Euler %.0f", bf, want);
        }
    }
    /* ---- heat */
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_HEAT;
        therm(&s, TH_TEMP, X0, 400, 0); therm(&s, TH_TEMP, XL, 300, 0);
        if (run(&s, "heat_ends")) { Acc a = { 0 }; a.x = 50; frd_blocks("heat_ends", "NDTEMP", at_x, &a); double T = a.n ? a.sum / a.n : 0;
            CHECK(fabs(T - 350) < 0.5, "heat: ends 400 and 300 K, %.3f K midway (350)", T); }
        fe_study_default(&s); s.analysis = AN_HEAT;
        therm(&s, TH_TEMP, X0, 400, 0); therm(&s, TH_CONVECT, XL, 500, 300);
        if (run(&s, "heat_film")) { Acc a = { 0 }; a.x = LX; frd_blocks("heat_film", "NDTEMP", at_x, &a); double T = a.n ? a.sum / a.n : 0;
            CHECK(fabs(T - 350) < 1.75, "heat: convection h 500 W/m2K to 300 K, cooled end %.3f K (350)", T); }
        fe_study_default(&s); s.analysis = AN_HEAT;
        therm(&s, TH_FLUX, X0, 1e5, 0); therm(&s, TH_TEMP, XL, 300, 0);
        if (run(&s, "heat_flux")) { Acc a = { 0 }; a.x = 0; frd_blocks("heat_flux", "NDTEMP", at_x, &a); double T = a.n ? a.sum / a.n : 0;
            CHECK(fabs(T - 500) < 2.5, "heat: 1e5 W/m2 in, heated end %.3f K (500)", T); }
        fe_study_default(&s); s.analysis = AN_HEAT;
        therm(&s, TH_HEATGEN, NULL, 1, 0); therm(&s, TH_TEMP, X0, 300, 0); therm(&s, TH_TEMP, XL, 300, 0);
        if (run(&s, "heat_gen")) { Acc a = { 0 }; a.x = 50; frd_blocks("heat_gen", "NDTEMP", at_x, &a); double T = a.n ? a.sum / a.n : 0;
            CHECK(fabs(T - 302.5) < 0.02, "heat: 1 W made inside, %.4f K midway (302.5)", T); }
    }
    /* ---- thermal stress: held axially, rollers on the symmetry planes, 100 K warmer */
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_THERMSTRESS; s.T0 = 300;
        fix(&s, FX_ROLLER, X0); fix(&s, FX_ROLLER, XL); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0);
        therm(&s, TH_TEMP, X0, 400, 0); therm(&s, TH_TEMP, XL, 400, 0);
        if (run(&s, "thermal")) {
            char d[PL_PATH], p[PL_PATH]; pl_join(d, sizeof d, Dir, "thermal"); pl_join(p, sizeof p, d, "study.frd");
            CcxFrd r; double vm = ccx_frd_load(p, &r) ? r.vmMax : 0;
            if (vm) ccx_frd_free(&r);
            CHECK(fabs(vm - 252) < 0.02 * 252, "thermal stress: von Mises %.1f MPa, E alpha dT 252", vm);
        }
    }
    /* ---- dynamic: a step load on the cantilever's tip */
    double dStat = 100 * pow(LX, 3) / (3 * E * I);
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_DYNAMIC; s.modes = 6; s.damping = 0.001; s.amp = AMP_STEP; s.time = 0.004; s.inc = 5e-6;
        fix(&s, FX_FIXED, X0);
        load(&s, LD_FORCE, XL, 100, DIR_MZ);
        if (run(&s, "dynamic")) {
            Acc a = { 0 }; a.want = tipNode;
            OnlyStep = 2; frd_blocks("dynamic", "DISP", node_comp, &a); OnlyStep = 0;
            CHECK(fabs(a.mx - 2 * dStat) < 0.10 * 2 * dStat, "dynamic: step load, tip peaks at %.4f mm (t %.2f ms), twice static %.4f", a.mx, a.tmx * 1e3, 2 * dStat);
        }
    }
    /* ---- harmonic: the same load shaking, 2 % damping */
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_HARMONIC; s.modes = 4; s.damping = 0.02; s.fLo = 300; s.fHi = 1500; s.nPts = 40;
        fix(&s, FX_FIXED, X0);
        load(&s, LD_FORCE, XL, 100, DIR_MZ);
        if (run(&s, "harmonic")) {
            nH = 0; iH = 0;
            OnlyStep = 2;
            frd_blocks("harmonic", "DISP", h_re, NULL);
            frd_blocks("harmonic", "DISPI", h_im, NULL);
            OnlyStep = 0;
            double pk = 0, fpk = 0;
            for (int i = 0; i < nH; i++) { double a = hypot(HR[i], HI[i]); if (a > pk) { pk = a; fpk = HF[i]; } }
            double want = dStat / (2 * 0.02);
            CHECK(f1fe > 0 && fabs(fpk - f1fe) < 0.03 * f1fe, "harmonic: peak at %.1f Hz, the first frequency %.1f Hz (%d points)", fpk, f1fe, nH);
            CHECK(fabs(pk - want) < 0.25 * want, "harmonic: peak tip amplitude %.3f mm, static / (2 zeta) %.3f", pk, want);
        }
    }
    /* ---- gravity: the cantilever under its own weight, q L^4 / (8 E I) with q = rho g A */
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC;
        fix(&s, FX_FIXED, X0);
        load(&s, LD_GRAVITY, NULL, 9.81, DIR_MZ);
        if (run(&s, "gravity")) {
            Acc a = { 0 }; a.want = tipNode; frd_blocks("gravity", "DISP", node_comp, &a);
            double want = rho * 9810 * A * pow(LX, 4) / (8 * E * I);
            CHECK(fabs(a.mx - want) < 0.03 * want, "gravity: tip %.4e mm under its weight, q L^4 / 8 E I %.4e", a.mx, want);
        }
    }
    /* ---- rotation: spun about z through x = 0, free to stretch (rollers): rho w^2 L^3 / (3 E) */
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC;
        fix(&s, FX_ROLLER, X0); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0);
        double w = 10000; load(&s, LD_ROTATION, NULL, w * 60 / (2 * M_PI), DIR_PZ);
        if (run(&s, "rotation")) {
            Acc a = { 0 }; a.want = node_at(LX, 0, 0); frd_blocks("rotation", "DISP", node_x, &a);
            double want = rho * w * w * pow(LX, 3) / (3 * E);
            CHECK(fabs(a.sum - want) < 0.03 * want, "rotation: end moves %.4e mm at %.0f rpm, rho w^2 L^3 / 3 E %.4e", a.sum, w * 60 / (2 * M_PI), want);
        }
    }
    /* ---- a moved support: x = L pulled 0.1 mm, x = 0 on a roller: E d / L = 210 MPa */
    {
        FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC;
        fix(&s, FX_ROLLER, X0); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0);
        FeFixture *f = &s.fix[s.nFix++]; memset(f, 0, sizeof *f); f->kind = FX_DISP; f->value = 0.1; f->dir = DIR_PX; f->nf = 1; pl_strlcpy(f->face[0], XL, 64);
        if (run(&s, "displacement")) {
            char d[PL_PATH], p[PL_PATH]; pl_join(d, sizeof d, Dir, "displacement"); pl_join(p, sizeof p, d, "study.frd");
            CcxFrd r; double vm = ccx_frd_load(p, &r) ? r.vmMax : 0; if (vm) ccx_frd_free(&r);
            CHECK(fabs(vm - 210) < 0.01 * 210, "moved support: von Mises %.2f MPa, E d / L 210", vm);
        }
    }
    /* ---- rollers off the axes (an equation per node): the bar turned 30 degrees about z, pulled along itself */
    {
        FeMesh keep = M;
        double *xs = malloc(sizeof(double) * 3 * (size_t)M.n), c = cos(M_PI / 6), sn = sin(M_PI / 6);
        memcpy(xs, M.x, sizeof(double) * 3 * (size_t)M.n);
        for (int i = 0; i < M.n; i++) { double x = M.x[3 * i], y = M.x[3 * i + 1]; M.x[3 * i] = c * x - sn * y; M.x[3 * i + 1] = sn * x + c * y; }
        for (int g = 0; g < M.ng; g++) { double nx = M.gnorm[3 * g], ny = M.gnorm[3 * g + 1]; M.gnorm[3 * g] = c * nx - sn * ny; M.gnorm[3 * g + 1] = sn * nx + c * ny; }
        FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC;
        fix(&s, FX_ROLLER, X0); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0);
        load(&s, LD_FORCE, XL, 210 * A, DIR_NORMAL);           /* normal: into the face, so -2.1e4 N: compression */
        if (run(&s, "tilted")) {
            char d[PL_PATH], p[PL_PATH], *t; pl_join(d, sizeof d, Dir, "tilted"); pl_join(p, sizeof p, d, "study.inp");
            t = pl_read_file(p, NULL); bool eq = t && strstr(t, "*EQUATION"); free(t);
            pl_join(p, sizeof p, d, "study.frd");
            CcxFrd r; double vm = ccx_frd_load(p, &r) ? r.vmMax : 0; if (vm) ccx_frd_free(&r);
            CHECK(eq && fabs(vm - 210) < 0.01 * 210, "tilted rollers (*EQUATION): von Mises %.2f MPa, F / A 210", vm);
        }
        memcpy(M.x, xs, sizeof(double) * 3 * (size_t)M.n); free(xs);
        for (int g = 0; g < M.ng; g++) { double nx = M.gnorm[3 * g], ny = M.gnorm[3 * g + 1]; M.gnorm[3 * g] = c * nx + sn * ny; M.gnorm[3 * g + 1] = -sn * nx + c * ny; }
        (void)keep;
    }
    /* ---- plan B5: run controls. Each keyword run in CalculiX (run() fails on one it doesn't know) and checked by hand */
    {
        /* reactions summed per support (*NODE PRINT, TOTALS=ONLY): a cantilever's fixed end takes the 100 N tip load back */
        FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC; s.run.solver = SOL_SPOOLES;
        fix(&s, FX_FIXED, X0); load(&s, LD_FORCE, XL, 100, DIR_MZ);
        if (run(&s, "rc_reactions")) {
            char *t = file_of("rc_reactions", "study.inp"); bool kw = t && strstr(t, "*STATIC, SOLVER=SPOOLES") && strstr(t, "TOTALS=ONLY"); free(t);
            double rz = dat_total("rc_reactions", "FIX1", 2), rx = dat_total("rc_reactions", "FIX1", 0);
            CHECK(kw && fabs(rz - 100) < 0.01 && fabs(rx) < 0.01, "run controls: SPOOLES named; the support's reactions summed in study.dat: Fz %.4f N (100), Fx %.2g (0)", rz, rx);
        }
        /* fixed increments: 10 of 0.1 (DIRECT), the same answer as automatic ones */
        fe_study_default(&s); s.analysis = AN_NONLINEAR; s.inc = 0.1; s.run.fixed = true; s.run.outEvery = 5;
        fix(&s, FX_ROLLER, X0); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0);
        load(&s, LD_FORCE, XL, 280 * A, DIR_PX);
        if (run(&s, "rc_fixed")) {
            char d[PL_PATH], lg[PL_PATH]; pl_join(d, sizeof d, Dir, "rc_fixed"); pl_join(lg, sizeof lg, d, "log.ccx");
            CcxRun r; ccx_run_load(d, "study", lg, &r);
            char *t = file_of("rc_fixed", "study.inp"); bool kw = t && strstr(t, "*STATIC, DIRECT") && strstr(t, "*NODE FILE, FREQUENCY=5"); free(t);
            Acc sx = { 0 }; sx.x = -1; frd_last_mean("rc_fixed", "STRESS", &sx);
            Acc a = { 0 }; a.want = node_at(LX, 0, 0); frd_blocks("rc_fixed", "DISP", node_x, &a);
            double sEq = 280 * (1 + a.sum / LX);
            CHECK(kw && r.nInc == 10 && fabs(r.incMin - 0.1) < 1e-9 && fabs(r.incMax - 0.1) < 1e-9 && !r.cutbacks,
                  "run controls: fixed increments (DIRECT): %d of %.3g to %.3g, %d cutbacks (10 of 0.1, none)", r.nInc, r.incMin, r.incMax, r.cutbacks);
            CHECK(fabs(sx.sum - sEq) < 0.005 * sEq, "run controls: fixed increments, stress %.2f MPa, force / the area now %.2f", sx.sum, sEq);
            CcxConv cv = { 0 }; bool cvOk = ccx_conv_load(d, "study", &cv);
            CHECK(cvOk && cv.nInc == 10 && cv.n >= 10 && cv.force && cv.resF[cv.n - 1] < CCX_CONV_RES,
                  "convergence files read: %d iterations, %d increments, the last residual %.2g %% (under 0.5)", cv.n, cv.nInc, cv.n ? cv.resF[cv.n - 1] : -1.0);
            ccx_conv_free(&cv);
        }
        /* NLGEOM off: the shape taken as unchanged, so the stress is the force over the first area, 280 MPa exactly */
        fe_study_default(&s); s.analysis = AN_NONLINEAR; s.inc = 0.1; s.run.smallDefl = true;
        fix(&s, FX_ROLLER, X0); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0);
        load(&s, LD_FORCE, XL, 280 * A, DIR_PX);
        if (run(&s, "rc_small")) {
            char *t = file_of("rc_small", "study.inp"); bool nl = t && strstr(t, "NLGEOM"); free(t);
            Acc sx = { 0 }; sx.x = -1; frd_last_mean("rc_small", "STRESS", &sx);
            CHECK(!nl && fabs(sx.sum - 280) < 0.005 * 280, "run controls: large deflection off: no NLGEOM, stress %.2f MPa = F / A0 280 (yielding still)", sx.sum);
        }
        /* an iterative solver and fixed steps on a steady heat step in four: still 350 K midway */
        fe_study_default(&s); s.analysis = AN_HEAT; s.run.solver = SOL_ITCHOLESKY; s.run.incMax = 0.25; s.run.fixed = true;
        therm(&s, TH_TEMP, X0, 400, 0); therm(&s, TH_TEMP, XL, 300, 0);
        if (run(&s, "rc_heat")) {
            char *t = file_of("rc_heat", "study.inp"); bool kw = t && strstr(t, "*HEAT TRANSFER, STEADY STATE, DIRECT, SOLVER=ITERATIVE CHOLESKY") && strstr(t, "0.25, 1"); free(t);
            Acc a = { 0 }; frd_last_mean("rc_heat", "NDTEMP", &a); double T = a.sum;   /* the last step's mean: the profile is linear, the nodes even in x */
            double q0 = dat_total("rc_heat", "TH1", 0), q1 = dat_total("rc_heat", "TH2", 0), want = 50.0 * A * 100 / LX;   /* k A dT / L, mW */
            CHECK(kw && fabs(T - 350) < 0.5, "run controls: iterative Cholesky, 4 fixed steps: mean %.3f K at the end (350)", T);
            CHECK(fabs(fabs(q0) - want) < 0.01 * want && fabs(q0 + q1) < 0.01 * want, "run controls: heat through the held faces %.2f and %.2f mW, k A dT / L %.2f", q0, q1, want);
        }
        /* an eigensolver refuses an iterative solver: it is left to CalculiX */
        fe_study_default(&s); s.analysis = AN_FREQUENCY; s.run.solver = SOL_ITSCALING;
        CHECK(!fe_solver_keyword(&s)[0], "run controls: a frequency study doesn't take an iterative solver");
        s.run.solver = SOL_SPOOLES; s.modes = 2; fix(&s, FX_FIXED, X0);
        if (run(&s, "rc_freq")) {
            char d[PL_PATH], lg[PL_PATH]; pl_join(d, sizeof d, Dir, "rc_freq"); pl_join(lg, sizeof lg, d, "log.ccx");
            CcxRun r; ccx_run_load(d, "study", lg, &r);
            CHECK(r.nModes >= 1 && fabs(r.hz[0] - f1fe) < 1e-3 * f1fe, "run controls: *FREQUENCY, SOLVER=SPOOLES: f1 %.1f Hz (%.1f)", r.nModes ? r.hz[0] : 0, f1fe);
        }
        /* out of increments on purpose: 3 allowed where 10 are needed; the error is the one the fixes are offered for */
        fe_study_default(&s); s.analysis = AN_NONLINEAR; s.inc = 0.1; s.run.fixed = true; s.run.maxInc = 3;
        fix(&s, FX_ROLLER, X0); fix(&s, FX_ROLLER, Y0); fix(&s, FX_ROLLER, Z0);
        load(&s, LD_FORCE, XL, 100 * A, DIR_PX);
        {
            char d[PL_PATH], err[300]; pl_join(d, sizeof d, Dir, "rc_maxinc"); pl_remove_tree(d); pl_mkdirs(d);
            fe_study_write(&s, &M, d, err, sizeof err);
            char cmd[PL_PATH * 2]; snprintf(cmd, sizeof cmd, "cd '%s' && OMP_NUM_THREADS=2 CCX_NPROC_EQUATION_SOLVER=1 ccx study > log.ccx 2>&1", d);
            int rc = system(cmd); (void)rc;
            char *t = file_of("rc_maxinc", "log.ccx"); char line[300] = "";
            const char *q = t ? strstr(t, "*ERROR") : NULL; if (q) sscanf(q, "%299[^\n]", line);
            free(t);
            CHECK(ccx_failure_kind(line + (line[0] == '*')) == CCXF_MAXINC, "run controls: 3 increments allowed of 10: '%s' read as out of increments", line);
        }
        /* the increments a study gets, with the controls at 0 (as before B5) and set */
        fe_study_default(&s); s.analysis = AN_NONLINEAR; s.inc = 0.05; FeIncs ic; fe_study_incs(&s, &ic);
        CHECK(fabs(ic.first - 0.05) < 1e-12 && fabs(ic.min - 1e-5) < 1e-12 && fabs(ic.max - 0.1) < 1e-12 && ic.maxInc == 1000, "increments: defaults as before (0.05, 1e-5, 0.1, 1000)");
        s.run.fixed = true; s.inc = 0.0001; fe_study_incs(&s, &ic);
        CHECK(ic.maxInc >= 10000, "increments: fixed 1e-4 of the load gets room for all of them (%d)", ic.maxInc);
        fe_study_default(&s); s.analysis = AN_HEAT; s.transient = true; s.time = 60; s.run.incMin = 0.5; s.run.incMax = 120; fe_study_incs(&s, &ic);
        CHECK(fabs(ic.first - 1.2) < 1e-12 && fabs(ic.min - 0.5) < 1e-12 && fabs(ic.max - 60) < 1e-12, "increments: transient heat 60 s: first 1.2 s, smallest 0.5, largest capped at the span");
        /* study.ini keeps them */
        char d[PL_PATH]; pl_join(d, sizeof d, Dir, "rc_ini"); pl_mkdirs(d);
        fe_study_default(&s); s.run.fixed = true; s.run.incMin = 1e-6; s.run.maxInc = 77; s.run.smallDefl = true; s.run.solver = SOL_ITSCALING; s.run.outEvery = 3; s.run.threads = 6;
        FeStudy b; fe_study_save(d, &s); fe_study_load(d, &b);
        CHECK(b.run.fixed && b.run.incMin == 1e-6 && b.run.maxInc == 77 && b.run.smallDefl && b.run.solver == SOL_ITSCALING && b.run.outEvery == 3 && b.run.threads == 6,
              "study.ini: the run controls round-trip");
        fe_study_default(&s); fe_study_save(d, &s); char *t = file_of("rc_ini", "study.ini"); bool none = t && !strstr(t, "[run]"); free(t);
        CHECK(none, "study.ini: no [run] section while every control is its default");
    }
    /* ---- plan B6: results in the Visualization engine, the frames of a .frd, the report */
    {
        VzMesh vm; bool ok = vz_mesh_fe(&vm, &M);
        double vol = 0; for (long c = 0; c < (ok ? vm.nCells : 0); c++) vol += vm.cVol[c];
        long nb = ok ? vm.nFaces - vm.nInternal : 0;
        CHECK(ok && vm.nCells == M.ne && nb == M.nf && vm.nPatch == 6 && fabs(vol - LX * LY * LZ) < 1e-6 * LX * LY * LZ,
              "viz mesh from the elements: %ld cells, %ld boundary faces (%d), %d patches (6), volume %.6g mm3 (%.0f, every cell outward)", ok ? vm.nCells : 0, nb, M.nf, ok ? vm.nPatch : 0, vol, LX * LY * LZ);
        int neg = 0; for (long c = 0; c < (ok ? vm.nCells : 0); c++) if (vm.cVol[c] <= 0) neg++;
        CHECK(ok && !neg, "viz mesh: no cell inside out (%d)", neg);
        int mapN = 0; for (int i = 0; i < M.n; i++) if (M.id[i] + 1 > mapN) mapN = M.id[i] + 1;
        int *map = malloc(sizeof(int) * (size_t)mapN); for (int i = 0; i < mapN; i++) map[i] = -1; for (int i = 0; i < M.n; i++) map[M.id[i]] = i;
        char d[PL_PATH], p[PL_PATH]; CcxFrdIndex x;
        /* frequency: one frame a mode, the frequencies as values */
        pl_join(d, sizeof d, Dir, "frequency"); pl_join(p, sizeof p, d, "study.frd");
        bool fx = ccx_frd_index(p, &x);
        CHECK(fx && x.nFrames == 4 && x.f[0].type == 2 && x.f[0].num == 1 && fabs(x.f[0].value - f1fe) < 1e-3 && ccx_frame_block(&x.f[0], "DISP"),
              "frd frames: frequency study, %d frames (4 modes), mode 1 at %.1f Hz", fx ? x.nFrames : 0, fx ? x.f[0].value : 0);
        if (fx) ccx_frd_index_free(&x);
        /* buckling: the load's frame, then the factor's */
        pl_join(d, sizeof d, Dir, "buckling"); pl_join(p, sizeof p, d, "study.frd");
        fx = ccx_frd_index(p, &x);
        CHECK(fx && x.nFrames >= 2 && x.f[1].type == 4 && fabs(x.f[1].value - 43140) < 100, "frd frames: buckling, the first factor %.0f", fx && x.nFrames > 1 ? x.f[1].value : 0);
        if (fx) ccx_frd_index_free(&x);
        /* thermal stress: held axially and free across, so sxx = -E alpha dT and the others 0: S1 0, S3 -252, Tresca 252 */
        pl_join(d, sizeof d, Dir, "thermal"); pl_join(p, sizeof p, d, "study.frd");
        if (ccx_frd_index(p, &x)) {
            const CcxFrame *f = &x.f[x.nFrames - 1];
            float *s3 = ccx_frame_field(p, f, FF_S3, map, mapN, M.n, 0), *s1 = ccx_frame_field(p, f, FF_S1, map, mapN, M.n, 0), *tr = ccx_frame_field(p, f, FF_TRESCA, map, mapN, M.n, 0);
            double a3 = 0, a1 = 0, at = 0; int n = 0;
            for (int i = 0; s3 && s1 && tr && i < M.n; i++) if (!isnan(s3[i])) { a3 += s3[i]; a1 += s1[i]; at += tr[i]; n++; }
            if (n) { a3 /= n; a1 /= n; at /= n; }
            CHECK(n && fabs(a3 + 252) < 0.02 * 252 && fabs(a1) < 0.02 * 252 && fabs(at - 252) < 0.02 * 252, "principal stresses: S3 %.1f (-252), S1 %.2f (0), Tresca %.1f (252) MPa", a3, a1, at);
            /* the nodal field in the engine: the points exact, a section through the middle */
            float *T = ccx_frame_field(p, f, FF_TEMP, map, mapN, M.n, 0);
            VzField vf; bool vok = ok && T && vz_field_nodal(&vf, &vm, T, 1, "Temperature", "K");
            CHECK(vok && fabs(vf.p[0] - T[0]) < 1e-6 && !strcmp(vf.dims, "K"), "nodal field: the points take the nodes' values, the unit kept");
            if (vok) vz_field_free(&vf);
            free(s3); free(s1); free(tr); free(T);
            ccx_frd_index_free(&x);
        }
        /* heat: a section plane at x = 50 through the bar held at 400 and 300 K: 350 K on it */
        pl_join(d, sizeof d, Dir, "heat_ends"); pl_join(p, sizeof p, d, "study.frd");
        if (ok && ccx_frd_index(p, &x)) {
            float *T = ccx_frame_field(p, &x.f[x.nFrames - 1], FF_TEMP, map, mapN, M.n, 0);
            VzField vf; VzTris t = { 0 };
            if (T && vz_field_nodal(&vf, &vm, T, 1, "Temperature", "K")) {
                double o[3] = { 50, 5, 5 }, nn[3] = { 1, 0, 0 };
                vz_section(&vm, o, nn, &vf, VQ_VALUE, true, &t);
                VzSurfReport rp; vz_surface_report(&vm, &t, NULL, nn, &rp);
                CHECK(t.n > 0 && fabs(rp.area - LY * LZ) < 1e-6 * LY * LZ && fabs(rp.mean - 350) < 0.05, "section at x = 50: area %.4f mm2 (100), mean %.3f K (350)", rp.area, rp.mean);
                vz_tris_free(&t); vz_field_free(&vf);
            }
            free(T); ccx_frd_index_free(&x);
        }
        /* deformed: the points moved by the displacement, the volume follows */
        if (ok) {
            double *pt = malloc(sizeof(double) * 3 * (size_t)vm.nPoints);
            for (long i = 0; i < vm.nPoints; i++) { pt[3 * i] = vm.pt[3 * i] * 1.1; pt[3 * i + 1] = vm.pt[3 * i + 1]; pt[3 * i + 2] = vm.pt[3 * i + 2]; }
            bool mv = vz_mesh_move(&vm, pt); double v2 = 0; for (long c = 0; c < vm.nCells; c++) v2 += vm.cVol[c];
            CHECK(mv && fabs(v2 - 1.1 * LX * LY * LZ) < 1e-6 * LX * LY * LZ, "viz mesh moved (x stretched 10 %%): volume %.6g (%.6g)", v2, 1.1 * LX * LY * LZ);
            free(pt);
        }
        if (ok) vz_mesh_free(&vm);
        free(map);
        /* the report: the cantilever's reactions, mass, stress; the frequency study's mass shares */
        FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC; fix(&s, FX_FIXED, X0); load(&s, LD_FORCE, XL, 100, DIR_MZ);
        pl_join(d, sizeof d, Dir, "rc_reactions");
        FeReport r; bool rok = fe_report_make(d, &s, &M, &r);
        double mass = LX * LY * LZ * 1e-9 * 7850;
        CHECK(rok && r.nSup == 1 && r.sup[0].have && fabs(r.sup[0].f[2] - 100) < 0.01 && r.loadKnown && fabs(r.load[2] + 100) < 0.01, "report: support 1 takes %.4f N in z, the load %.4f (-100)", rok ? r.sup[0].f[2] : 0, rok ? r.load[2] : 0);
        CHECK(rok && fabs(r.mass - mass) < 1e-6 * mass, "report: mass %.6g kg (100 x 10 x 10 mm of steel: %.6g)", rok ? r.mass : 0, mass);
        double sRoot = 100 * LX * (LZ / 2) / I;                 /* the root's bending stress, F L c / I = 60 MPa */
        CHECK(rok && r.hasS && r.vmMax > 0.9 * sRoot && r.hasU && fabs(r.uMax - dStat) < 0.03 * dStat && r.sfMin > 0,
              "report: largest stress %.1f MPa (the root's F L c / I %.0f before the corner's peak), tip %.4f mm (%.4f), safety factor %.2f", rok ? r.vmMax : 0, sRoot, rok ? r.uMax : 0, dStat, rok ? r.sfMin : 0);
        fe_study_default(&s); s.analysis = AN_FREQUENCY; s.modes = 4; fix(&s, FX_FIXED, X0);
        pl_join(d, sizeof d, Dir, "frequency");
        rok = fe_report_make(d, &s, &M, &r);
        CHECK(rok && r.nModes == 4 && fabs(r.hz[0] - f1fe) < 1e-3 && r.mfrac[0][1] > 0.3 && r.mfrac[0][0] < 0.01, "report: 4 modes, mode 1 moves %.0f %% of the mass in y, %.1f %% in x",
              rok ? 100 * r.mfrac[0][1] : 0, rok ? 100 * r.mfrac[0][0] : 0);
        Str md; str_init(&md); fe_report_markdown(&r, &s, &md);
        CHECK(md.s && strstr(md.s, "| 1 | 834.9"), "report: Markdown has the frequency table");
        str_free(&md);
    }
    /* ---- plan B7: studies of a part. A load sweep scales a linear answer exactly; a material sweep's deflection goes as 1 / E */
    {
        char pj[PL_PATH], mp[PL_PATH], err[300]; pl_join(pj, sizeof pj, Dir, "sweep_part"); pl_remove_tree(pj); pl_mkdirs(pj);
        pl_join(mp, sizeof mp, Dir, "bar.qcmesh");
        char to[PL_PATH]; pl_join(to, sizeof to, pj, "part.qcmesh"); { size_t n; char *b = pl_read_file(mp, &n); pl_write_file(to, b, n); pl_join(to, sizeof to, pj, "bar.qcmesh"); pl_write_file(to, b, n); free(b); }
        FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC; pl_strlcpy(s.part, "bar.qcmesh", sizeof s.part);
        fix(&s, FX_FIXED, X0); load(&s, LD_FORCE, XL, 100, DIR_MZ);
        fe_study_save(pj, &s);
        char vals[3][64] = { "1", "2", "3" };
        FeSweep w; bool ok = fe_sweep_create(pj, SW_LOAD, vals, 3, &w, err, sizeof err);
        FeSweep ls[4]; int nl = fe_sweep_list(pj, ls, 4);
        CHECK(ok && nl == 1 && ls[0].n == 3 && ls[0].kind == SW_LOAD && !strcmp(ls[0].name, "load-1"), "sweep made: %s, %d variants, listed back", ok ? w.name : err, nl ? ls[0].n : 0);
        FeSweepRes res[3]; bool all = ok;
        for (int i = 0; ok && i < 3; i++) {
            char vd[PL_PATH]; fe_sweep_variant(pj, &w, i, vd, sizeof vd);
            FeStudy v; fe_study_load(vd, &v);
            char cmd[PL_PATH * 2];
            if (!fe_study_write(&v, &M, vd, err, sizeof err)) { all = false; break; }
            snprintf(cmd, sizeof cmd, "cd '%s' && OMP_NUM_THREADS=2 CCX_NPROC_EQUATION_SOLVER=1 ccx study > log.calculix.study 2>&1", vd);
            if (system(cmd)) { all = false; break; }
            if (!fe_sweep_result(vd, &res[i])) all = false;
        }
        CHECK(all && fabs(res[1].q[SQ_U] / res[0].q[SQ_U] - 2) < 1e-4 && fabs(res[2].q[SQ_VM] / res[0].q[SQ_VM] - 3) < 1e-4 && res[0].elems == M.ne,
              "load sweep: displacement x%.6f at twice the load, stress x%.6f at three times (linear: 2, 3; the .frd keeps 6 figures)", all ? res[1].q[SQ_U] / res[0].q[SQ_U] : 0, all ? res[2].q[SQ_VM] / res[0].q[SQ_VM] : 0);
        char mv[2][64]; pl_strlcpy(mv[0], CCX_LIB[0].name, 64); pl_strlcpy(mv[1], CCX_LIB[2].name, 64);   /* steel, aluminium */
        FeSweep wm; ok = fe_sweep_create(pj, SW_MATERIAL, mv, 2, &wm, err, sizeof err);
        FeSweepRes rm[2]; all = ok;
        for (int i = 0; ok && i < 2; i++) {
            char vd[PL_PATH]; fe_sweep_variant(pj, &wm, i, vd, sizeof vd);
            FeStudy v; fe_study_load(vd, &v);
            char cmd[PL_PATH * 2];
            if (!fe_study_write(&v, &M, vd, err, sizeof err)) { all = false; break; }
            snprintf(cmd, sizeof cmd, "cd '%s' && OMP_NUM_THREADS=2 CCX_NPROC_EQUATION_SOLVER=1 ccx study > log.calculix.study 2>&1", vd);
            if (system(cmd) || !fe_sweep_result(vd, &rm[i])) all = false;
        }
        double want = CCX_LIB[0].E / CCX_LIB[2].E;
        CHECK(all && !strcmp(wm.name, "material-1") && fabs(rm[1].q[SQ_U] / rm[0].q[SQ_U] - want) < 0.01 * want,
              "material sweep: aluminium bends %.3f times as far as steel (E ratio %.3f; Poisson's ratio differs a little)", all ? rm[1].q[SQ_U] / rm[0].q[SQ_U] : 0, want);
        CHECK(fe_sweep_delete(pj, &wm) && fe_sweep_list(pj, ls, 4) == 1, "sweep deleted: one left");
    }
    /* ---- plan B8: hand checks. The bar is a box held at one end: each textbook answer against the run */
    {
        struct { const char *dir; int an; } C[] = { { "rc_reactions", AN_STATIC }, { "frequency", AN_FREQUENCY }, { "buckling", AN_BUCKLE }, { "heat_ends", AN_HEAT } };
        for (int c = 0; c < 4; c++) {
            FeStudy s; fe_study_default(&s); s.analysis = C[c].an;
            if (C[c].an == AN_STATIC) { fix(&s, FX_FIXED, X0); load(&s, LD_FORCE, XL, 100, DIR_MZ); }
            if (C[c].an == AN_FREQUENCY) { s.modes = 4; fix(&s, FX_FIXED, X0); }
            if (C[c].an == AN_BUCKLE) { s.modes = 2; fix(&s, FX_FIXED, X0); load(&s, LD_FORCE, XL, 1, DIR_MX); }
            if (C[c].an == AN_HEAT) { therm(&s, TH_TEMP, X0, 400, 0); therm(&s, TH_TEMP, XL, 300, 0); }
            char d[PL_PATH]; pl_join(d, sizeof d, Dir, C[c].dir);
            FeReport r; bool rok = fe_report_make(d, &s, &M, &r);
            FeHand h; bool hok = rok && fe_hand_check(&s, &M, &r, &h);
            double diff = hok && h.hand ? (h.fe - h.hand) / h.hand * 100 : 999;
            char wt[4000] = ""; if (hok) wk_text(&h.wk, wt, sizeof wt);
            CHECK(hok && fabs(diff) < 4 && strlen(wt) > 100, "hand check, %s: by hand %.5g %s, CalculiX %.5g (%+.2f %%), the working %zu characters",
                  hok ? h.title : C[c].dir, hok ? h.hand : 0, hok ? h.unit : "", hok ? h.fe : 0, diff, strlen(wt));
        }
        /* the cantilever with 100 N spread along its top: q L^4 / (8 E I) */
        {
            FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC; fix(&s, FX_FIXED, X0); load(&s, LD_FORCE, ZH, 100, DIR_NORMAL);
            if (run(&s, "hand_spread")) {
                char d[PL_PATH]; pl_join(d, sizeof d, Dir, "hand_spread");
                FeReport r; FeHand h; bool ok = fe_report_make(d, &s, &M, &r) && fe_hand_check(&s, &M, &r, &h);
                double want = 1.0 * pow(LX, 4) / (8 * E * I), diff = ok ? (h.fe - h.hand) / h.hand * 100 : 999;
                CHECK(ok && fabs(h.hand - want) < 1e-9 && fabs(diff) < 4, "hand check, %s: by hand %.5f mm, CalculiX %.5f (%+.2f %%)", ok ? h.title : "spread load", ok ? h.hand : 0, ok ? h.fe : 0, diff);
            }
        }
        /* a part that isn't a plain bar (held on a side face too) has none */
        FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC; fix(&s, FX_FIXED, X0); fix(&s, FX_ROLLER, Y0); load(&s, LD_FORCE, XL, 100, DIR_MZ);
        FeHand h; CHECK(!fe_hand_check(&s, &M, NULL, &h), "hand check: none for a bar held two ways");
    }
    /* ---- plan B9: CFD to FEA. The top's pressure (1000 m²/s² x 1000 kg/m³ = 1 MPa) on the cantilever: q = 10 N/mm, tip q L^4 / (8 E I) */
    {
        char cs[PL_PATH], pj[PL_PATH], csv[PL_PATH], err[300]; pl_join(cs, sizeof cs, Dir, "cfd_case"); pl_remove_tree(cs); cfd_case(cs);
        pl_join(pj, sizeof pj, Dir, "cfd_part"); pl_remove_tree(pj); pl_mkdirs(pj);
        pl_join(csv, sizeof csv, pj, "cfd/pressure-1.csv");
        FeCfdInfo in; bool ok = fe_cfd_import(cs, "p", "", "zmax", 1000, 1000, 0, csv, &in, err, sizeof err);
        CHECK(ok && in.n == 1 && in.kinematic && fabs(in.hi - 1.0) < 1e-9 && fabs(fabs(in.force[2]) - 1000) < 1e-6 && !strcmp(in.time, "1"),
              "CFD import: %ld sample at time %s, %.4g MPa (kinematic x 1000 kg/m3), the CFD's force %.4g N (1000)%s%s", ok ? in.n : 0, ok ? in.time : "-", ok ? in.hi : 0, ok ? in.force[2] : 0, ok ? "" : ": ", ok ? "" : err);
        FeStudy s; fe_study_default(&s); s.analysis = AN_STATIC; pl_strlcpy(s.dir, pj, sizeof s.dir);
        fix(&s, FX_FIXED, X0); load(&s, LD_CFD, ZH, 1, DIR_NORMAL); pl_strlcpy(s.load[0].src, "cfd/pressure-1.csv", sizeof s.load[0].src);
        FeCfdFit fit; bool fok = fe_cfd_fit(&s, &M, false, 0, &fit);
        CHECK(fok && fabs(fit.force[2] + 1000) < 1e-6 && fabs(fit.force[0]) < 1e-9 && fit.faces > 0 && fit.maxOff < 1e-9, "CFD fit: the picked top comes to (%.3g, %.3g, %.6g) N (0, 0, -1000), the sample %.3g mm off the surface (0), %.3g mm away at most",
              fok ? fit.force[0] : 0, fok ? fit.force[1] : 0, fok ? fit.force[2] : 0, fok ? fit.maxOff : 0, fok ? fit.maxDist : 0);
        FeSummary sm; fe_study_summary(&s, &M, &sm);
        CHECK(!sm.problem[0], "CFD load: the study can run (%s)", sm.problem[0] ? sm.problem : "no problem");
        if (run(&s, "cfd_load")) {
            Acc a = { 0 }; a.want = tipNode; frd_blocks("cfd_load", "DISP", node_comp, &a);
            double want = 10 * pow(LX, 4) / (8 * E * I);
            CHECK(fabs(a.mx - want) < 0.03 * want, "CFD pressure on the cantilever: tip %.4f mm, q L^4 / 8 E I %.4f", a.mx, want);
        }
        /* the study saved and read again keeps its source; without the file it says what's missing */
        fe_study_save(pj, &s); FeStudy b; fe_study_load(pj, &b);
        CHECK(b.load[0].kind == LD_CFD && !strcmp(b.load[0].src, "cfd/pressure-1.csv") && !strcmp(b.dir, pj), "study.ini keeps the CFD load's source");
        pl_strlcpy(b.load[0].src, "cfd/none.csv", sizeof b.load[0].src); fe_study_summary(&b, &M, &sm);
        CHECK(strstr(sm.problem, "from CFD") != NULL, "a CFD load without its values stops the run: %s", sm.problem);
        /* temperatures: the ends' 400 and 300 K onto the bar's ends: 350 K midway, 5 W through */
        pl_join(csv, sizeof csv, pj, "cfd/temperature-1.csv");
        ok = fe_cfd_import(cs, "T", "", "xmin xmax", 0, 1000, 0, csv, &in, err, sizeof err);
        fe_study_default(&s); s.analysis = AN_HEAT; pl_strlcpy(s.dir, pj, sizeof s.dir);
        therm(&s, TH_CFD, X0, 0, 0); pl_strlcpy(s.th[0].face[1], XL, 64); s.th[0].nf = 2; pl_strlcpy(s.th[0].src, "cfd/temperature-1.csv", sizeof s.th[0].src);
        if (ok && run(&s, "cfd_heat")) {
            Acc a = { 0 }; frd_last_mean("cfd_heat", "NDTEMP", &a);
            char *inp = file_of("cfd_heat", "study.inp"); bool per = inp && strstr(inp, ", 11, 11, 400") && strstr(inp, ", 11, 11, 300"); free(inp);
            CHECK(per && fabs(a.sum - 350) < 0.05, "CFD temperatures on the ends: each node its own *BOUNDARY, mean %.3f K (350)", a.sum);
        } else CHECK(false, "CFD temperature import: %s", err);
    }
    femesh_free(&M);
    printf(fails ? "FAILED (%d)\n" : "all ok\n", fails);
    return fails ? 1 : 0;
}
