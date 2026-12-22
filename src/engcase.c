/* engcase.c -- the motored engine case; see engcase.h and docs/ENGINE_PLAN.md (E2). Keywords checked against the v2606
 * sources (displacementInterpolationMotionSolver.C, rhoPimpleFoam.C) and by tests/engcase_openfoam.sh. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engcase.h"
#include "pl_util.h"

#define TABLE_DEG 0.1            /* the piston table's step: straight lines between are within 0.02 um for a car engine */
#define NF 16
typedef struct { const char *rel; Str s; } File;
typedef struct { File f[NF]; int n; } Files;

static Str *file(Files *F, const char *rel, const char *cls, const char *obj)
{
    File *f = &F->f[F->n++];
    f->rel = rel; str_init(&f->s);
    str_catf(&f->s, "FoamFile { version 2.0; format ascii; class %s; object %s; }\n\n", cls, obj);
    return &f->s;
}
static void files_free(Files *F) { for (int i = 0; i < F->n; i++) str_free(&F->f[i].s); F->n = 0; }

/* a plane of faces at height y, or the head's patch, as a faceZone */
static void zone(Str *o, const char *name, double y, double tol)
{
    str_catf(o, "    {\n        name    %sFaces;\n        type    faceSet;\n        action  new;\n", name);
    if (tol > 0) str_catf(o, "        source  boxToFace;\n        box     (-1e3 %.10g -1e3) (1e3 %.10g 1e3);\n    }\n", y - tol, y + tol);
    else str_cat(o, "        source  patchToFace;\n        patch   head;\n    }\n");
    str_catf(o, "    {\n        name    %s;\n        type    faceZoneSet;\n        action  new;\n        source  setToFaceZone;\n        faceSet %sFaces;\n    }\n", name, name);
}

static void field(Files *F, const EngineDef *e, const char *rel, const char *cls, const char *name, const char *dims, const char *internal,
                  const char *piston, const char *walls, const char *axis)
{
    Str *o = file(F, rel, cls, name);
    str_catf(o, "dimensions      %s;\ninternalField   uniform %s;\n\nboundaryField\n{\n", dims, internal);
    str_catf(o, "    piston\n    {\n        %s\n    }\n    head\n    {\n        %s\n    }\n    liner\n    {\n        %s\n    }\n", piston, walls, walls);
    if (e->mesh == EMESH_2D)
        str_catf(o, "    axis\n    {\n        %s\n    }\n    front\n    {\n        type            wedge;\n    }\n    back\n    {\n        type            wedge;\n    }\n", axis);
    str_cat(o, "}\n");
}

