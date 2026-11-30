/* fehand.c -- see fehand.h */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fehand.h"

/* a face group by name: its index, -1 none */
static int group_of(const FeMesh *m, const char *name) { for (int g = 0; g < m->ng; g++) if (!strcmp(m->gname[g], name)) return g; return -1; }

/* the one group an item acts on, if it is an end face of the bar along ax: -1 low end, +1 high end, 0 not one */
static int end_of(const FeMesh *m, char faces[][64], int nf, int ax, double tol)
{
    if (nf != 1) return 0;
    int g = group_of(m, faces[0]);
    if (g < 0 || !m->gplanar[g] || fabs(m->gnorm[3 * g + ax]) < 0.999) return 0;
    if (fabs(m->gcen[3 * g + ax] - m->lo[ax]) < tol) return -1;
    if (fabs(m->gcen[3 * g + ax] - m->hi[ax]) < tol) return 1;
    return 0;
}

static void dir_of(int dir, const double nrm[3], double v[3])
{
    v[0] = v[1] = v[2] = 0;
    if (dir == DIR_NORMAL) { for (int k = 0; k < 3; k++) v[k] = -nrm[k]; return; }   /* normal: pushing into the face */
    int k = (dir - DIR_PX) % 3; v[k] = dir >= DIR_MX ? -1 : 1;
}

