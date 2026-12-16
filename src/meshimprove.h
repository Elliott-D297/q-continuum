/* meshimprove.h -- iterative meshing (user request, 2026-12-14: "the remesh just exploded my mesh. Allow for iterative
 * meshing as well, trying to get the quality better and better"). Each pass's result is read from its logs (snappy's own
 * final checks after the snap and the layer stages, the layer coverage, checkMesh), passes are compared, and the next
 * change is chosen from where it went wrong: the layer stage (a thinner stack, keeping the first layer, then fewer layers,
 * then none) or the snap stage (more snapping, then finer surface cells). Plain C, no drawing: page_meshimprove.c runs the
 * passes, test_meshimprove checks the reading and the choices.
 *
 * What the ladder is built on, measured on the user's intake (2026-12-14, 16 processes, the layer stage alone on the kept
 * snapped mesh, 0.625 mm wall cells): 4 layers 3.1 cells thick left 1213 illegal faces; the same 4 layers 1.25 cells
 * thick 11, 1.0 cell 1, 0.8 cell none; one layer 0.58 or 0.74 of the cell none. snappy's own layer controls hardly mattered: no relaxed iterations 921,
 * featureAngle 60 1270, a smaller medial ratio 1399. The stack's thickness against its cells is what breaks it. */
#ifndef MESHIMPROVE_H
#define MESHIMPROVE_H

#include <stdbool.h>
#include "stlmesh.h"
#include "meshopts.h"

typedef struct {
    bool   have;            /* log.checkMesh was read                                                  */
    bool   meshOk;          /* checkMesh: "Mesh OK."                                                   */
    long   cells;
    int    failed;          /* checkMesh's failed checks (***)                                         */
    long   inside;          /* cells and faces inside out: negative volumes and wrong-way face pyramids */
    long   snapIllegal;     /* snappy's final check after castellating and snapping: illegal faces; -1 not run */
    long   layerIllegal;    /* after the layer stage; -1: no layer stage                               */
    double layersAsked;     /* the layers asked for and grown, averaged over the layered patches' faces (0: none) */
    double layersGrown;
    double nonOrtho, skew;  /* checkMesh's worst (NAN: not printed)                                   */
    bool   severe;          /* cells inside out, open cells, or faces near 90° non-orthogonal: not runnable as it is.
                               Otherwise checkMesh's failures (a few skewed faces) are worth improving, not losing the layers over */
    /* from the prism layer check and the y+ the mesh's wall cells give (2026-12-16); lay, yHave: known */
    bool   lay;
    double full, bare;      /* the share of the wall's area with every layer asked for, and with none  */
    double corner;          /* the layers at the sharp corners over those asked (lc_round_corners): do they carry on round it */
    double grown;           /* layers, the wall's mean by area                                         */
    int    why;             /* LY_* (layercheck.h)                                                     */
    bool   yHave, yRes;     /* yRes: resolved walls (else wall functions)                              */
    double yGoal, yMed, yOn;/* the y+ wanted; the layered wall's median; the share of the wall it suits */
    bool   strict;          /* meshed with snappy's quality limits held tighter than OpenFOAM's (mi_strict); shown only */
} MeshPass;

/* the overrides hold snappy's quality limits tighter than OpenFOAM's defaults (maxNonOrtho 65, maxInternalSkewness 4,
   maxBoundarySkewness 20) */
bool mi_strict(const MeshOverrides *ov);

/* snappyHexMesh's last "Finished meshing with N illegal faces" (0 for "without any errors"); -1 when neither is there */
long mi_illegal(const char *log);
/* snappy's illegal faces that are defects: its last final check's counts but non-orthogonality and skewness (those are
   judged by checkMesh's numbers, alike for every pass; snappy's own count of them follows its limits, which Improve
   tightens). The total when there is no breakdown; -1 when the log has no final check */