static void motored_files(const EngineDef *e, Files *F)
{
    EngMeshInfo in; char err[400]; EngMixture mx;
    double perDeg = 1 / (6 * e->rpm), s0 = eng_travel(e, e->start), T, p, yp = -s0;
    bool bowl = e->crown == ECROWN_BOWL, d2 = e->mesh == EMESH_2D;
    Str *o;
    F->n = 0;
    eng_mesh_info(e, &in, err, sizeof err);
    eng_mixture(e, &mx);
    eng_motored(e, e->start, &T, &p);

    o = file(F, "system/controlDict", "dictionary", "controlDict");
    str_catf(o, "// A motored run: the piston moves, nothing burns (docs/ENGINE_GUIDE.md, E2).\n"
             "// Time 0 is %g deg crank and the end is %g deg, at %g rpm (engine.ini).\n"
             "application     rhoPimpleFoam;\nstartFrom       latestTime;\nstartTime       0;\nstopAt          endTime;\nendTime         %.8g;\ndeltaT          1e-07;\n"
             "writeControl    adjustable;\nwriteInterval   %.8g;    // 5 deg crank\npurgeWrite      0;\nwriteFormat     binary;\nwritePrecision  8;\ntimeFormat      general;\n"
             "timePrecision   8;\nrunTimeModifiable true;\nadjustTimeStep  yes;\nmaxCo           %g;\nmaxDeltaT       %.6g;    // %g deg crank\n\n",
             e->start, e->end, e->rpm, (e->end - e->start) * perDeg, 5 * perDeg, ENC_MAX_CO, ENC_STEP_DEG * perDeg, ENC_STEP_DEG);
    str_cat(o, "functions\n{\n    cylinder                                // the mean pressure and temperature, every step\n    {\n        type            volFieldValue;\n"
               "        libs            (fieldFunctionObjects);\n        regionType      all;\n        operation       volAverage;\n        fields          (p T);\n"
               "        writeFields     false;\n        log             false;\n        writeControl    timeStep;\n        writeInterval   1;\n    }\n}\n");

    o = file(F, "system/fvSchemes", "dictionary", "fvSchemes");
    const char *lim = d2 ? "corrected" : "limited 0.5";               /* the O-grid's corners are not orthogonal */
    str_catf(o, "ddtSchemes\n{\n    default         Euler;\n}\ngradSchemes\n{\n    default         Gauss linear;\n}\ndivSchemes\n{\n    default         none;\n"
             "    div(phi,U)      Gauss limitedLinearV 1;\n    div(phi,K)      Gauss limitedLinear 1;\n    div(phi,h)      Gauss limitedLinear 1;\n"
             "    div(meshPhi,p)  Gauss linear;\n    div(((rho*nuEff)*dev2(T(grad(U))))) Gauss linear;\n}\n"
             "laplacianSchemes\n{\n    default         Gauss linear %s;\n}\ninterpolationSchemes\n{\n    default         linear;\n}\nsnGradSchemes\n{\n    default         %s;\n}\n", lim, lim);

    o = file(F, "system/fvSolution", "dictionary", "fvSolution");
    str_cat(o, "solvers\n{\n    \"(p|rho)\"\n    {\n        solver          GAMG;\n        smoother        DICGaussSeidel;\n        tolerance       1e-08;\n        relTol          0.01;\n        maxIter         100;\n    }\n"
               "    \"(p|rho)Final\"\n    {\n        $p;\n        relTol          0;\n    }\n"
               "    \"(U|h)\"\n    {\n        solver          PBiCGStab;\n        preconditioner  DILU;\n        tolerance       1e-08;\n        relTol          0.01;\n    }\n"
               "    \"(U|h)Final\"\n    {\n        $U;\n        relTol          0;\n    }\n}\n\n"
               "PIMPLE\n{\n    nOuterCorrectors 2;\n    nCorrectors     2;\n    nNonOrthogonalCorrectors 0;\n    correctPhi      no;\n    moveMeshOuterCorrectors no;\n}\n");

    o = file(F, ENC_ZONES_DICT, "dictionary", "topoSetDict");
    double tol = 0.01 * fmin(in.hStart, bowl && in.nBowl ? e->bowlDepth / in.nBowl : in.hStart);
    str_cat(o, "// The planes the piston's motion is given on (constant/dynamicMeshDict), at the start angle.\n// After blockMesh: topoSet -dict " ENC_ZONES_DICT "\nactions\n(\n");
    if (bowl) zone(o, "bowlFloor", yp - e->bowlDepth, tol);
    zone(o, "crown", yp, tol);
    zone(o, "deck", 0, 0);
    str_cat(o, ");\n");

    o = file(F, "constant/dynamicMeshDict", "dictionary", "dynamicMeshDict");
    str_catf(o, "// The %s the piston; the cells between the crown and the head stretch evenly.\n"
             "dynamicFvMesh   dynamicMotionSolverFvMesh;\nmotionSolver    displacementInterpolation;\ndisplacementInterpolationCoeffs\n{\n"
             "    // faceZone and its table in constant/tables; keep the zones' own order\n    interpolationTables\n    (\n%s        (crown pistonMotion)\n        (deck still)\n    );\n}\n",
             bowl ? "bowl and the crown move with" : "crown moves with", bowl ? "        (bowlFloor pistonMotion)\n" : "");

    o = file(F, "constant/tables/pistonMotion", "scalarVectorTable", "pistonMotion");
    str_catf(o, "// time (s), the piston's displacement from where the mesh was made (m): slider crank, stroke %g mm, rod %g mm, %g rpm, from %g deg\n(\n",
             e->stroke * 1e3, e->rod * 1e3, e->rpm, e->start);
    int n = (int)ceil((fmax(e->end, e->evo) - e->start) / TABLE_DEG) + 10;      /* past the end, for a run made longer by hand */
    for (int i = 0; i <= n; i++) str_catf(o, "(%.10g (0 %.10g 0))\n", i * TABLE_DEG * perDeg, s0 - eng_travel(e, e->start + i * TABLE_DEG));
    str_cat(o, ")\n");
    o = file(F, "constant/tables/still", "scalarVectorTable", "still");
    str_cat(o, "(\n(0 (0 0 0))\n(1e6 (0 0 0))\n)\n");

    o = file(F, "constant/thermophysicalProperties", "dictionary", "thermophysicalProperties");
    str_catf(o, "// One gas with a constant k = %g (engine.ini): R = %.2f J/kg K, Cp = k R/(k - 1).\n"
             "thermoType\n{\n    type            hePsiThermo;\n    mixture         pureMixture;\n    transport       sutherland;\n    thermo          hConst;\n"
             "    equationOfState perfectGas;\n    specie          specie;\n    energy          sensibleEnthalpy;\n}\n\nmixture\n{\n    specie\n    {\n        molWeight   %.8g;\n    }\n"
             "    thermodynamics\n    {\n        Cp          %.8g;\n        Hf          0;\n    }\n    transport                               // air's viscosity\n    {\n        As          1.4792e-06;\n        Ts          116;\n    }\n}\n",
             e->k, mx.R, mx.molW, mx.cp);
    o = file(F, "constant/turbulenceProperties", "dictionary", "turbulenceProperties");
    str_cat(o, "simulationType  laminar;\n");

    char num[40];
    const char *zg = "type            zeroGradient;", *calc = "type            calculated;";
    snprintf(num, sizeof num, "%.8g", p);
    field(F, e, "0/p", "volScalarField", "p", "[1 -1 -2 0 0 0 0]", num, zg, zg, zg);
    snprintf(num, sizeof num, "%.8g", T);
    field(F, e, "0/T", "volScalarField", "T", "[0 0 0 1 0 0 0]", num, zg, zg, zg);
    field(F, e, "0/U", "volVectorField", "U", "[0 1 -1 0 0 0 0]", "(0 0 0)", "type            movingWallVelocity;\n        value           uniform (0 0 0);",
          "type            noSlip;", "type            slip;");
    field(F, e, "0/pointDisplacement", "pointVectorField", "pointDisplacement", "[0 1 0 0 0 0 0]", "(0 0 0)", calc, calc, calc);
}

