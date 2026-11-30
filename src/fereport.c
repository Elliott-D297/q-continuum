/* fereport.c -- see fereport.h */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fereport.h"
#include "ccxfrd.h"

/* the volume by the divergence theorem over the boundary: sum of (centre . n) A / 3 */
static double volume_of(const FeMesh *m)
{
    double v = 0;
    for (int f = 0; f < m->nf; f++) {
        double n[3], A = femesh_face_area(m, f, n), c[3] = { 0, 0, 0 };
        int k = m->fk[f] == 3 || m->fk[f] == 6 ? 3 : 4;               /* the corners */
        for (int j = 0; j < k; j++) for (int d = 0; d < 3; d++) c[d] += m->x[3 * m->fn[8 * f + j] + d] / k;
        v += (c[0] * n[0] + c[1] * n[1] + c[2] * n[2]) * A / 3;
    }
    return fabs(v);
}

/* where a node is, in words: the face group of a boundary face it is on, else inside */
static void where_of(const FeMesh *m, int node, char *o, size_t cap)
{
    for (int f = 0; f < m->nf; f++) for (int j = 0; j < m->fk[f] && j < 8; j++)
        if (m->fn[8 * f + j] == node) { snprintf(o, cap, "on %s", m->fg[f] >= 0 && m->fg[f] < m->ng ? m->gname[m->fg[f]] : "the surface"); return; }
    snprintf(o, cap, "inside the part");
}

static void item_name(const char *kind, int i, char faces[][64], int nf, char *o, size_t cap)
{
    int n = snprintf(o, cap, "%s %d (%s", kind, i + 1, nf ? "" : "no faces");
    for (int j = 0; j < nf && n < (int)cap - 20; j++) n += snprintf(o + n, cap - (size_t)n, "%s%s", j ? ", " : "", faces[j]);
    if (n < (int)cap - 2) snprintf(o + n, cap - (size_t)n, ")");
}

/* the last block of "total <what> ... for set NAME and time" in study.dat: its first nv numbers */
static bool dat_total(const char *dat, const char *what, const char *set, double *v, int nv)
{
    char head[96]; snprintf(head, sizeof head, " for set %s and time", set);
    bool any = false;
    for (const char *q = dat ? strstr(dat, head) : NULL; q; q = strstr(q + 1, head)) {
        const char *ls = q; while (ls > dat && ls[-1] != '\n') ls--;
        if (!strstr(ls, what) || strstr(ls, what) > q) continue;
        const char *nl = strchr(q, '\n'); if (!nl) break;
        double t[3] = { 0, 0, 0 };
        if (sscanf(nl + 1, "%lf %lf %lf", &t[0], &t[1], &t[2]) >= nv) { for (int k = 0; k < nv; k++) v[k] = t[k]; any = true; }
    }
    return any;
}

