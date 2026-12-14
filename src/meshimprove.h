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
} MeshPass;

/* snappyHexMesh's last "Finished meshing with N illegal faces" (0 for "without any errors"); -1 when neither is there */
long mi_illegal(const char *log);
/* the layer stage's table (patch, faces, target, mesh): the faces-weighted layers asked for and grown; false: no table */
bool mi_layer_cover(const char *log, double *asked, double *grown);
/* a pass from its logs' texts (any may be NULL: not run) */
void mi_read(const char *snapLog, const char *layerLog, const char *checkLog, MeshPass *p);
/* checkMesh passes and snappy left no illegal faces */
bool mi_clean(const MeshPass *p);
/* <0: a is the better mesh. Severe first (inside-out cells), then failed checks, illegal faces, the layers grown, the
   worst non-orthogonality */
int  mi_cmp(const MeshPass *a, const MeshPass *b);
/* one line about a pass: "Mesh OK, 2.0 M cells, 1.0 of 1 layers" / "5 failed checks, 40 cells inside out, ..." */
void mi_summary(const MeshPass *p, char *out, int cap);

/* the changes, tried in this order within their stage, each once */
enum { MI_STACK_1 = 0,      /* the layer stack held to one wall cell, the first layer kept (fewer layers)        */
       MI_STACK_06,         /* to 0.75 of the cell (the intake: 4 layers 1.0 cell thick left 1 illegal face, 0.8 none) */
       MI_ONE_LAYER,        /* one layer, 0.5 to 0.75 of the cell (the intake: 0.58, 0.74 clean; 0.3 40 illegal)  */
       MI_LAYERS_OFF,       /* no layers: only against a severe pass (the user's intake with one layer failed only on 5
                               skewed faces; losing the layers for that is no gain)                                */
       MI_SNAP_ITERS,       /* snapping: more iterations (snapControls nSolveIter 100, nRelaxIter 8, nFeatureSnapIter 15) */
       MI_SNAP_FINER,       /* the surface's minimum cells half the size                                         */
       MI__STEPS };
extern const char *const MI_STEP_NAME[MI__STEPS];

typedef struct {
    int  step;              /* MI_*                                                                  */
    bool layersOnly;        /* the snapped mesh still fits: only the layer stage again               */
    char what[300];         /* what changed, in words, for the pass table                            */
} MiChange;

/* the next change after pass p on settings m (changed in place; snapping overrides set in ov). h: the layered walls'
   surface cell as written (mesher_layer_cell), even: the layered walls' surface cells are one size as written (kept so,
   so the snapped mesh still fits a layers-only pass). tried: MI_* bits already used. false: nothing left to try */
bool mi_next(const MeshPass *p, unsigned tried, MeshCfg *m, double h, bool even, MeshOverrides *ov, MiChange *out);

#endif