bool fe_hand_check(const FeStudy *s, const FeMesh *m, const FeReport *r, FeHand *h)
{
    memset(h, 0, sizeof *h);
    h->fe = NAN;
    if (!m || !m->n) return false;
    double ext[3]; for (int k = 0; k < 3; k++) ext[k] = m->hi[k] - m->lo[k];
    int ax = 0; for (int k = 1; k < 3; k++) if (ext[k] > ext[ax]) ax = k;
    int a1 = (ax + 1) % 3, a2 = (ax + 2) % 3;
    double L = ext[ax], b = ext[a1], c = ext[a2];
    if (!(L > 0 && b > 0 && c > 0) || L < 3 * fmax(b, c)) return false;               /* a bar: long against its section */
    /* a box: its volume fills the bounding box (no holes, no taper) */
    double vol = r ? r->volume : 0;
    if (!r) for (int f = 0; f < m->nf; f++) {
        double n[3], Af = femesh_face_area(m, f, n), cc[3] = { 0, 0, 0 };
        int k = m->fk[f] == 3 || m->fk[f] == 6 ? 3 : 4;
        for (int j = 0; j < k; j++) for (int d = 0; d < 3; d++) cc[d] += m->x[3 * m->fn[8 * f + j] + d] / k;
        vol += (cc[0] * n[0] + cc[1] * n[1] + cc[2] * n[2]) * Af / 3;
    }
    vol = fabs(vol);
    if (fabs(vol - L * b * c) > 0.01 * L * b * c) return false;
    double tol = 1e-3 * L;
    FeMatProps mp; fe_study_props(s, &mp);
    double E = mp.E / 1e6, rho = mp.rho * 1e-12, A = b * c;                       /* MPa, t/mm³, mm² */
    static const char AX[3] = { 'x', 'y', 'z' };
    char t[200];
    /* one fixed end, nothing else holding it */
    int fixEnd = 0;
    if (fe_an_mechanical(s->analysis)) {
        if (s->nFix != 1 || s->fix[0].kind != FX_FIXED) return false;
        fixEnd = end_of(m, (char (*)[64])s->fix[0].face, s->fix[0].nf, ax, tol);
        if (!fixEnd) return false;
    }
    if (s->analysis == AN_STATIC || s->analysis == AN_BUCKLE) {
        if (s->nLoad != 1 || s->load[0].kind != LD_FORCE) return false;
        int le = end_of(m, (char (*)[64])s->load[0].face, s->load[0].nf, ax, tol);
        int g = s->load[0].nf == 1 ? group_of(m, s->load[0].face[0]) : -1;
        if (g < 0) return false;
        /* or the load spread along a whole side face (the length times a side, flat, square to the bar) */
        bool side = false;
        if (!le && s->analysis == AN_STATIC && m->gplanar[g] && fabs(m->gnorm[3 * g + ax]) < 1e-3)
            for (int k = 0; k < 3; k++) if (k != ax && fabs(m->gnorm[3 * g + k]) > 0.999 && fabs(m->garea[g] - L * ext[3 - ax - k]) < 0.01 * L * ext[3 - ax - k]) side = true;
        if ((!le && !side) || (le && le == fixEnd)) return false;
        double d[3]; dir_of(s->load[0].dir, &m->gnorm[3 * g], d);
        double F = s->load[0].value;
        int ld = fabs(d[ax]) > 0.999 ? ax : fabs(d[a1]) > 0.999 ? a1 : fabs(d[a2]) > 0.999 ? a2 : -1;
        if (ld < 0 || (side && ld == ax)) return false;
        if (side) {                                                               /* a cantilever under a load spread along it */
            double tt = ext[ld], w = A / tt, I = w * tt * tt * tt / 12, q = F / L;
            snprintf(h->title, sizeof h->title, "Cantilever under a spread load: tip deflection");
            wk_init(&h->wk, "A cantilever's tip deflection under a uniform load (Euler-Bernoulli)");
            wk_given(&h->wk, "F", F, "N", "the load, spread evenly along the bar");
            wk_given(&h->wk, "L", L, "mm", "the length");
            snprintf(t, sizeof t, "the depth along %c, the way it bends", AX[ld]); wk_given(&h->wk, "h", tt, "mm", t);
            wk_given(&h->wk, "b", w, "mm", "the width");
            wk_given(&h->wk, "E", E, "MPa", "[[youngs-modulus|Young's modulus]]");
            wk_eq(&h->wk, "q = F / L", "the load per length");
            wk_eq(&h->wk, "I = b h³ / 12", "the second moment of area of the rectangle");
            wk_eq(&h->wk, "δ = q L⁴ / (8 E I)", "the tip deflection of a cantilever under a uniform load");
            wk_eq(&h->wk, "σ = q L² (h/2) / (2 I)", "the bending stress at the root");
            wk_step(&h->wk, "q = %.4g / %.4g = %.5g N/mm;  I = %.4g × %.4g³ / 12 = %.5g mm⁴", F, L, q, w, tt, I);
            h->hand = q * L * L * L * L / (8 * E * I);
            wk_step(&h->wk, "δ = %.5g × %.4g⁴ / (8 × %.4g × %.5g) = %.5g mm", q, L, E, I, h->hand);
            wk_result(&h->wk, "δ", h->hand, "mm", "the tip deflection");
            wk_result(&h->wk, "σ", q * L * L * tt / 4 / I, "MPa", "the root's bending stress");
            if (r && r->hasU) h->fe = r->uMax;
            snprintf(h->why, sizeof h->why, "Beam theory leaves out shear and the root's local stiffening: CalculiX lands within a few per cent of it for a bar %.0f times longer than deep.", L / tt);
            snprintf(h->unit, sizeof h->unit, "mm");
            h->ok = true;
            return true;
        }
        if (s->analysis == AN_STATIC && ld != ax) {                               /* a cantilever loaded across */
            double tt = ext[ld], w = A / tt, I = w * tt * tt * tt / 12;
            snprintf(h->title, sizeof h->title, "Cantilever: tip deflection");
            wk_init(&h->wk, "A cantilever's tip deflection (Euler-Bernoulli)");
            wk_given(&h->wk, "F", F, "N", "the load on the free end");
            wk_given(&h->wk, "L", L, "mm", "the length (fixed end to the loaded one)");
            snprintf(t, sizeof t, "the depth along %c, the way it bends", AX[ld]); wk_given(&h->wk, "h", tt, "mm", t);
            wk_given(&h->wk, "b", w, "mm", "the width");
            wk_given(&h->wk, "E", E, "MPa", "[[youngs-modulus|Young's modulus]]");
            wk_eq(&h->wk, "I = b h³ / 12", "the second moment of area of the rectangle");
            wk_eq(&h->wk, "δ = F L³ / (3 E I)", "the tip deflection of a cantilever");
            wk_eq(&h->wk, "σ = F L (h/2) / I", "the bending stress at the root");
            wk_step(&h->wk, "I = %.4g × %.4g³ / 12 = %.5g mm⁴", w, tt, I);
            h->hand = F * L * L * L / (3 * E * I);
            wk_step(&h->wk, "δ = %.4g × %.4g³ / (3 × %.4g × %.5g) = %.5g mm", F, L, E, I, h->hand);
            wk_result(&h->wk, "δ", h->hand, "mm", "the tip deflection");
            wk_result(&h->wk, "σ", F * L * tt / 2 / I, "MPa", "the root's bending stress (CalculiX's peak is at the root's corner, a little higher)");
            if (r && r->hasU) h->fe = r->uMax;
            snprintf(h->why, sizeof h->why, "Beam theory leaves out shear and the root's local stiffening; with quadratic elements CalculiX lands within about 1 to 3 %% of it for a bar %.0f times longer than deep.", L / tt);
        } else if (s->analysis == AN_STATIC) {                                    /* pulled or pushed along */
            snprintf(h->title, sizeof h->title, "Bar along its length: extension");
            wk_init(&h->wk, "An axially loaded bar's extension");
            wk_given(&h->wk, "F", F, "N", "the load along the bar");
            wk_given(&h->wk, "L", L, "mm", "the length");
            wk_given(&h->wk, "A", A, "mm²", "the cross-section");
            wk_given(&h->wk, "E", E, "MPa", "[[youngs-modulus|Young's modulus]]");
            wk_eq(&h->wk, "δ = F L / (A E)", "Hooke's law for a bar");
            wk_eq(&h->wk, "σ = F / A", "the stress along it");
            h->hand = F * L / (A * E);
            wk_step(&h->wk, "δ = %.4g × %.4g / (%.4g × %.4g) = %.5g mm", F, L, A, E, h->hand);
            wk_result(&h->wk, "δ", h->hand, "mm", "the end's movement along the bar");
            wk_result(&h->wk, "σ", F / A, "MPa", "the stress");
            if (r && r->hasU) h->fe = r->uMax;
            snprintf(h->why, sizeof h->why, "The fixed end stops the section narrowing there ([[poissons-ratio|Poisson's ratio]]), which stiffens the bar a little; CalculiX's largest movement also includes the free end's narrowing.");
        } else {                                                                  /* Euler buckling */
            if (ld != ax) return false;
            double I = fmin(b * c * c * c, c * b * b * b) / 12, P = M_PI * M_PI * E * I / (4 * L * L);
            snprintf(h->title, sizeof h->title, "Column: Euler buckling");
            wk_init(&h->wk, "Euler buckling of a column fixed at one end");
            wk_given(&h->wk, "F", fabs(F), "N", "the load along it");
            wk_given(&h->wk, "L", L, "mm", "the length"); wk_given(&h->wk, "E", E, "MPa", "[[youngs-modulus|Young's modulus]]");
            wk_given(&h->wk, "I", I, "mm⁴", "the least second moment of area (it buckles the thin way)");
            wk_eq(&h->wk, "P = π² E I / (4 L²)", "the critical load, fixed at one end and free at the other");
            wk_eq(&h->wk, "λ = P / F", "the [[buckling-factor|buckling load factor]]");
            wk_step(&h->wk, "P = π² × %.4g × %.5g / (4 × %.4g²) = %.5g N", E, I, L, P);
            h->hand = P / fabs(F);
            wk_result(&h->wk, "λ", h->hand, "", "the load factor");
            if (r && r->nBuck) h->fe = r->bf[0];
            snprintf(h->why, sizeof h->why, "Euler's column is slender and its load stays along it; a stubby bar buckles a little below Euler (shear).");
        }
        snprintf(h->unit, sizeof h->unit, "%s", s->analysis == AN_BUCKLE ? "" : "mm");
        h->ok = true;
        return true;
    }
    if (s->analysis == AN_FREQUENCY) {
        double I = fmin(b * c * c * c, c * b * b * b) / 12;
        h->hand = 1.875 * 1.875 / (2 * M_PI) * sqrt(E * I / (rho * A * L * L * L * L));
        snprintf(h->title, sizeof h->title, "Cantilever: first natural frequency");
        wk_init(&h->wk, "A cantilever's first bending frequency (Euler-Bernoulli)");
        wk_given(&h->wk, "L", L, "mm", "the length"); wk_given(&h->wk, "A", A, "mm²", "the section");
        wk_given(&h->wk, "I", I, "mm⁴", "the least second moment of area (the first mode bends the thin way)");
        wk_given(&h->wk, "E", E, "MPa", "[[youngs-modulus|Young's modulus]]"); wk_given(&h->wk, "ρ", rho, "t/mm³", "the density (tonnes per mm³ with mm, N, MPa)");
        wk_eq(&h->wk, "f₁ = 1.875² / (2π) × √(E I / (ρ A L⁴))", "the first [[natural-frequency|natural frequency]] of a cantilever");
        wk_step(&h->wk, "f₁ = 0.5595 × √(%.4g × %.5g / (%.4g × %.4g × %.4g⁴)) = %.5g Hz", E, I, rho, A, L, h->hand);
        wk_result(&h->wk, "f₁", h->hand, "Hz", "the first mode");
        if (r && r->nModes) h->fe = r->hz[0];
        snprintf(h->unit, sizeof h->unit, "Hz");
        snprintf(h->why, sizeof h->why, "Within a per cent or so for a slender bar; a square section has two equal first modes (it bends either way).");
        h->ok = true;
        return true;
    }
    if (s->analysis == AN_HEAT && !s->transient) {                              /* a bar between two temperatures */
        if (s->nTh != 2 || s->th[0].kind != TH_TEMP || s->th[1].kind != TH_TEMP) return false;
        int e0 = end_of(m, (char (*)[64])s->th[0].face, s->th[0].nf, ax, tol), e1 = end_of(m, (char (*)[64])s->th[1].face, s->th[1].nf, ax, tol);
        if (!e0 || !e1 || e0 == e1) return false;
        double dT = fabs(s->th[0].value - s->th[1].value), k = mp.k;
        h->hand = k * A * 1e-6 * dT / (L * 1e-3);
        snprintf(h->title, sizeof h->title, "Bar between two temperatures: heat through it");
        wk_init(&h->wk, "Conduction along a bar (Fourier's law)");
        wk_given(&h->wk, "k", k, "W/(m K)", "the conductivity"); wk_given(&h->wk, "A", A, "mm²", "the section");
        wk_given(&h->wk, "L", L, "mm", "the length"); wk_given(&h->wk, "ΔT", dT, "K", "between the ends");
        wk_eq(&h->wk, "Q = k A ΔT / L", "Fourier's law, the sides insulated");
        wk_step(&h->wk, "Q = %.4g × %.4g e-6 m² × %.4g / %.4g e-3 m = %.5g W", k, A, dT, L, h->hand);
        wk_result(&h->wk, "Q", h->hand, "W", "the heat through the bar");
        if (r && r->nHeat) h->fe = fabs(r->heat[0].w);
        snprintf(h->unit, sizeof h->unit, "W");
        snprintf(h->why, sizeof h->why, "Exact for a straight bar with insulated sides: the temperature is linear along it, which quadratic elements hold exactly.");
        h->ok = true;
        return true;
    }
    return false;
}
