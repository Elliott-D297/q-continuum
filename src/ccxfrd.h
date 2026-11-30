/* ccxfrd.h -- every frame of a CalculiX .frd (improvement plan B6): an index of the file's result blocks by frame (an
 * increment, a mode, a time or a frequency point), each block read on demand by its file offset, and the fields a part
 * study shows made from them (displacement, stress and its invariants, strain, plastic strain, temperature, heat flux,
 * reactions, the safety factor). Units are the study's: mm, N, MPa, K, mW/mm² (= kW/m²). Plain C: tested by test_ccxfrd. */
#ifndef CCXFRD_H
#define CCXFRD_H
#include <stdbool.h>

#define CCX_FRD_BLOCKS 16
typedef struct { char name[12]; long off; int nc; } CcxFrdBlock;
/* type: CalculiX's 100C analysis type: 0 static (or a heat step), 1 a time or frequency point (dynamics), 2 a mode,
   4 a buckling mode; value: the load fraction, time, frequency (Hz) or buckling factor; num: the mode or increment number */
typedef struct { double value; int type, num; int nb; CcxFrdBlock b[CCX_FRD_BLOCKS]; } CcxFrame;
typedef struct {
    int nFrames; CcxFrame *f;
    int nNodes, maxId;                        /* the nodes the file lists, the largest id                           */
} CcxFrdIndex;
bool ccx_frd_index(const char *path, CcxFrdIndex *x);   /* false: unreadable, or no result blocks */
void ccx_frd_index_free(CcxFrdIndex *x);
const CcxFrdBlock *ccx_frame_block(const CcxFrame *f, const char *name);   /* NULL when the frame hasn't it */
/* the values of a block (its first nc components) for the nodes: out[i * nc + k] for node index i = map[id]; NAN where
   the block has no value. map: id -> index (-1 none), mapN entries */
bool ccx_frd_block_read(const char *path, const CcxFrdBlock *b, const int *map, int mapN, int n, int nc, float *out);

/* ---- the fields of a frame */
enum { FF_DISP = 0, FF_VM, FF_S1, FF_S2, FF_S3, FF_TRESCA, FF_SXX, FF_SYY, FF_SZZ, FF_SXY, FF_SYZ, FF_SZX, FF_SAFETY,
       FF_EEQ, FF_E1, FF_PEEQ, FF_TEMP, FF_FLUX, FF_RF, FF__N };
typedef struct { const char *name, *block, *unit; int nc; } CcxFieldInfo;
extern const CcxFieldInfo CCX_FIELD[FF__N];
/* the fields the frame can give (yield > 0 for the safety factor): their FF_ codes, how many */
int  ccx_frame_fields(const CcxFrame *f, double yield, int *out);
int  ccx_field_by_name(const char *name);                 /* -1 none */
/* field k of the frame at the nodes, malloc'd n * CCX_FIELD[k].nc (NAN where missing): a harmonic frame's displacement is
   the amplitude of each component (from DISP and DISPI); the safety factor is yield / von Mises, at most 20 */
float *ccx_frame_field(const char *path, const CcxFrame *f, int k, const int *map, int mapN, int n, double yield);
/* the principal values of a symmetric tensor (xx yy zz xy yz zx), largest first */
void ccx_principal(const double s[6], double out[3]);
#endif
