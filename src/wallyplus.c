/* wallyplus.c -- the first cell for a y+ from the part's openings and its flow: wallyplus.h */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "wallyplus.h"

double wp_pipe_cf(double Re)
{
    if (!(Re > 0)) return 0;
    if (Re < 2300) return 16 / Re;
    double a = -1.8 * log10(6.9 / Re);                  /* Haaland, smooth: 1/sqrt(f) = -1.8 log10(6.9/Re) */
    return 1 / (a * a) / 4;                            /* Darcy f to Fanning Cf */
}

static void passage(WpPassage *p, const char *name, int kind, double U, double D, double nu, double yplus)
{
    memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", name ? name : "");
    p->kind = kind; p->U = U; p->D = D;
    p->Re = U * D / nu;
    p->Cf = wp_pipe_cf(p->Re);
    p->utau = U * sqrt(0.5 * p->Cf);
    p->h1 = p->utau > 0 ? 2 * yplus * nu / p->utau : 0;
}

static double port_d(const WpPort *q)
{
    if (q->dh > 0) return q->dh;
    if (q->area > 0 && q->perim > 0) return 4 * q->area / q->perim;
    return q->area > 0 ? sqrt(4 * q->area / M_PI) : 0;
}

bool wp_design(const WpIn *in, WpOut *o)
{
    memset(o, 0, sizeof *o);
    o->gov = -1;
    if (!(in->nu > 0) || !(in->yplus > 0)) return false;
    double nu = in->nu, yp = in->yplus;
    if (!in->internal) {
        if (!(in->U > 0) || !(in->L > 0)) return false;
        WpPassage *p = &o->p[o->n++];
        memset(p, 0, sizeof *p);
        snprintf(p->name, sizeof p->name, "the part");
        p->U = in->U; p->D = in->L;
        p->Re = in->U * in->L / nu;
        p->Cf = 0.026 * pow(p->Re, -1.0 / 7);
        p->utau = p->U * sqrt(0.5 * p->Cf);
        p->h1 = 2 * yp * nu / p->utau;
        o->gov = 0; o->h1 = p->h1; o->Re = p->Re;
        o->delta = p->Re < 5e5 ? 4.91 * in->L / sqrt(p->Re) : 0.37 * in->L * pow(p->Re, -0.2);
    } else {
        double aOut = 0;
        for (int i = 0; i < in->n; i++) {
            const WpPort *q = &in->port[i];
            if (q->kind == WP_INLET && q->U > 0 && q->area > 0) o->Q += q->U * q->area;
            if (q->kind == WP_OUTLET && q->area > 0) aOut += q->area;
        }
        for (int i = 0; i < in->n && o->n < WP_MAX; i++) {
            const WpPort *q = &in->port[i];
            double D = port_d(q), U = q->kind == WP_INLET ? q->U : aOut > 0 ? o->Q / aOut : 0;
            if (!(U > 0) || !(D > 0)) continue;
            passage(&o->p[o->n++], q->name, q->kind, U, D, nu, yp);
        }
        if (!o->n) return false;
        /* the most-sheared passage sets the first cell */
        int g = 0;
        for (int i = 1; i < o->n; i++) if (o->p[i].utau > o->p[g].utau) g = i;
        o->gov = g; o->h1 = o->p[g].h1; o->Re = o->p[g].Re;
        /* the boundary layer: a developed pipe's fills it to the axis; layers cover a quarter of the narrowest
           passage at most (the core is the mesh's) */
        double dmin = o->p[0].D;
        for (int i = 1; i < o->n; i++) dmin = fmin(dmin, o->p[i].D);
        double plate = o->p[g].Re < 5e5 ? 4.91 * o->p[g].D / sqrt(fmax(1, o->p[g].Re)) : 0.37 * o->p[g].D * pow(o->p[g].Re, -0.2);
        o->delta = fmin(fmax(plate, 0), 0.25 * dmin);
        if (!(o->delta > 0)) o->delta = 0.25 * dmin;
    }
    /* wall functions: the least-sheared passage stays in the log layer */
    if (!in->resolved && o->n > 1) {
        double umin = o->p[0].utau;
        for (int i = 1; i < o->n; i++) umin = fmin(umin, o->p[i].utau);
        double h30 = umin > 0 ? 2 * 30 * nu / umin : 0;
        if (h30 > o->h1) { o->h1 = h30; o->raised = true; }
    }
    o->ypMin = 1e30; o->ypMax = 0;
    for (int i = 0; i < o->n; i++) {
        o->p[i].yp = 0.5 * o->h1 * o->p[i].utau / nu;
        o->ypMin = fmin(o->ypMin, o->p[i].yp);
        o->ypMax = fmax(o->ypMax, o->p[i].yp);
    }
    return o->h1 > 0;
}

double wp_rescale(double h1Mesh, double avg, double max, double target, bool resolved)
{
    if (!(h1Mesh > 0) || !(avg > 0) || !(target > 0)) return 0;
    double k = target / avg;
    if (resolved) { if (max > 0) k = fmin(k, 5 * target / max); }
    else if (max > 0 && max * k > 300) k = fmax(30 / avg, 300 / max);   /* the mean stays >= 30 */
    return h1Mesh * k;
}
