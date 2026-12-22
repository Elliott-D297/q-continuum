/* test_engmesh.c -- the engine cylinder's mesh (engmesh.c, docs/ENGINE_PLAN.md E1):
 *   test_engmesh unit <scratch>     counts, gaps, the budget and the cost against hand calculations (docs/ENGINE_GUIDE.md)
 *   test_engmesh cases <dir>        a case of every kind for engmesh_openfoam.sh, each with its exact volume in `expect` */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engcase.h"
#include "engmesh.h"
#include "pl_util.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)
static bool near(double a, double b, double rel) { return fabs(a - b) <= rel * fmax(fabs(b), 1e-300); }
static char err[400];

static void x15(EngineDef *e, int mesh, bool bowl)
{
    eng_preset_x15_h2(e);
    e->mesh = mesh; e->start = -10; e->end = 120; e->cell = 0.00015;
    if (mesh == EMESH_3D) { e->start = 0; e->end = 60; e->spark = 0; e->cell = 0.00068; }
    if (bowl) { e->crown = ECROWN_BOWL; e->bowlDia = 0.08; e->bowlDepth = 0.012; }
}

static void unit(const char *scratch)
{
    EngineDef e; EngMeshInfo in; EngCost c;
    BmModel *m = malloc(sizeof *m), *r = malloc(sizeof *r);
    BmIssue is[64];

    /* the X15's section as run on 2026-12-06: 0.15 mm cells, 457 x 145 (docs/ENGINE_GUIDE.md) */
    x15(&e, EMESH_2D, false);
    CHECK(eng_mesh_info(&e, &in, err, sizeof err), "%s", err);
    CHECK(in.nRad == 457, "68.49 mm / 0.15 mm = 457 cells, got %d", in.nRad);
    CHECK(near(in.gapMin, 0.020, 1e-9) && near(in.gapStart, 0.020 + eng_travel(&e, -10), 1e-12), "gaps %g %g", in.gapMin, in.gapStart);
    CHECK(in.nGap == (int)lround(sqrt(in.gapStart * in.gapMin) / 0.00015) && abs(in.nGap - 145) <= 7, "within 5 %% of make_case2d's 145: %d", in.nGap);
    CHECK(near(in.cells, 457.0 * in.nGap, 1e-12), "cells %g", in.cells);

    /* 3-D: a mean cell of 0.68 mm gives make_case3d_les's 940 032 cells within 5 % */
    x15(&e, EMESH_3D, false);
    CHECK(eng_mesh_info(&e, &in, err, sizeof err) && near(in.cells, 940032, 0.05), "3-D cells %g", in.cells);
    CHECK(near(cbrt(eng_vc(&e) / in.cells), 0.00068, 0.03), "the mean cell is what was asked for: %g", cbrt(eng_vc(&e) / in.cells));
    /* its cost: 82 minutes on 16 cores (about 22 core-hours) for 60 degrees */
    eng_mesh_cost(&e, &in, &c);
    CHECK(c.coreHours > 22 / 2.5 && c.coreHours < 22 * 2.5, "core-hours %g against the run's 22", c.coreHours);
    CHECK(c.dt > 2e-6 && c.dt < 1e-5, "time step %g against the run's 5e-6", c.dt);

    /* every kind is a block model blockMesh accepts, its count is the info's, and it reads back the same */
    for (int k = 0; k < 4; k++) {
        x15(&e, k & 1, k & 2);
        CHECK(eng_mesh_model(&e, m, err, sizeof err) && eng_mesh_info(&e, &in, err, sizeof err), "kind %d: %s", k, err);
        CHECK(near(bm_cells(m), in.cells, 1e-12), "kind %d: %g cells, info %g", k, bm_cells(m), in.cells);
        int n = bm_check(m, is, 64);
        for (int i = 0; i < n; i++) CHECK(is[i].level < 2, "kind %d: %s", k, is[i].text);
        char *t = eng_mesh_dict(&e, m), why[420] = "";
        CHECK(bm_read_text(t, r, why, sizeof why), "kind %d doesn't read back: %s", k, why);
        char *a = bm_write(m, NULL), *b = bm_write(r, NULL);
        CHECK(!strcmp(a, b), "kind %d changes on reading", k);
        free(a); free(b); free(t);
    }

    /* the smallest and largest gap over a window */
    eng_defaults(&e);
    CHECK(near(eng_gap_min(&e), eng_clearance(&e), 1e-12) && near(eng_gap_max(&e), eng_clearance(&e) + e.stroke, 1e-12), "TDC and BDC are in the window");
    e.start = 10; e.end = 60;
    CHECK(near(eng_gap_min(&e), eng_clearance(&e) + eng_travel(&e, 10), 1e-12) && near(eng_gap_max(&e), eng_clearance(&e) + eng_travel(&e, 60), 1e-12), "a window after TDC");

    /* the budget: at most that many, and not needlessly few */
    for (int k = 0; k < 4; k++) for (double want = 2e4; want < 5e6; want *= 7) {
        x15(&e, k & 1, k & 2);
        e.cell = eng_mesh_cell_for(&e, want);
        bool ok = e.cell > 0 && eng_mesh_info(&e, &in, err, sizeof err);
        CHECK(ok && in.cells <= want && in.cells > 0.75 * want, "kind %d: %g cells asked, %g given (cell %g)", k, want, ok ? in.cells : 0, e.cell);
        /* and the same mesh once saved and read again: the page knows its own mesh by that */
        char rt[PL_PATH]; pl_join(rt, sizeof rt, scratch, "engmesh_rt"); pl_mkdirs(rt);
        EngineDef q; CHECK(eng_save(rt, &e) && eng_load(rt, &q), "engine.ini");
        if (eng_mesh_model(&e, m, err, sizeof err) && eng_mesh_model(&q, r, err, sizeof err)) {
            char *a = bm_write(m, NULL), *b = bm_write(r, NULL);
            CHECK(!strcmp(a, b), "kind %d, %g cells: another mesh after engine.ini", k, want);
            free(a); free(b);
        } else CHECK(false, "kind %d: %s", k, err);
    }
    x15(&e, EMESH_3D, false);
    CHECK(eng_mesh_cell_for(&e, 10) == 0, "10 cells can't make a cylinder");

    /* refused, with a reason */
    x15(&e, EMESH_2D, true); e.bowlDepth = 0.08; err[0] = 0;
    CHECK(!eng_mesh_info(&e, &in, err, sizeof err) && strstr(err, "clearance volume"), "a bowl too big: %s", err);
    x15(&e, EMESH_2D, true); e.bowlDia = 0.14;
    CHECK(!eng_mesh_info(&e, &in, err, sizeof err), "a bowl wider than the bore");
    x15(&e, EMESH_2D, false); e.cell = 0.009;
    CHECK(!eng_mesh_info(&e, &in, err, sizeof err) && strstr(err, "between the crown and the head"), "too coarse: %s", err);
    x15(&e, EMESH_2D, false); e.cell = NAN;
    CHECK(!eng_mesh_info(&e, &in, err, sizeof err), "NaN");

    /* cell_size through engine.ini; an engine.ini from before it keeps the default */
    x15(&e, EMESH_3D, true);
    char d[PL_PATH]; pl_join(d, sizeof d, scratch, "engmesh_case"); pl_mkdirs(d);
    CHECK(eng_case_write(d, &e, err, sizeof err), "%s", err);
    EngineDef b; CHECK(eng_load(d, &b) && b.cell == e.cell && b.mesh == EMESH_3D && b.crown == ECROWN_BOWL, "engine.ini round trip");
    char p[PL_PATH]; pl_join(p, sizeof p, d, "engine.ini"); pl_write_file(p, "[geometry]\nbore = 0.1\n", 22);
    CHECK(eng_load(d, &b) && b.bore == 0.1 && b.cell == 0.0005, "an older engine.ini");
    free(m); free(r);
}