static bool put(const char *dir, const char *rel, const char *text, char *err, int cap)
{
    char p[PL_PATH], d[PL_PATH]; pl_join(p, sizeof p, dir, rel); pl_dirname(d, sizeof d, p);
    if (pl_mkdirs(d) && pl_write_file(p, text, strlen(text))) return true;
    snprintf(err, (size_t)cap, "Could not write %s", rel);
    return false;
}

bool eng_case_runs(const char *dir)
{
    EngineDef e; char p[PL_PATH];
    if (eng_load(dir, &e) && e.study == ES_MOTORED) return true;
    pl_join(p, sizeof p, dir, "0"); if (pl_is_dir(p)) return false;
    pl_join(p, sizeof p, dir, "0.orig"); return !pl_is_dir(p);
}

bool eng_case_update(const char *dir, const EngineDef *def, int *kept, char *err, int cap)
{
    EngineDef run = *def, *e = &run;
    run.study = ES_MOTORED;
    Files F, O; EngineDef old; O.n = 0; *kept = 0;
    bool had = eng_load(dir, &old) && old.study == ES_MOTORED, ok = true;
    motored_files(e, &F);
    if (had) motored_files(&old, &O);
    for (int i = 0; ok && i < F.n; i++) {
        const char *want = F.f[i].s.s, *was = NULL;
        char p[PL_PATH]; pl_join(p, sizeof p, dir, F.f[i].rel);
        char *cur = pl_read_file(p, NULL);
        for (int k = 0; k < O.n; k++) if (!strcmp(O.f[k].rel, F.f[i].rel)) was = O.f[k].s.s;
        if (!cur || (strcmp(cur, want) && !(was && !strcmp(was, want)))) {
            if (cur && !(was && !strcmp(cur, was))) {                 /* edited by hand, or not ours */
                char b[PL_PATH + 8]; snprintf(b, sizeof b, "%s.bak", F.f[i].rel);
                ok = put(dir, b, cur, err, cap); (*kept)++;
            }
            ok = ok && put(dir, F.f[i].rel, want, err, cap);
        }
        free(cur);
    }
    files_free(&F); files_free(&O);
    if (ok && !eng_save(dir, e)) { snprintf(err, (size_t)cap, "Could not write engine.ini"); ok = false; }
    return ok;
}

