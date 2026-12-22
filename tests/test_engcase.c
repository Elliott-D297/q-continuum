/* test_engcase.c -- the motored engine case (engcase.c, docs/ENGINE_PLAN.md E2):
 *   test_engcase unit <scratch>     the piston table, the start state, what a change rewrites, the comparison (docs/ENGINE_GUIDE.md)
 *   test_engcase cases <dir>        the cases engcase_openfoam.sh runs
 *   test_engcase check <case>       a finished run: over the whole window, within 1 % of p V^k */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engcase.h"
#include "pl_util.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)
static bool near(double a, double b, double rel) { return fabs(a - b) <= rel * fmax(fabs(b), 1e-300); }
static char err[400];

static char *rd(const char *d, const char *rel) { char p[PL_PATH]; pl_join(p, sizeof p, d, rel); return pl_read_file(p, NULL); }
static void wr(const char *d, const char *rel, const char *t) { char p[PL_PATH], q[PL_PATH]; pl_join(p, sizeof p, d, rel); pl_dirname(q, sizeof q, p); pl_mkdirs(q); pl_write_file(p, t, strlen(t)); }
static bool has(const char *d, const char *rel, const char *want) { char *t = rd(d, rel); bool ok = t && strstr(t, want); free(t); return ok; }

/* the table's displacement at time t, read back as OpenFOAM does (straight lines between the rows) */
static double table_at(const char *text, double t)
{
    double t0 = 0, y0 = 0; bool first = true;
    for (const char *l = text; l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        double a, y;
        if (sscanf(l, "(%lf (0 %lf 0))", &a, &y) != 2) continue;
        if (!first && t <= a) return y0 + (y - y0) * (t - t0) / (a - t0);
        t0 = a; y0 = y; first = false;
    }
    return NAN;
}

static void unit(const char *scratch)
{
    char d[PL_PATH]; pl_join(d, sizeof d, scratch, "engcase_unit");
    pl_remove_tree(d); pl_mkdirs(d);
    EngineDef e; eng_defaults(&e);
    CHECK(eng_case_runs(d), "an empty case is the engine's to set up");
    CHECK(eng_case_write(d, &e, err, sizeof err), "%s", err);
    EngineDef b; CHECK(eng_load(d, &b) && b.study == ES_MOTORED && eng_case_runs(d), "a new case is a motored study");

    /* from BDC at 2000 rpm a degree is 1/12000 s: up 86 mm at TDC (15 ms); at -90 deg the travel is 49.594 mm, so up 36.406 mm */
    char *t = rd(d, "constant/tables/pistonMotion");
    CHECK(near(table_at(t, 180.0 / 12000), 0.086, 1e-6), "TDC %g", table_at(t, 0.015));
    CHECK(near(table_at(t, 90.0 / 12000), 0.036406, 2e-5), "90 deg %g", table_at(t, 0.0075));
    CHECK(fabs(table_at(t, 0)) < 1e-9 && fabs(table_at(t, 0.030)) < 1e-9, "BDC to BDC");
    for (double th = -180; th <= 180; th += 7.77) {
        double want = eng_travel(&e, -180) - eng_travel(&e, th);
        CHECK(fabs(table_at(t, eng_time_of(&e, th)) - want) < 5e-8, "%g deg: %g, not %g", th, table_at(t, eng_time_of(&e, th)), want);
    }
    free(t);
    CHECK(has(d, "system/controlDict", "endTime         0.03;") && has(d, "system/controlDict", "rhoPimpleFoam"), "360 deg at 2000 rpm is 30 ms");
    CHECK(has(d, "0/p", "uniform 100000;") && has(d, "0/T", "uniform 330;"), "the start is the valve-closed state");
    CHECK(has(d, "0/U", "wedge") && !has(d, ENC_ZONES_DICT, "bowlFloor"), "2-D, flat");
    /* started half-way, at -60 deg: squeezed from the valve-closed state by p V^k */
    EngineDef h = e; h.start = -60; h.crown = ECROWN_BOWL; h.bowlDia = 0.045; h.bowlDepth = 0.02; h.mesh = EMESH_3D;
    int kept = -1;
    CHECK(eng_case_update(d, &h, &kept, err, sizeof err) && kept == 0, "nothing was edited: %d %s", kept, err);
    double r = eng_volume(&h, -180) / eng_volume(&h, -60); char want[60]; snprintf(want, sizeof want, "uniform %.8g;", 1e5 * pow(r, 1.35));
    CHECK(has(d, "0/p", want) && !has(d, "0/U", "wedge") && has(d, ENC_ZONES_DICT, "bowlFloor") && has(d, "constant/dynamicMeshDict", "bowlFloor pistonMotion"), "3-D bowl from -60: %s", want);

    /* what a change rewrites: k is the gas's, so a hand-edited fvSolution stays and an edited thermo file is kept as .bak */
    wr(d, "system/fvSolution", "// mine\n"); wr(d, "constant/thermophysicalProperties", "// mine too\n");
    h.k = 1.4;
    CHECK(eng_case_update(d, &h, &kept, err, sizeof err) && kept == 1, "one edited file changes: %d", kept);
    CHECK(has(d, "system/fvSolution", "// mine\n"), "fvSolution was touched");
    CHECK(has(d, "constant/thermophysicalProperties", "k = 1.4") && has(d, "constant/thermophysicalProperties.bak", "// mine too"), "thermo and its .bak");
    CHECK(eng_case_update(d, &h, &kept, err, sizeof err) && kept == 0 && has(d, "system/fvSolution", "// mine\n"), "the same engine again changes nothing");
    char p[PL_PATH]; pl_join(p, sizeof p, d, "0/T"); remove(p);
    CHECK(eng_case_update(d, &h, &kept, err, sizeof err) && kept == 0 && has(d, "0/T", "uniform"), "a missing file comes back");

    /* the comparison: a run on the curve but 0.8 % high at TDC */
    EngMotoredCheck c; CHECK(!eng_motored_check(d, &e, &c), "no results yet");
    Str o; str_init(&o); str_cat(&o, "# Time\tvolAverage(p)\tvolAverage(T)\n");
    for (int i = -180; i <= 100; i++) { double T, pr; eng_motored(&e, i, &T, &pr); str_catf(&o, "%.12g\t%.12g\t%.12g\n", eng_time_of(&e, i), i ? pr : 1.008 * pr, T); }
    wr(d, "postProcessing/cylinder/0/volFieldValue.dat", o.s); str_free(&o);
    CHECK(eng_motored_check(d, &e, &c) && c.n == 281 && near(c.worst, 0.008, 1e-6) && fabs(c.worstDeg) < 1e-6 && near(c.lastDeg, 100, 1e-9), "%d rows, %g at %g, to %g", c.n, c.worst, c.worstDeg, c.lastDeg);
    CHECK(near(c.pMax, 1.008 * 1e5 * pow(10.5, 1.35), 1e-6), "peak %g", c.pMax);

    /* a case with fields of its own keeps them */
    char f[PL_PATH]; pl_join(f, sizeof f, scratch, "engcase_own"); pl_remove_tree(f); wr(f, "0/U", "x");
    CHECK(!eng_case_runs(f), "a case with its own 0/");
    EngMeshInfo in; EngCost q; eng_mesh_info(&e, &in, err, sizeof err); eng_motored_cost(&e, &in, &q);
    CHECK(q.steps >= 1440 && q.steps < 6000 && q.coreHours > 0, "steps %g", q.steps);
}

