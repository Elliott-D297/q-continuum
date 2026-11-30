/* fecfd.h -- one-way CFD to FEA (improvement plan B9): an OpenFOAM case's wall pressure or temperature brought onto a part
 * study's faces. Importing samples the case's patch faces once (the Visualization engine's reader: constant/polyMesh and a
 * time's p or T) and keeps them in the study (cfd/<name>.csv: x y z in mm, the value in MPa or K), so the study runs again,
 * and from the command line, without the CFD case. At the deck each picked face takes the value of the nearest sample
 * (a grid of the samples finds it): a pressure becomes a traction on the face, a temperature each node's own *BOUNDARY.
 * Plain C: test_fea_an checks it on a cube case with a known field. */
#ifndef FECFD_H
#define FECFD_H
#include <stdbool.h>

typedef struct {
    char   time[32];                  /* the time read                                                   */
    int    nPatch; char patch[16][64];/* the patches sampled                                             */
    long   n;                         /* samples                                                         */
    bool   kinematic;                 /* p in m²/s² (an incompressible solver), multiplied by rho        */
    double rho;                       /* the density used                                                */
    double lo, hi;                    /* the values' range, in the study's unit (MPa, K)                 */
    double force[3];                  /* pressure: the CFD side's own sum of p n A over the patches (N)  */
} FeCfdInfo;
/* field "p" or "T"; time "" for the latest; patches "" for every wall patch, else names separated by spaces or commas;
   rho for a kinematic p (<= 0: the case's Physics > Setup density, else 1.204); mmPerUnit the case's length unit in mm
   (1000 for metres); ref (Pa) taken off the pressure (an outlet at 0 is gauge pressure already) */
bool fe_cfd_import(const char *casePath, const char *field, const char *time, const char *patches, double rho, double mmPerUnit,
                   double ref, const char *outCsv, FeCfdInfo *info, char *err, int cap);

/* the samples in a study, and the nearest one to a point */
typedef struct { long n; double *x; double *v; double lo[3], hi[3]; double h; int gn[3]; long *gOff, *gIdx; } FeCloud;
bool   fe_cloud_load(const char *csv, FeCloud *c);
void   fe_cloud_free(FeCloud *c);
double fe_cloud_nearest(const FeCloud *c, const double x[3], double *dist);   /* NAN when empty */
long   fe_cloud_nearest_i(const FeCloud *c, const double x[3]);                 /* its index, -1 when empty */
/* a cached cloud by path (reloaded when the file changes); NULL when it can't be read */
const FeCloud *fe_cloud_get(const char *csv);
#endif