bool eng_case_write(const char *dir, const EngineDef *e, char *err, int cap)
{
    BmModel *m = malloc(sizeof *m);
    if (!m) { snprintf(err, (size_t)cap, "Out of memory"); return false; }
    bool ok = eng_mesh_model(e, m, err, cap);
    char *dict = ok ? eng_mesh_dict(e, m) : NULL;
    free(m);
    if (!ok) return false;
    int kept;
    ok = put(dir, "system/blockMeshDict", dict, err, cap)
      && put(dir, "mesher/blocks.ini", "# Q-Continuum, Mesh > Block builder: system/blockMeshDict was written from engine.ini\ntemplate = engine\n", err, cap)
      && eng_case_update(dir, e, &kept, err, cap);
    free(dict);
    return ok;
}

/* rhoPimpleFoam on one core: 4 to 7 core-us per cell and step on 2 000 to 52 000 cells (2026-12-22) */
void eng_motored_cost(const EngineDef *e, const EngMeshInfo *in, EngCost *c)
{
    memset(c, 0, sizeof *c);
    if (!(e->rpm > 0 && in->smallest > 0 && e->end > e->start)) return;
    c->dt = fmin(ENC_STEP_DEG / (6 * e->rpm), ENC_MAX_CO * in->smallest / eng_mean_speed(e));
    c->steps = (e->end - e->start) / (6 * e->rpm) / c->dt;
    c->coreHours = c->steps * in->cells * 6e-6 / 3600;
}

bool eng_motored_check(const char *dir, const EngineDef *e, EngMotoredCheck *r)
{
    memset(r, 0, sizeof *r);
    r->lastDeg = e->start;
    char d[PL_PATH]; pl_join(d, sizeof d, dir, "postProcessing/cylinder");
    const NameList *L = pl_list_dir_cached(d, true, false);          /* one folder for each start of the run */
    for (int i = 0; L && i < L->n; i++) {
        char a[PL_PATH], p[PL_PATH]; pl_join(a, sizeof a, d, L->names[i]); pl_join(p, sizeof p, a, "volFieldValue.dat");
        char *t = pl_read_file(p, NULL), *save = NULL;
        for (char *l = t ? strtok_r(t, "\n", &save) : NULL; l; l = strtok_r(NULL, "\n", &save)) {
            double tm, pr, T0, p0;
            if (l[0] == '#' || sscanf(l, "%lf %lf", &tm, &pr) != 2 || !(pr > 0)) continue;
            double th = eng_theta_of(e, tm);
            eng_motored(e, fmin(fmax(th, e->ivc), e->evo), &T0, &p0);
            double diff = pr / p0 - 1;
            if (!r->n || fabs(diff) > fabs(r->worst)) { r->worst = diff; r->worstDeg = th; }
            if (pr > r->pMax) { r->pMax = pr; r->pMaxDeg = th; }
            if (th > r->lastDeg) r->lastDeg = th;
            r->n++;
        }
        free(t);
    }
    return r->n > 0;
}