bool fe_report_make(const char *proj, const FeStudy *s, const FeMesh *m, FeReport *r)
{
    memset(r, 0, sizeof *r);
    r->analysis = s->analysis;
    FeMatProps mp; fe_study_props(s, &mp);
    r->volume = volume_of(m); r->mass = r->volume * 1e-9 * mp.rho;
    r->yield = mp.yield / 1e6;
    char fp[PL_PATH], dp[PL_PATH]; pl_join(fp, sizeof fp, proj, "study.frd"); pl_join(dp, sizeof dp, proj, "study.dat");
    CcxFrdIndex x;
    if (!ccx_frd_index(fp, &x)) return false;
    int mapN = 0; for (int i = 0; i < m->n; i++) if (m->id[i] + 1 > mapN) mapN = m->id[i] + 1;
    int *map = malloc(sizeof(int) * (size_t)(mapN + 1));
    if (!map) { ccx_frd_index_free(&x); return false; }
    for (int i = 0; i < mapN; i++) map[i] = -1;
    for (int i = 0; i < m->n; i++) if (m->id[i] >= 0) map[m->id[i]] = i;
    r->ok = true;
    /* the frame the answer is in: the last static or time frame (a buckling study's first: its load); modes listed apart */
    int last = -1;
    for (int i = 0; i < x.nFrames; i++) {
        const CcxFrame *f = &x.f[i];
        if (f->type == 2) { if (r->nModes < FR_MAXMODES && f->num == r->nModes + 1) r->hz[r->nModes++] = f->value; continue; }
        if (f->type == 4) { if (f->value != 0 && r->nBuck < 16) r->bf[r->nBuck++] = f->value; else if (f->value == 0) last = i; continue; }
        if (s->analysis == AN_BUCKLE) continue;
        last = i;
    }
    if (last >= 0 && s->analysis != AN_DYNAMIC && s->analysis != AN_HARMONIC) {
        const CcxFrame *f = &x.f[last];
        r->finalValue = f->value;
        float *u = ccx_frame_field(fp, f, FF_DISP, map, mapN, m->n, 0);
        if (u) {
            int at = -1;
            for (int i = 0; i < m->n; i++) { double a = sqrt((double)u[3 * i] * u[3 * i] + (double)u[3 * i + 1] * u[3 * i + 1] + (double)u[3 * i + 2] * u[3 * i + 2]); if (!isnan(a) && a > r->uMax) { r->uMax = a; at = i; } }
            if (at >= 0) { r->hasU = true; memcpy(r->uAt, &m->x[3 * at], sizeof r->uAt); where_of(m, at, r->uWhere, sizeof r->uWhere); }
            free(u);
        }
        float *vm = ccx_frame_field(fp, f, FF_VM, map, mapN, m->n, 0);
        if (vm) {
            int at = -1;
            for (int i = 0; i < m->n; i++) if (!isnan(vm[i]) && vm[i] > r->vmMax) { r->vmMax = vm[i]; at = i; }
            if (at >= 0) { r->hasS = true; memcpy(r->vmAt, &m->x[3 * at], sizeof r->vmAt); where_of(m, at, r->vmWhere, sizeof r->vmWhere); }
            r->sfMin = r->yield > 0 && r->vmMax > 0 ? r->yield / r->vmMax : 0;
            free(vm);
        }
        float *T = ccx_frame_field(fp, f, FF_TEMP, map, mapN, m->n, 0);
        if (T) {
            r->tMin = 1e300; r->tMax = -1e300;
            for (int i = 0; i < m->n; i++) if (!isnan(T[i])) { r->tMin = fmin(r->tMin, T[i]); r->tMax = fmax(r->tMax, T[i]); r->hasT = true; }
            free(T);
        }
    }
    /* a dynamic run's peak over time; a harmonic run's over the frequencies */
    if (s->analysis == AN_DYNAMIC || s->analysis == AN_HARMONIC) {
        for (int i = 0; i < x.nFrames; i++) {
            const CcxFrame *f = &x.f[i];
            if (f->type != 1) continue;
            float *u = ccx_frame_field(fp, f, FF_DISP, map, mapN, m->n, 0);
            if (!u) continue;
            for (int j = 0; j < m->n; j++) {
                double a = sqrt((double)u[3 * j] * u[3 * j] + (double)u[3 * j + 1] * u[3 * j + 1] + (double)u[3 * j + 2] * u[3 * j + 2]);
                if (!isnan(a) && a > r->peakU) { r->peakU = a; r->peakAt = f->value; r->hasPeak = true; memcpy(r->uAt, &m->x[3 * j], sizeof r->uAt); where_of(m, j, r->uWhere, sizeof r->uWhere); }
            }
            free(u);
        }
    }
    ccx_frd_index_free(&x);
    free(map);
    /* study.dat: the reactions per support, the heat through each held temperature, the modes' effective mass */
    char *dat = pl_read_file(dp, NULL);
    bool mech = fe_an_mechanical(s->analysis) && !fe_an_eigen(s->analysis);
    for (int i = 0; mech && i < s->nFix && r->nSup < FE_MAXITEM; i++) {
        char set[16]; snprintf(set, sizeof set, "FIX%d", i + 1);
        item_name(FE_FX_NAME[s->fix[i].kind], i, (char (*)[64])s->fix[i].face, s->fix[i].nf, r->sup[r->nSup].name, sizeof r->sup[0].name);
        r->sup[r->nSup].have = dat_total(dat, "total force", set, r->sup[r->nSup].f, 3);
        r->nSup++;
    }
    for (int i = 0; fe_an_thermal(s->analysis) && i < s->nTh && r->nHeat < FE_MAXITEM; i++) {
        if (s->th[i].kind != TH_TEMP) continue;
        char set[16]; snprintf(set, sizeof set, "TH%d", i + 1);
        double q = 0;
        if (!dat_total(dat, "total heat", set, &q, 1)) continue;
        item_name("Held temperature", i, (char (*)[64])s->th[i].face, s->th[i].nf, r->heat[r->nHeat].name, sizeof r->heat[0].name);
        r->heat[r->nHeat++].w = q / 1000;                                   /* mW -> W */
    }
    const char *em = dat ? strstr(dat, "E F F E C T I V E   M O D A L   M A S S") : NULL;
    const char *tm = dat ? strstr(dat, "T O T A L   E F F E C T I V E   M A S S") : NULL;
    if (em && tm) {
        double tot[3] = { 0, 0, 0 };
        const char *q = strchr(tm, '\n');
        for (int ln = 0; q && ln < 6; ln++) { q++; if (sscanf(q, "%lf %lf %lf", &tot[0], &tot[1], &tot[2]) == 3) break; q = strchr(q, '\n'); }
        for (const char *l = strchr(em, '\n'); l && l < tm; l = strchr(l + 1, '\n')) {
            int mode; double v[3];
            if (sscanf(l + 1, "%d %lf %lf %lf", &mode, &v[0], &v[1], &v[2]) == 4 && mode >= 1 && mode <= r->nModes)
                for (int k = 0; k < 3; k++) r->mfrac[mode - 1][k] = tot[k] > 0 ? v[k] / tot[k] : 0;
        }
    }
    free(dat);
    if (mech) {
        FeSummary sm; fe_study_summary(s, m, &sm);
        bool body = false; for (int i = 0; i < s->nLoad; i++) if (s->load[i].kind == LD_GRAVITY || s->load[i].kind == LD_ROTATION) body = true;
        for (int i = 0; i < s->nFix; i++) if (s->fix[i].kind == FX_DISP) body = true;      /* a moved support: no load to balance */
        if (!body) { memcpy(r->load, sm.force, sizeof r->load); r->loadKnown = true; }
    }
    return true;
}