static void cases(const char *dir)
{
    for (int k = 0; k < 6; k++) {
        EngineDef e; char d[PL_PATH], name[32];
        x15(&e, k & 1, k & 2);
        e.cell = k & 1 ? 0.0015 : 0.0005;
        if (k >= 4) { eng_defaults(&e); e.mesh = k & 1; e.cell = k & 1 ? 0.0012 : 0.0005; }      /* from BDC: the cells tallest */
        snprintf(name, sizeof name, "%s_%s", k & 1 ? "3d" : "2d", k >= 4 ? "from_bdc" : k & 2 ? "bowl" : "flat");
        pl_join(d, sizeof d, dir, name); pl_mkdirs(d);
        if (!eng_case_write(d, &e, err, sizeof err)) { printf("FAIL %s: %s\n", name, err); fails++; continue; }
        EngMeshInfo in; eng_mesh_info(&e, &in, err, sizeof err);
        /* the prism inside the round cylinder: the wedge's outer face is flat across its angle; the O-grid's liner has 4 nCore flats */
        double a = k & 1 ? 2 * M_PI / (4 * in.nCore) : ENM_WEDGE_DEG * M_PI / 180;
        double v = eng_volume(&e, e.start) * (k & 1 ? 1 : ENM_WEDGE_DEG / 360) * sin(a) / a;
        char t[128], p[PL_PATH]; snprintf(t, sizeof t, "%.0f %.10g\n", in.cells, v);
        pl_join(p, sizeof p, d, "expect"); pl_write_file(p, t, strlen(t));
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    if (!strcmp(argv[1], "unit")) unit(argv[2]); else cases(argv[2]);
    if (!fails) printf("engmesh %s: all passed\n", argv[1]);
    return fails ? 1 : 0;
}
