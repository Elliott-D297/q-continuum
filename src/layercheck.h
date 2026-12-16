/* layercheck.h -- the prism layer check (user request, 2026-12-15: "why don't the prism layers on this object continue? I
 * want you to create a prism layer checker"). Counts the layers that really stand on every wall face of the mesh on disk
 * (not snappy's average per patch), how thick they are, the first cell's height, where they are missing (at sharp corners,
 * at openings, where the surface cell size steps, or on plain wall), and says why from the settings and snappy's own log.
 * Plain C, no drawing: page_layercheck.c runs it on a worker and shows it, test_layercheck checks it.
 *
 * What the reasons are built on, measured on the user's manifold (case-3, 2026-12-15: 163741 wall faces, cells 2.5 mm down
 * to 0.625 mm, the layer stage alone on the kept snapped mesh; the first layer and the stack over the wall cell under them):
 *   layers x growth   first   stack   wall with every layer   with none
 *   10 x 1.5          0.008   0.88     0.3 %                  43 %      (112117 faces failed the determinant check at first)
 *    6 x 1.5          0.040   0.83    64 %                     1.8 %
 *    6 x 1.4          0.056   0.92    73 %                     1.3 %
 *    7 x 1.3          0.062   1.09    64 %                     1.3 %
 *    6 x 1.3          0.081   1.06    77 %                     0.9 %
 *    5 x 1.2          0.145   1.08    87 %                     0.5 %
 *    5 x 1.3          0.105   0.95    88 %                     0.5 %
 * All passed checkMesh. One face snappy refuses takes layers off its neighbours too, a layer less for each face away. */
#ifndef LAYERCHECK_H
#define LAYERCHECK_H

#include <stdbool.h>
#include "stlmesh.h"

#define LC_MAX_PATCHES 256
#define LC_NOT_WALL 255                     /* LayerCheck.layers on a face that isn't a checked wall */

enum { LC_SRC_SET = 0,      /* the cells snappy says it added (constant/polyMesh/sets/addedCells)           */
       LC_SRC_SNAPPED,      /* the cells past the kept snapped mesh's count (snappy adds them at the end)   */
       LC_SRC_SHAPE };      /* told by their shape: a run of flat cells from the wall (any mesher)          */

/* where a wall face is, the first that applies; "near": within two faces of it */
enum { LC_CORNER = 0,       /* near an edge the wall turns at by more than LC_CORNER_DEG                    */
       LC_OPENING,          /* near an inlet, outlet or another boundary without layers                     */
       LC_STEP,             /* near a place where the surface cells change size                             */
       LC_PLAIN,            /* smooth, evenly meshed wall                                                   */
       LC__PLACES };
extern const char *const LC_PLACE[LC__PLACES];
#define LC_CORNER_DEG 40.0

typedef struct {
    char   name[64];
    int    asked;                           /* layers asked for (0: not known)          */
    long   faces;
    double area, full, part, none;          /* m2: every layer asked for, some, none    */
    double grown;                           /* layers, averaged over the faces          */
    double thick;                           /* the stack where there is one, m, mean    */
    double firstMed, firstMax;              /* the cell on the wall, its height, m      */
    double firstMean;                       /* its faces' plain mean, as OpenFOAM averages y+ */
} LcPatch;

typedef struct { double area, full, none, grown; /* layers x area */ } LcPlace;

typedef struct LayerCheck {
    bool   ok;
    char   err[200];
    int    source;                          /* LC_SRC_*                                 */
    bool   askedKnown;                      /* from snappy's log (else: the most found on each patch) */
    int    nPatch; LcPatch p[LC_MAX_PATCHES];   /* the checked walls                    */
    LcPlace place[LC__PLACES];
    double area, full, part, none, grown;   /* all of them together (grown: face mean)  */
    double firstMed, firstMax, cellMed;     /* m; cellMed: the surface cells' size      */
    int    asked;                           /* the most asked for on any wall           */
    long   nWall;
    long   hist[65];                        /* wall faces with k layers                 */
    /* for the pictures */
    long   nInternal, nBnd;
    unsigned char *layers;                  /* nBnd: layers on each boundary face, LC_NOT_WALL */
    unsigned char *place_of;                /* nBnd: LC_CORNER ..                       */
    unsigned char *patch_of;                /* nBnd: the checked wall it is on (p[])    */
    float *firstH, *faceA;                  /* nBnd: the wall cell's height, m; the face's area, m2 */
    long   nCells;
    unsigned char *cellLayer;               /* nCells: which layer from the wall (1 ..), 0 not a layer */
} LayerCheck;

