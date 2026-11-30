/* fehand.h -- a part study checked by hand (improvement plan B8): when the part is a straight bar (its mesh fills its
 * bounding box) held at one end face, the textbook answer worked out with the working shown (Given / Equations / Working /
 * Result) and set against CalculiX's: a cantilever's tip deflection F L³ / (3 E I), an axial bar's F L / (A E), the first
 * bending frequency 1.875² / (2π) √(E I / (ρ A L⁴)), Euler buckling π² E I / (4 L²), and the heat through a bar held at
 * two temperatures k A ΔT / L. Plain C: test_fea_an checks it against the runs it makes. */
#ifndef FEHAND_H
#define FEHAND_H
#include <stdbool.h>
#include "femesh.h"
#include "festudy.h"
#include "fereport.h"
#include "working.h"

typedef struct {
    bool    ok;                    /* the study is one with a textbook answer          */
    char    title[96];             /* "Cantilever: tip deflection"                      */
    double  hand, fe;              /* the hand answer, CalculiX's (NAN: not run yet)    */
    char    unit[16];
    char    why[300];              /* what to expect of the difference                  */
    Working wk;
} FeHand;
bool fe_hand_check(const FeStudy *s, const FeMesh *m, const FeReport *r, FeHand *h);   /* r may be NULL (no run) */
#endif
