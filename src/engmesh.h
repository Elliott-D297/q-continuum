/* engmesh.h -- the cylinder's mesh from the engine definition (docs/ENGINE_PLAN.md step E1): a 2-D axisymmetric wedge or a
 * full 3-D O-grid cylinder, flat or bowl crown, as a block builder model (bmesh.h), so the preview, the checks and the
 * writing of system/blockMeshDict are the block builder's own.
 *
 * The cylinder's axis is y; y = 0 is the crown at TDC and the flat fire deck is at y = eng_clearance(). The mesh is made at
 * the crank window's start (OpenFOAM time 0) and stretches in y with the piston from there. Cells are uniform hexahedra in
 * each region, with no refinement jumps. Patches: piston (crown and bowl), head, liner; the wedge adds front, back (wedge)
 * and axis: a 0.01 mm hole with a plain patch, for a slip condition, instead of a collapsed axis, whose sliver cells held
 * the X15 runs to a 0.4 us step.
 *
 * Plain C, no drawing: page_engine.c is the form, test_engmesh and engmesh_openfoam the checks. */
#ifndef ENGMESH_H
#define ENGMESH_H
#include <stdbool.h>
#include "bmesh.h"
#include "engine.h"

#define ENM_WEDGE_DEG 5.0          /* the wedge's full angle                      */
#define ENM_AXIS_HOLE 1e-5         /* m, the hole's radius on the axis            */
#define ENM_CELL_LO 2e-5           /* m, the cell sizes accepted                  */
#define ENM_CELL_HI 1e-2

typedef struct {
    double cells;
    int    nRad, nRing, nGap, nBowl;  /* cells: axis (3-D: core) to bowl edge or liner; bowl edge to liner; crown to head; bowl depth */
    int    nCore;                     /* 3-D: along each side of the core square          */
    double gapStart, gapMin, gapMax;  /* crown to head over the window, m                 */
    double hStart, hMin, hMax;        /* the cells' height in that gap, m                 */
    double smallest;                  /* the smallest cell side in the window, m          */
} EngMeshInfo;

/* the smallest gap over the crank window (TDC's when the window holds it), and the largest */
double eng_gap_min(const EngineDef *e);
double eng_gap_max(const EngineDef *e);
/* the counts for e->cell; false with why when the engine can't be meshed */
bool   eng_mesh_info(const EngineDef *e, EngMeshInfo *in, char *err, int cap);
bool   eng_mesh_model(const EngineDef *e, BmModel *m, char *err, int cap);
/* the cell size whose mesh has at most `cells` cells (as near as whole counts allow); 0 when there is none */
double eng_mesh_cell_for(const EngineDef *e, double cells);

/* What a run on it would cost, from the X15 runs (docs/ENGINE_GUIDE.md, E1). An estimate, good to a factor of 2 or so. */
typedef struct { double dt, steps, coreHours; } EngCost;
void   eng_mesh_cost(const EngineDef *e, const EngMeshInfo *in, EngCost *c);

/* a new case holding the engine: engine.ini, system/ (controlDict, fvSchemes, fvSolution, blockMeshDict), and
   mesher/blocks.ini, which opens Mesh on the engine */
bool   eng_case_write(const char *dir, const EngineDef *e, char *err, int cap);
char  *eng_mesh_dict(const EngineDef *e, const BmModel *m);     /* the blockMeshDict's text (malloc'd) */
#endif