/* read the mesh in <casePath>/constant/polyMesh and check its wall layers. Slow on a big mesh (seconds): a worker's job */
bool lc_check(const char *casePath, LayerCheck *r);
void lc_free(LayerCheck *r);

/* the layers run on: the sharp corners' mean share of the layers asked for (the whole wall's where there are no corners) */
double lc_round_corners(const LayerCheck *r);

/* ---- the y+ these wall cells give, each at its own height: y+ = h u_tau / (2 nu), u_tau from each wall's (p[]'s order) */
typedef struct {
    double med;                             /* the area's median over the faces with layers (all, when none have) */
    double p95;                             /* 95 % of the wall's area is at or under it        */
    double on;                              /* the share of the wall's area that suits: up to twice the target resolved, 30 to 300 for wall functions */
    double patch[LC_MAX_PATCHES];           /* each wall's median, the same way                 */
} LcYplus;
bool lc_yplus(const LayerCheck *r, const double *utau, double nu, double target, bool resolved, LcYplus *o);

/* snappy's layers per patch from its log: the table before the layers ("patch faces layers avg thickness") or the final one.
   false: patch not in it, or with another number of faces (another mesh's log) */
bool lc_log_asked(const char *log, const char *patch, long faces, int *asked);
/* the check most faces failed at snappy's first try with every layer in ("determinant", "tet", ...; "" none) and how many */
long lc_log_first_try(const char *log, char *what, int cap);

/* ---- why, and what to change */
#define LC_FIRST_BAD 0.025                  /* thinner than this much of its wall cell the first layer doesn't grow */
#define LC_FIRST_GOOD 0.05                  /* from here nearly all of them do                                      */
#define LC_STACK_MAX 1.0                    /* wall cells the stack may be thick: thicker, fewer of them stay whole  */
#define LC_WRAP_FIRST 0.12                  /* the same two when the layers are grown one at a time                 */
#define LC_WRAP_BAD 0.1                     /* (the minThickness written then: mesher snappyHexMeshDict)            */
#define LC_WRAP_STACK 1.45
#define LC_WRAP_OUTER 0.4                   /* and their outer layer                                                 */

/* what holds (docs/CALCULATORS.md, "Prism layer check"): grown all together, and grown one at a time round the corners
   (MeshCfg.layerWrap), where a thicker outer layer and stack hold but the first layer can't be as thin */
typedef struct { double first, outer, stack, bad; } LcLimits;        /* bad: a thinner first layer isn't grown at all */
const LcLimits *lc_limits(const MeshCfg *m);

typedef struct {
    double first, stack;                    /* the first layer and the stack, over the wall cell, as snappy gets them */
    double h;                               /* the wall cell, m                                                     */
    LcLimits lim;                           /* what holds for layers grown this way                                  */
} LcStack;
void lc_stack(const MeshCfg *asWritten, LcStack *s);

enum { LY_NONE = 0,         /* nothing wrong to say                                                  */
       LY_THIN,             /* the first layer too flat for its cell: snappy's quality checks remove it */
       LY_THICK,            /* the stack thicker than its wall cell                                  */
       LY_STEPS,            /* the layers break where the surface cells change size                  */
       LY_SHAPE,            /* the shape: corners and openings                                       */
       LY_OTHER };          /* short, and none of these                                              */
/* the main reason; r may be NULL (before meshing: only LY_THIN, LY_THICK or LY_NONE) */
int lc_why(const LayerCheck *r, const LcStack *s);

/* a stack these wall cells take: the first layer no thinner than LC_FIRST_GOOD of the cell and the total no thicker than
   LC_STACK_MAX, with as many of the layers asked for as fit. Changes layers, stretch and prismPct; false: it is one already */
bool lc_fix(MeshCfg *m, double h);
/* layers from a first one f wall cells thick, within the limits (f is brought into them): the slowest growth, 1.2 to 1.5, whose
   outer layer reaches the limits' and whose stack fits, with as many layers as fit (nMax at most). false: none does */
bool lc_plan(MeshCfg *m, double h, double f, int nMax);

#endif