void fe_report_markdown(const FeReport *r, const FeStudy *s, Str *o)
{
    str_catf(o, "## %s\n\n", FE_AN_NAME[s->analysis]);
    str_catf(o, "- Part: %s, %.4g mm³, %.4g kg (%s)\n", s->part, r->volume, r->mass, s->material);
    if (r->hasU && !r->hasPeak) str_catf(o, "- Largest displacement: %.4g mm %s, at (%.4g, %.4g, %.4g) mm\n", r->uMax, r->uWhere, r->uAt[0], r->uAt[1], r->uAt[2]);
    if (r->hasS) str_catf(o, "- Largest von Mises stress: %.4g MPa %s, at (%.4g, %.4g, %.4g) mm\n", r->vmMax, r->vmWhere, r->vmAt[0], r->vmAt[1], r->vmAt[2]);
    if (r->hasS && r->sfMin > 0) str_catf(o, "- Least safety factor against yielding (%.4g MPa): %.3g\n", r->yield, r->sfMin);
    if (r->hasT) str_catf(o, "- Temperature: %.4g to %.4g K\n", r->tMin, r->tMax);
    if (r->hasPeak) str_catf(o, "- Peak displacement: %.4g mm %s, at %s %.4g %s\n", r->peakU, r->uWhere, s->analysis == AN_HARMONIC ? "" : "t =",
                             r->peakAt, s->analysis == AN_HARMONIC ? "Hz" : "s");
    if (r->nSup) {
        str_cat(o, "\n### Reactions at the supports\n\n| Support | Fx (N) | Fy (N) | Fz (N) |\n|---|---|---|---|\n");
        double sum[3] = { 0, 0, 0 };
        for (int i = 0; i < r->nSup; i++) {
            if (!r->sup[i].have) { str_catf(o, "| %s | - | - | - |\n", r->sup[i].name); continue; }
            str_catf(o, "| %s | %.4g | %.4g | %.4g |\n", r->sup[i].name, r->sup[i].f[0], r->sup[i].f[1], r->sup[i].f[2]);
            for (int k = 0; k < 3; k++) sum[k] += r->sup[i].f[k];
        }
        str_catf(o, "| All | %.4g | %.4g | %.4g |\n", sum[0], sum[1], sum[2]);
        if (r->loadKnown) str_catf(o, "\nThe loads total (%.4g, %.4g, %.4g) N.\n", r->load[0], r->load[1], r->load[2]);
    }
    if (r->nHeat) {
        str_cat(o, "\n### Heat through the held faces\n\n| Face | Heat in (W) |\n|---|---|\n");
        for (int i = 0; i < r->nHeat; i++) str_catf(o, "| %s | %.4g |\n", r->heat[i].name, r->heat[i].w);
    }
    if (r->nModes) {
        str_cat(o, "\n### Natural frequencies\n\n| Mode | Frequency (Hz) | Mass moving x | y | z |\n|---|---|---|---|---|\n");
        for (int i = 0; i < r->nModes; i++) str_catf(o, "| %d | %.5g | %.1f %% | %.1f %% | %.1f %% |\n", i + 1, r->hz[i], 100 * r->mfrac[i][0], 100 * r->mfrac[i][1], 100 * r->mfrac[i][2]);
    }
    if (r->nBuck) {
        str_cat(o, "\n### Buckling\n\n| Shape | Load factor |\n|---|---|\n");
        for (int i = 0; i < r->nBuck; i++) str_catf(o, "| %d | %.5g |\n", i + 1, r->bf[i]);
        str_cat(o, "\nThe part buckles at the load factor times the loads applied.\n");
    }
    str_cat(o, "\n");
}
