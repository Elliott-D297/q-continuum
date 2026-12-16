/* yplus.h -- the walls' y+ in one place (page_yplus.c): what the setup wants, what a run measured, what the mesh gives */
#ifndef YPLUS_H
#define YPLUS_H

#include "app.h"
#include "wallyplus.h"
#include "layercheck.h"

#define YP_ON_GOOD 0.8                      /* this share of the wall suiting its y+ counts as reached */

/* what the setup wants at the walls (page_setup.c): false laminar, no setup, or no inflow speed yet */
typedef struct WallGoal {
    double target;        /* y+                                                                      */
    bool   resolved;      /* to resolve them (else wall functions)                                   */
    bool   noLog;         /* wall functions were asked for, but the flow is too small or slow to have a log layer for them: sized
                             to resolve the wall instead                                              */
    double nu, utau, U;   /* the governing opening's friction velocity and speed                     */
    double h1;            /* the first cell for it, from the openings alone, m                       */
    char   opening[64];
    WpOut  out;           /* the design it comes from, opening by opening                            */
} WallGoal;
bool setup_wall_goal(Case *c, WallGoal *g);

typedef struct { char name[64]; double avg, max; } YpWallNow;
/* page_runchart.c: each wall's y+ as last written by the case's yPlus function object; at: when (file time). The count */
int  chart_yplus_walls(YpWallNow *o, int cap, double *at);

typedef struct {
    bool     have;
    WallGoal g;
    bool     measured;    /* the friction velocities come from a run (cal), not the openings alone   */
    WpCal    cal;
    const LayerCheck *lc; /* the mesh, NULL while it is being read or there is none                  */
    double   utau[LC_MAX_PATCHES];
    bool     onMesh; LcYplus y;   /* the y+ this mesh's wall cells give                               */
    double   want;        /* one first cell for every wall, m                                        */
} YplusNow;
const YplusNow *yplus_now(Case *c);         /* kept until something changes; NULL: no y+ to aim for yet */
void  yplus_tick(void);                     /* app.c, each frame */
int   yplus_line(const YplusNow *o, char *b, size_t cap);
float yplus_openings(const WpOut *o, float x, float y, float w);   /* each opening with its y+; nothing for one or none */
float yplus_table(const YplusNow *o, float x, float y, float w);   /* the height used */
double stlmesh_part_sig(Case *c);           /* page_stlmesh.c: the part's area and volume in a number */
long long layercheck_sig(void);             /* page_layercheck.c: of the result shown */
#endif