long mi_defects(const char *log);
/* the layer stage's table (patch, faces, target, mesh): the faces-weighted layers asked for and grown; false: no table */
bool mi_layer_cover(const char *log, double *asked, double *grown);
/* a pass from its logs' texts (any may be NULL: not run) */
void mi_read(const char *snapLog, const char *layerLog, const char *checkLog, MeshPass *p);
/* what a mesh has to reach to be good enough, the user's to set on Mesh > Generate (2026-12-16: "allow me to select ... what criteria
   the final mesh should have"). Shares 0 to 1, 0: don't mind; NULL where one is taken: MI_WANT_DEFAULT */
typedef struct {
    double full;            /* the wall's share with every layer (and at most 1 % of it bare; more when full is under 90 %) */
    double corner;          /* the layers at the sharp corners over those asked                        */
    double y;               /* the wall's share the y+ suits                                           */
    double ortho;           /* the worst non-orthogonality, degrees (at most 70: checkMesh's severe)    */
} MiWant;
extern const MiWant MI_WANT_DEFAULT;   /* 0.9, 0.7, 0.8, 70 */
/* each true when it isn't known */
bool mi_layers_ok(const MeshPass *p, const MiWant *w);
bool mi_yplus_ok(const MeshPass *p, const MiWant *w);
bool mi_ortho_ok(const MeshPass *p, const MiWant *w);
/* good enough: checkMesh passed (mi_clean) and all three */
bool mi_good(const MeshPass *p, const MiWant *w);
/* how good the layers and the y+ are together, 0 to 1: continuity first, then the y+. */
double mi_layer_score(const MeshPass *p);
/* checkMesh passes, snappy left no defects (mi_defects) and no face is over 70° non-orthogonal (checkMesh's severe ones) */
bool mi_clean(const MeshPass *p);
/* <0: a is the better mesh. Severe first (inside-out cells), then cells inside out, failed checks, illegal faces; then,
   alike so far, quality: losing layers (coverage down by more than 5 % of those asked), the worst non-orthogonality (1°
   apart), the worst skewness (0.2 apart), the coverage */
int  mi_cmp(const MeshPass *a, const MeshPass *b);
/* one line about a pass: "Mesh OK, 2.0 M cells, 1.0 of 1 layers" / "5 failed checks, 40 cells inside out, ..." */
void mi_summary(const MeshPass *p, char *out, int cap);

/* the changes. The ladder picks them in an order that depends on what is wrong with the best pass (mi_next) */
enum { MI_STACK_1 = 0,      /* the layer stack held to one wall cell, the first layer kept (fewer layers)        */
       MI_STACK_06,         /* to 0.75 of the cell (the intake: 4 layers 1.0 cell thick left 1 illegal face, 0.8 none) */
       MI_ONE_LAYER,        /* one layer, 0.5 to 0.75 of the cell (the intake: 0.58, 0.74 clean; 0.3 40 illegal)  */
       MI_LAYERS_OFF,       /* no layers: only against a severe pass (the user's intake with one layer failed only on 5
                               skewed faces; losing the layers for that is no gain)                                */
       MI_SNAP_ITERS,       /* snapping: more iterations (snapControls nSolveIter 100, nRelaxIter 8, nFeatureSnapIter 15) */
       MI_SNAP_FINER,       /* the surface's minimum cells half the size                                         */
       MI_QUAL_SKEW,        /* snappy's skewness limits held to checkMesh's 4 (boundary faces: OpenFOAM's 20). The intake:
                               5 boundary faces 8.96 from the layer stage gone, layers kept (MESH_SETUP_PLAN.md)    */
       MI_QUAL_NONORTHO,    /* snappy's maxNonOrtho lower (5° under the limit or 2° under the worst face, to 45°), layer
                               stage only. The intake: 55 took the worst from 64.7° to the snapped mesh's 56.4°      */
       MI_QUAL_WHOLE,       /* the same limit through the snap stage too (the whole mesh)                           */
       MI_REFINE,           /* sphere zones one level finer where checkMesh flagged faces (its face sets, located by
                               foamToVTK after checkMesh); again: one more level there, at most 2 under the wall cell */
       MI_SMOOTH,           /* smoother refinement transitions: volume growth 1.2 to 1.1 to 1.07 (nCellsBetweenLevels 3,
                               5, 7), the whole mesh                                                                */
       /* for the layers and the y+ (mi_next_goal; 2026-12-16, the user: "the main focus would be improving the continuation of
          these layers ... around the object") */
       MI_LAY_WRAP,         /* the layers grown one at a time and carried round sharp edges (MeshCfg.layerWrap)      */
       MI_LAY_FIT,          /* a stack these cells take, its first layer as near the y+'s as they allow              */
       MI_LAY_FEWER,        /* one layer fewer, the first thicker                                                    */
       MI_LAY_EVEN,         /* the walls' surface cells all one size, the whole mesh                                 */
       MI_LAY_CELLS,        /* the walls' surface cells finer, so a first layer thin enough for the y+ grows         */
       MI__STEPS };
