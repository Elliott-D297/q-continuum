/* fesweep.h -- studies of a part (improvement plan B7): the same part study again with one thing changed, the load, the
 * material or the element size, each variant a folder of its own (<project>/studies/<name>/v<k>: the part's file, its
 * study.ini changed, the mesh copied unless the element size is what changes). Each runs from the command line
 * (q-continuum fea <variant>), so a size sweep meshes each in SALOME; their answers are read back side by side, and a
 * size sweep's give the Grid Convergence Index (gci.c) on a chosen answer. Plain C: test_fea_an checks it. */
#ifndef FESWEEP_H
#define FESWEEP_H
#include <stdbool.h>
#include "festudy.h"
#include "pl_util.h"

enum { SW_LOAD = 0, SW_MATERIAL, SW_SIZE, SW__N };
extern const char *const SW_WORD[SW__N], *const SW_NAME[SW__N];
#define SW_MAXV 12
typedef struct {
    char name[64];                 /* the folder under studies/ */
    int  kind;                     /* SW_*                      */
    int  n; char val[SW_MAXV][64]; /* the values: load factors, material names, element sizes (mm) */
} FeSweep;
/* a new sweep of proj (its folder and every variant written); name picked ("load-1" ...) */
bool fe_sweep_create(const char *proj, int kind, char vals[][64], int n, FeSweep *out, char *err, int cap);
int  fe_sweep_list(const char *proj, FeSweep *out, int max);
void fe_sweep_dir(const char *proj, const FeSweep *w, char *out, size_t cap);
void fe_sweep_variant(const char *proj, const FeSweep *w, int i, char *out, size_t cap);
bool fe_sweep_delete(const char *proj, const FeSweep *w);
/* what a variant found (from its report): -1 / NAN where it doesn't apply */
enum { SQ_VM = 0, SQ_U, SQ_SF, SQ_F1, SQ_BF, SQ_TMAX, SQ_PEAK, SQ__N };
extern const char *const SQ_NAME[SQ__N], *const SQ_UNIT[SQ__N];
typedef struct { bool done, failed; int nodes, elems; double q[SQ__N]; } FeSweepRes;
bool fe_sweep_result(const char *vdir, FeSweepRes *r);
/* the x of variant i for a chart: the factor, the size, else its index (a material) */
double fe_sweep_x(const FeSweep *w, int i);
#endif