static void cases(const char *dir)
{
    for (int i = 0; i < 5; i++) {
        static const char *N[] = { "2d_flat", "2d_bowl", "x15_2d", "3d_bowl", "3d_flat_np4" };
        EngineDef e; eng_defaults(&e); e.cell = 0.0008;
        if (i == 1 || i == 3) { e.crown = ECROWN_BOWL; e.bowlDia = 0.045; e.bowlDepth = 0.02; }     /* deeper than the gap left at TDC */
        if (i == 2) { eng_preset_x15_h2(&e); e.cell = 0.0015; }
        if (i >= 3) { e.mesh = EMESH_3D; e.cell = 0.003; }
        char d[PL_PATH]; pl_join(d, sizeof d, dir, N[i]); pl_mkdirs(d);
        if (!eng_case_write(d, &e, err, sizeof err)) { printf("FAIL %s: %s\n", N[i], err); fails++; }
    }
}

static void check(const char *dir)
{
    EngineDef e; EngMotoredCheck c;
    if (!eng_load(dir, &e) || !eng_motored_check(dir, &e, &c)) { printf("FAIL %s: no results\n", dir); fails++; return; }
    printf("%-12s %5d steps to %g deg, peak %.2f bar at %.1f, off p V^k by at most %.3f %% (at %.0f deg)\n", pl_basename(dir), c.n, c.lastDeg, c.pMax / 1e5, c.pMaxDeg, c.worst * 100, c.worstDeg);
    CHECK(c.lastDeg > e.end - 0.01, "stopped at %g", c.lastDeg);
    CHECK(fabs(c.worst) < 0.01, "not within 1 %%");
}

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    if (!strcmp(argv[1], "unit")) unit(argv[2]); else if (!strcmp(argv[1], "cases")) cases(argv[2]); else check(argv[2]);
    if (!fails && strcmp(argv[1], "check")) printf("engcase %s: all passed\n", argv[1]);
    return fails ? 1 : 0;
}