extern const char *const MI_STEP_NAME[MI__STEPS];
/* a change that may go further each time it helps (else: used once) */
bool mi_repeatable(int step);

typedef struct {
    int  step;              /* MI_*                                                                  */
    bool layersOnly;        /* the snapped mesh still fits: only the layer stage again               */
    char what[300];         /* what changed, in words, for the pass table                            */
} MiChange;

#define MI_FLAGGED_DIR "mesher/improve/flagged"   /* foamToVTK's output of checkMesh's face sets, after each Generate */

/* the faces checkMesh flagged (their centres), from its face sets written by foamToVTK as legacy ASCII VTK */
typedef struct { double (*pt)[3]; int n, cap; } MiFlagged;
/* the polygons' centres in one such file added to f (grown as needed); false: not a legacy ASCII POLYDATA file */
bool mi_flagged_add(MiFlagged *f, const char *vtkText);
void mi_flagged_free(MiFlagged *f);
/* the flagged faces in groups: faces nearer than link to one of the group's join it. Largest first; their centre and the
   distance to the farthest face */
typedef struct { double c[3]; double r; int n; } MiCluster;
int  mi_clusters(const MiFlagged *f, double link, MiCluster *out, int cap);

/* the layer stack held to S wall cells (h: the wall cell as written), the first layer kept: fewer layers, growing faster
   if the outer one would be under LAYER_OUTER_MIN of the cell; one layer S thick when even one doesn't fit. false: it is
   that thin already */
bool mi_hold_stack(MeshCfg *m, double h, double S);

/* the next change from the best pass so far, made on its settings m (changed in place) and overrides ov (changed in place:
   save them). h: the layered walls' surface cell as written (mesher_layer_cell); even: the layered walls' surface cells
   are one size as written (kept so, so the snapped mesh still fits a layers-only pass). spent: MI_* bits not to use again.
   fl: the faces the best pass's checkMesh flagged (NULL or none: no refinement there).
   A failing best: changes against what fails; a passing one: changes for quality. false: nothing left to try */
typedef struct {
    bool layersOnly;        /* only changes the layer stage can make on the kept snapped mesh: the layer tuner */
    bool quality;           /* with the layers and the y+ reached (or nothing left for them), go on to the mesh's quality */
    bool even;              /* the machine takes the mesh with even surface cells under the layers       */
    int  finer;             /* levels the walls' surface cells may be refined for the y+ (0 none)        */
    const MiWant *want;     /* what is good enough (NULL: MI_WANT_DEFAULT)                              */
} MiGoal;
/* as mi_next, working toward the layers and the y+ too: a failing best as mi_next (a stack its cells can't take first), a
   passing one for the layers, then the y+, then (quality) as mi_next */
bool mi_next_goal(const MeshPass *best, const MiGoal *g, unsigned spent, MeshCfg *m, double h, bool even, MeshOverrides *ov, const MiFlagged *fl, MiChange *out);
bool mi_next(const MeshPass *best, unsigned spent, MeshCfg *m, double h, bool even, MeshOverrides *ov, const MiFlagged *fl, MiChange *out);

#endif
