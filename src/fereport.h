/* fereport.h -- what a part study's run found, in numbers (improvement plan B6): the part's mass, the largest displacement and
 * stress and where they are, the least safety factor, each support's reaction (study.dat's totals) against the loads, the
 * temperatures and the heat through each held face, the modes with the share of the mass each moves, the buckling factors,
 * a dynamic run's peak. The Results page shows it; the report export (plan B8) writes it. Plain C: test_fea_an checks it. */
#ifndef FEREPORT_H
#define FEREPORT_H
#include <stdbool.h>
#include "femesh.h"
#include "festudy.h"
#include "pl_util.h"

#define FR_MAXMODES 64
typedef struct {
    bool   ok;                              /* there are results                                              */
    int    analysis;
    double volume, mass;                    /* mm³, kg                                                       */
    bool   hasU; double uMax, uAt[3]; char uWhere[80];
    bool   hasS; double vmMax, vmAt[3]; char vmWhere[80]; double yield, sfMin;   /* yield MPa (0: none)    */
    bool   hasT; double tMin, tMax;
    int    nSup; struct { char name[120]; double f[3]; bool have; } sup[FE_MAXITEM];   /* reactions, N             */
    double load[3]; bool loadKnown;         /* the face loads' total (no body loads): the reactions' balance  */
    int    nHeat; struct { char name[120]; double w; } heat[FE_MAXITEM];             /* through held faces, W    */
    int    nModes; double hz[FR_MAXMODES], mfrac[FR_MAXMODES][3];                   /* effective mass shares 0..1 */
    int    nBuck; double bf[16];
    bool   hasPeak; double peakU, peakAt;    /* dynamic: the largest |u| over time and when (s); harmonic: at what frequency (Hz) */
    double finalValue;                       /* the last frame's time or load fraction                         */
} FeReport;
bool fe_report_make(const char *proj, const FeStudy *s, const FeMesh *m, FeReport *r);
/* the report as Markdown (headings, a table per list) for the report export */
void fe_report_markdown(const FeReport *r, const FeStudy *s, Str *o);
#endif
