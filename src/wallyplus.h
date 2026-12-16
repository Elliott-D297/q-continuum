/* wallyplus.h -- the first cell for a y+, from the part's own openings and the flow through them (2026-12-14, the user:
   "improve the y+ calculator based off the actual stl geometry and physics and boundary inputs"; then "a mid run y+
   adjustment ... stop and remesh to fix y+").

   Internal flow: each inlet's speed (its own, or its flow rate over its STL area) through its hydraulic diameter
   4 A / P (the STL region's area and edge length); the outlets carry the inlets' volume flow at one speed, Q / their
   area. Each opening is a pipe: Fanning Cf = 16 / Re laminar, Haaland's smooth-pipe friction factor turbulent. The wall
   shear tau = rho U² Cf / 2, u_tau = U sqrt(Cf / 2), and the first cell's centre at y = y+ nu / u_tau, so its height is
   twice that. External flow: a flat plate as long as the part at the free stream, Cf = 0.026 Re^-1/7 (as before).

   Resolved walls want y+ <= the target everywhere: the passage with the most shear sets the first cell. Wall functions
   want 30 to 300 everywhere: the most-sheared at the target, raised so the least-sheared stays at 30 or more.

   A run's own y+ beats any correlation: wp_rescale scales the mesh's first cell by target / measured (y+ grows with the
   first cell's height; u_tau is the flow's, which the first cell barely changes). */
#pragma once
#include <stdbool.h>

#define WP_MAX 32

enum { WP_INLET = 0, WP_OUTLET };

typedef struct {
    const char *name;
    int    kind;          /* WP_INLET, WP_OUTLET                                       */
    double area, perim;   /* m², m (0 unknown: a circle of that area)                   */
    double dh;            /* m, given (0: 4 A / P)                                     */
    double U;             /* an inlet's mean speed, m/s (0 unknown)                     */
} WpPort;

typedef struct {
    bool   internal;
    double L;             /* external: the part's length, m                             */
    double U;             /* external: the free stream, m/s                             */
    double nu;            /* m²/s                                                        */
    double yplus;         /* the target                                                 */
    bool   resolved;      /* resolved walls (else wall functions)                       */
    int    n;
    WpPort port[WP_MAX];
} WpIn;

typedef struct {
    char   name[64];
    int    kind;
    double U, D, Re, Cf, utau;
    double h1;            /* the first cell for the target here alone, m                */
    double yp;            /* the y+ the chosen first cell gives here                    */
} WpPassage;

typedef struct WpOut {
    int    n, gov;        /* the passages; the one that sets the first cell (-1 none)    */
    WpPassage p[WP_MAX];
    double h1;            /* the first cell's height, m                                 */
    double delta;         /* the boundary layer to cover with layers, m                 */
    double Q;             /* internal: the volume flow in, m³/s                          */
    double ypMin, ypMax;  /* the y+ range the first cell gives over the passages         */
    double Re;            /* the governing passage's (or the plate's) Reynolds number   */
    bool   raised;        /* wall functions: raised so the least-sheared stays >= 30     */
} WpOut;

/* false when nothing to work from (no speed, no size or no viscosity) */
bool   wp_design(const WpIn *in, WpOut *o);
/* Fanning friction coefficient of a smooth pipe at Re */
double wp_pipe_cf(double Re);
/* the first cell that brings a run's measured y+ (its walls' mean and greatest) to the target. Resolved: the mean to
   the target and the greatest to no more than 5 target; wall functions: the mean to the target, kept so the
   greatest stays under 300 when it can. 0 when nothing measured. */
double wp_rescale(double h1Mesh, double avg, double max, double target, bool resolved);

/* ---- what a run taught (2026-12-16): each wall's friction velocity from its measured y+ and the height its wall cells really
   have (the prism layer check's mean, not the height the settings ask for: snappy scales the layers to each surface cell, and
   where layers are missing the wall cell is far thicker; asked against measured sent the first cell the wrong way). Kept as a
   ratio to the opening's friction velocity, which follows the speed and the fluid when they change, in mesher/yplus.ini, so it
   still counts after the mesh it was measured on is gone. */
#define WP_WALLS 64
typedef struct {
    char   name[64];
    double k;             /* the wall's friction velocity over the governing opening's                */
    double avg, max;      /* y+ as measured                                                          */
    double h;             /* the wall cells' mean height then, m                                     */
} WpWall;
typedef struct {
    int    n;
    WpWall w[WP_WALLS];
    double geo;           /* the part it was measured on (the caller's number; another part's is no use) */
} WpCal;
/* one wall's measurement; utauRef: the governing opening's friction velocity for that run. false: not usable */
bool   wp_learn(WpCal *c, const char *wall, double avg, double max, double hMean, double nu, double utauRef);
/* a wall's ratio; a wall never measured: the greatest measured (safe), or 1 when nothing was */
double wp_wall_k(const WpCal *c, const char *wall);
bool   wp_cal_save(const char *casePath, const WpCal *c);
bool   wp_cal_load(const char *casePath, double geo, WpCal *c);   /* false: none, or another part's */

/* the first cell for n walls (their friction velocities and areas) at one height everywhere. Resolved: the walls' mean y+ at
   the target, and no wall of 2 % of the area or more over twice it. Wall functions: the mean at the target, the least-sheared
   kept at 30 or more as long as the most-sheared stays under 300. 0: nothing to go on */
double wp_first_cell(const double *utau, const double *area, int n, double nu, double target, bool resolved);
