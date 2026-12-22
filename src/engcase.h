/* engcase.h -- the engine's case files (docs/ENGINE_PLAN.md step E2): the motored run, gas squeezed and let out again by the
 * moving piston with no spark, in rhoPimpleFoam.
 *
 * The piston follows the slider crank from a table (constant/tables/pistonMotion) and the mesh between the crown and the
 * head stretches evenly with it (displacementInterpolation, on the planes system/topoSetDict.engine marks: the bowl's floor,
 * the crown, the deck). A bowl therefore rides with the piston unchanged; a Laplacian motion solver would squash it on a
 * long stroke. The walls take no heat and the gas has one constant k, so the pressure has an exact answer to be checked
 * against: p V^k. Plain C, no drawing. */
#ifndef ENGCASE_H
#define ENGCASE_H
#include <stdbool.h>
#include "engine.h"
#include "engmesh.h"

#define ENC_ZONES_DICT "system/topoSetDict.engine"   /* run after blockMesh: topoSet -dict this */
#define ENC_STEP_DEG 0.25                            /* the largest time step, deg crank: the curve within about 0.25 % */
#define ENC_MAX_CO 0.5

/* a new motored case holding the engine: engine.ini, the mesh's dictionary, mesher/blocks.ini (which opens Mesh on the engine)
   and everything the run needs */
bool eng_case_write(const char *dir, const EngineDef *e, char *err, int cap);
/* true: the engine owns this case's run (its engine.ini is a motored one, or the case has no fields of its own yet) */
bool eng_case_runs(const char *dir);
/* The motored run's files brought up to e, and engine.ini saved as a motored study. A file is written only when it is missing or when the
   change from the engine.ini there alters it, so hand edits to the others stay; an edited file that has to change is kept
   as <file>.bak and counted in *kept. */
bool eng_case_update(const char *dir, const EngineDef *e, int *kept, char *err, int cap);
void eng_motored_cost(const EngineDef *e, const EngMeshInfo *in, EngCost *c);

/* the run's mean pressure (postProcessing/cylinder) against p V^k */
typedef struct {
    int    n;                    /* time steps read */
    double lastDeg;              /* how far it got */
    double worst, worstDeg;      /* the largest relative difference (signed), and where */
    double pMax, pMaxDeg;        /* Pa */
} EngMotoredCheck;
bool eng_motored_check(const char *dir, const EngineDef *e, EngMotoredCheck *r);   /* false: no results */
#endif
