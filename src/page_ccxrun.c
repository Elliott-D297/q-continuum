/* page_ccxrun.c -- a CalculiX run on the Run page (improvement plan B5): the part study's run controls (increments, large
 * deflection, the solver, how often results are written), the convergence chart read from CalculiX's own files while it runs
 * (<job>.cvg: each Newton iteration's residual and correction against the criteria; <job>.sta: each increment's size, cutbacks
 * marked), the cutback watch, and the fixes offered when a run stops on one of CalculiX's convergence errors. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "glossary.h"
#include <time.h>
#include "app.h"
#include "ccxmodel.h"
#include "fea_int.h"
#include "festudy.h"
#include "fereport.h"
#include "fesweep.h"
#include "fehand.h"
#include "report.h"
#include "gci.h"
#include "teach.h"
#include <unistd.h>
#include <strings.h>
#include "pl_util.h"

#define LW 132.0f

/* ============================================================================ the run controls */
static bool num(const char *id, float x, float y, float w, double *v, const char *unit, double lo, double hi)
{
    static char ed[32][32]; static UiId owner[32];
    UiId uid = ui_id(id);
    int slot = (int)(uid % 32);
    if (owner[slot] != uid || !ui_input_focused(uid)) { pl_fmt_ui(ed[slot], sizeof ed[slot], "%.6g", *v); owner[slot] = uid; }
    float uw = unit && *unit ? ui_text_w(F_REG, 12.5f, unit) + 10 : 0;
    bool ch = false;
    if (ui_input(uid, (Rectangle){ x, y, w - uw, 32 }, ed[slot], sizeof ed[slot], NULL, INPUT_NUMERIC | INPUT_MONO)) {
        char *e; double d = strtod(ed[slot], &e);
        if (e != ed[slot] && d >= lo && d <= hi) { *v = d; ch = true; }
        else ui_toast(TOAST_ERR, "Give a number from %g to %g", lo, hi);
    }
    if (uw > 0) ui_text(F_REG, 12.5f, unit, x + w - uw + 8, y + 8, TH.text3);
    return ch;
}
static void label(const char *t, float x, float y) { ui_text_clip(F_MED, 13, t, x, y + 8, LW - 8, TH.text2); }
static float note(const char *t, float x, float y, float w) { return ui_text_wrap(F_REG, 12, t, (Rectangle){ x, y, w, 120 }, 17, TH.text3, true) + 8; }
static float sub_head(const char *t, float x, float y) { ui_text(F_SEMI, 13, ui_cap(t), x, y, TH.text2); return 24; }

static bool steady_heat(const FeStudy *s) { return (s->analysis == AN_HEAT || s->analysis == AN_THERMSTRESS) && !s->transient; }

/* the first increment: the study's inc, except a steady heat step, whose first is its largest (fractions of the load) */
static void set_first(FeStudy *s, double v) { if (steady_heat(s)) s->run.incMax = v; else s->inc = v; }

static const char *solver_now(const FeStudy *s)          /* what CalculiX will use, in words */
{
    const char *k = fe_solver_keyword(s);
    if (!k[0]) return ccx_solver_linked("PARDISO") ? "PARDISO (CalculiX's choice)" : "SPOOLES (CalculiX's choice)";
    for (int i = 1; i < SOL__N; i++) if (s->run.solver == i) return FE_SOL_NAME[i];
    return k;
}

static void summary(const FeStudy *s, char *o, size_t cap)
{
    FeIncs ic; fe_study_incs(s, &ic);
    const FeRunCtl *r = &s->run;
    const char *u = ic.time ? " s" : "";
    char ev[48] = ""; if (r->outEvery > 1) pl_fmt_ui(ev, sizeof ev, "; results every %d increments", r->outEvery);
    switch (s->analysis) {
    case AN_STATIC: pl_fmt_ui(o, cap, "One solve of K u = F: no increments. Solver: %s.", solver_now(s)); break;
    case AN_FREQUENCY: case AN_BUCKLE: pl_fmt_ui(o, cap, "%d %s by the eigensolver (one solve). Solver: %s.", s->analysis == AN_BUCKLE ? (s->modes < 10 ? s->modes : 5) : s->modes,
                                                 s->analysis == AN_BUCKLE ? "buckling shapes" : "modes", solver_now(s)); break;
    case AN_HARMONIC: pl_fmt_ui(o, cap, "%d modes, then the response at %d points between each from %g to %g Hz. Solver: %s.", s->modes, s->nPts, s->fLo, s->fHi, solver_now(s)); break;
    case AN_DYNAMIC: {
        int ev2 = r->outEvery > 0 ? r->outEvery : (int)ceil(ic.period / ic.first / 200); if (ev2 < 1) ev2 = 1;
        pl_fmt_ui(o, cap, "Time steps of %.3g s over %.3g s (%.0f steps), results every %d. Solver: %s.", ic.first, ic.period, ceil(ic.period / ic.first - 1e-9), ev2, solver_now(s));
        break;
    }
    default:
        if (r->fixed) pl_fmt_ui(o, cap, "Fixed increments of %.3g%s (%.0f), never cut back%s%s. Solver: %s%s.", ic.first, ic.time ? u : " of the load",
                                ceil(ic.period / ic.first - 1e-9), s->analysis == AN_NONLINEAR ? (r->smallDefl ? "; small deflection" : "; large deflection followed") : "", "",
                                solver_now(s), ev);
        else pl_fmt_ui(o, cap, "Increments from %.3g%s, between %.3g and %.3g, at most %d%s. Solver: %s%s.", ic.first, ic.time ? u : " of the load", ic.min, ic.max,
                       ic.maxInc, s->analysis == AN_NONLINEAR ? (r->smallDefl ? "; small deflection" : "; large deflection followed") : "", solver_now(s), ev);
    }
}

float fea_runctl_panel(const char *proj, float x, float y, float w, bool locked)
{
    FeStudy *s = fea_study(proj);
    if (!s) return 0;
    FeRunCtl *rc = &s->run;
    const int an = s->analysis;
    float y0 = y;
    static bool open;
    ui_divider(x, y, w); y += 20;
    ui_text(F_MED, 13.5f, "Run controls", x, y, TH.text);
    ui_text(F_REG, 12.5f, "Change", x + w - 104, y + 1, TH.text3);
    ui_switch(ui_id("fea-rc"), x + w - 44, y - 4, &open);
    ui_register(ui_id("fea-rc"), (Rectangle){ x + w - 44, y - 4, 44, 26 }, "Change run controls");
    y += 28;
    char t[600]; summary(s, t, sizeof t);
    y += ui_text_wrap(F_REG, 12.5f, t, (Rectangle){ x, y, w, 120 }, 18, TH.text3, true) + 8;
    if (!open) return y - y0;
    FeIncs ic; fe_study_incs(s, &ic);
    bool ch = false;
    float fx = x + LW, fw = w - LW;
    ui_disable(locked);
    if (fe_an_incremental(s)) {                                   /* ---- increments */
        y += sub_head("Increments", x, y);
        static const char *MODE[2] = { "Automatic", "Fixed" };
        int m = rc->fixed;
        if (ui_segmented(ui_id("fea-rc-mode"), (Rectangle){ x, y, w, 32 }, MODE, 2, &m)) { rc->fixed = m; ch = true; }
        y += 40;
        const char *unit = ic.time ? "s" : "of load";
        double first = ic.first;
        label(steady_heat(s) ? "Steps of" : rc->fixed ? "Each" : "First", x, y);
        if (num("fea-rc-first", fx, y, fw, &first, unit, 1e-12, ic.period)) { set_first(s, first); ch = true; }
        y += 38;
        if (!rc->fixed) {
            double mn = ic.min, mx = ic.max;
            label("Smallest", x, y);
            if (num("fea-rc-min", fx, y, fw, &mn, unit, 1e-15, ic.period)) { rc->incMin = mn; ch = true; }
            y += 38;
            if (!steady_heat(s)) {
                label("Largest", x, y);
                if (num("fea-rc-max", fx, y, fw, &mx, unit, 1e-12, ic.period)) { rc->incMax = mx; ch = true; }
                y += 38;
            }
        }
        double mi = ic.maxInc;
        label("At most", x, y);
        if (num("fea-rc-maxinc", fx, y, fw, &mi, "increments", 1, 1e7)) { rc->maxInc = (int)mi; ch = true; }
        y += 38;
        y += note(rc->fixed ? "Fixed (DIRECT): every increment the same size and none cut back, so a run that doesn't converge in one stops. "
                              "For a time history you want at even steps."
                            : ic.time ? "CalculiX grows an increment that converges easily and halves one that doesn't (a cutback). The step's "
                                        "length is the time asked on Setup; the smallest stops a run that keeps failing."
                                      : "The load goes on as a fraction of the whole, from 0 to 1. CalculiX grows an [[newton-iteration|increment]] that converges easily "
                                        "and halves one that doesn't (a cutback); below the smallest it stops.", x, y, w);
    }
    if (an == AN_DYNAMIC) {                                       /* ---- the time step of a modal dynamic step */
        y += sub_head("Time step", x, y);
        double dt = ic.first;
        label("Each", x, y);
        if (num("fea-rc-dt", fx, y, fw, &dt, "s", 1e-12, ic.period)) { s->inc = dt; ch = true; }
        y += 38;
        y += note("Modal dynamics adds the modes' responses step by step and never cuts back. A tenth of the highest mode's period "
                  "follows it well; longer steps smear the fast modes out.", x, y, w);
    }
    if (an == AN_NONLINEAR) {                                     /* ---- NLGEOM */
        bool lg = !rc->smallDefl;
        if (ui_switch(ui_id("fea-rc-nlgeom"), x, y, &lg)) { rc->smallDefl = !lg; ch = true; }
        ui_register(ui_id("fea-rc-nlgeom"), (Rectangle){ x, y, 44, 26 }, "Large deflection");
        ui_text(F_MED, 13.5f, "Large deflection (NLGEOM)", x + 56, y + 4, TH.text);
        y += 34;
        y += note(lg ? "The stiffness follows the shape as it changes ([[nlgeom|large deflection]]): a thin part that bends a long way, a cable or a membrane taking load as "
                       "it stretches. Slower, and right either way."
                     : "Off: the shape is taken as unchanged and only the material is nonlinear (yielding). Fine while deflections are "
                       "small next to the part; wrong for a part that swings or stiffens as it bends.", x, y, w);
    }
    /* ---- the solver: the ones this ccx has (PARDISO and PaStiX only when linked in), direct ones only for an eigensolve */
    y += sub_head("Solver", x, y);
    const char *items[SOL__N]; int map[SOL__N], n = 0, sel = 0;
    static const char *const LIB[SOL__N] = { NULL, "SPOOLES", "PARDISO", "PASTIX", "ITERATIVE SCALING", "ITERATIVE CHOLESKY" };
    for (int i = 0; i < SOL__N; i++) {
        if (i && !ccx_solver_linked(LIB[i])) continue;
        if (fe_an_eigen(an) && (i == SOL_ITSCALING || i == SOL_ITCHOLESKY)) continue;
        if (i == rc->solver) sel = n;
        map[n] = i; items[n++] = FE_SOL_NAME[i];
    }
    if (ui_select(ui_id("fea-rc-solver"), (Rectangle){ x, y, w, 34 }, items, n, &sel) && map[sel] != rc->solver) { rc->solver = map[sel]; ch = true; }
    y += 42;
    {
        const char *k = fe_solver_keyword(s), *d;
        if (!strcmp(k, "ITERATIVE SCALING") || !strcmp(k, "ITERATIVE CHOLESKY"))
            d = "Iterative (conjugate gradients): little memory, so it fits a big part a direct solver can't. Slow, or no answer, for a "
                "slender or badly held part, and the eigensolvers can't use it.";
        else if (!strcmp(k, "PARDISO") || !strcmp(k, "PASTIX")) d = "Direct and fast on many threads (Intel MKL's PARDISO, or PaStiX).";
        else d = ccx_solver_linked("PARDISO") || ccx_solver_linked("PASTIX") ? "SPOOLES: direct and exact, the one every CalculiX has; it gains little past 4 threads."
                 : "SPOOLES: direct and exact, and the only direct solver this ccx was built with (no PARDISO or PaStiX). It gains little past "
                   "4 threads.";
        y += note(d, x, y, w);
        y += note("The threads speed up building the stiffness and the stresses; SPOOLES itself runs on one, because this ccx's threaded "
                  "SPOOLES now and then returns a wrong answer (2 static runs in 40 here, and spurious modes before). Set "
                  "CCX_NPROC_EQUATION_SOLVER to risk it.", x, y, w);
    }
    if (fe_an_incremental(s) || an == AN_DYNAMIC) {               /* ---- results written */
        y += sub_head("Results", x, y);
        double ev = rc->outEvery > 0 ? rc->outEvery : an == AN_DYNAMIC ? 0 : 1;
        label("Every", x, y);
        if (num("fea-rc-every", fx, y, fw, &ev, an == AN_DYNAMIC && !rc->outEvery ? "(auto) inc." : "increments", 0, 1e6)) { rc->outEvery = (int)ev; ch = true; }
        y += 38;
        y += note(an == AN_DYNAMIC ? "0 writes about 200 frames over the time span. The reactions and heat at each support go into study.dat."
                                   : "Fewer frames make a smaller study.frd for a long run. The reactions at each support (and the heat through each "
                                     "held temperature) go into study.dat every time.", x, y, w);
    }
    bool deflt = !rc->fixed && rc->incMin <= 0 && rc->incMax <= 0 && rc->maxInc <= 0 && !rc->smallDefl && !rc->solver && rc->outEvery <= 0;
    ui_disable(locked || deflt);
    if (ui_button(ui_id("fea-rc-reset"), (Rectangle){ x, y, w, 32 }, ICON_ROTATE_CCW, "Back to the defaults", BTN_GHOST)) {
        int th = rc->threads; memset(rc, 0, sizeof *rc); rc->threads = th; ch = true;
    }
    y += 42;
    ui_disable(false);
    if (ui_button(ui_id("fea-export-run"), (Rectangle){ x, y, w, 32 }, ICON_SAVE, "Export run.sh", BTN_GHOST)) {
        char err[300];
        if (fea_export_runsh(proj, err, sizeof err)) ui_toast(TOAST_OK, "Wrote run.sh: the study from a terminal (q-continuum fea, else ccx)"); else ui_toast(TOAST_ERR, "%s", err);
    }
    y += 42;
    if (ch) fea_study_changed();
    return y - y0;
}

/* ============================================================================ the convergence files, read as they change */
/* keyed by size as well as mtime: mtimes are whole seconds, and the last rows can land in the second of the last read */
static long long file_sig(const char *p) { struct stat st; return stat(p, &st) ? 0 : (long long)st.st_mtime * 1000003LL + (long long)st.st_size; }
static struct { char key[PL_PATH]; long long m1, m2; double at, checked; CcxConv c; bool ok, live; } CV;
static const CcxConv *conv_get(const char *dir, const char *job, bool live)
{
    char key[PL_PATH]; pl_join(key, sizeof key, dir, job);
    double now = GetTime();
    if (!strcmp(CV.key, key) && live == CV.live && now - CV.checked < (live ? 0.5 : 1.5)) return CV.ok ? &CV.c : NULL;   /* a run that just ended: at once */
    CV.checked = now; CV.live = live;
    char f[300], p1[PL_PATH], p2[PL_PATH];
    snprintf(f, sizeof f, "%s.cvg", job); pl_join(p1, sizeof p1, dir, f);
    snprintf(f, sizeof f, "%s.sta", job); pl_join(p2, sizeof p2, dir, f);
    long long m1 = file_sig(p1), m2 = file_sig(p2);
    if (strcmp(CV.key, key) || m1 != CV.m1 || m2 != CV.m2) {
        pl_strlcpy(CV.key, key, sizeof CV.key); CV.m1 = m1; CV.m2 = m2; CV.at = now;
        CV.ok = (m1 || m2) && ccx_conv_load(dir, job, &CV.c) && (CV.c.n || CV.c.nInc);
    }
    return CV.ok ? &CV.c : NULL;
}

/* ============================================================================ the chart */
static float ylog(float v, int d0, int d1, Rectangle p)
{
    float lv = log10f(v > 0 ? v : 1e-30f);
    lv = fminf(fmaxf(lv, (float)d0), (float)d1);
    return p.y + p.height - (lv - d0) / (float)(d1 - d0) * p.height;
}
static void dashed(float x0, float x1, float y, Color c)
{
    for (float x = x0; x < x1; x += 9) DrawRectangleRec((Rectangle){ x, y, fminf(5, x1 - x), 1.5f }, c);
}
static void decades(Rectangle p, int d0, int d1, const char *unit)
{
    float perDec = p.height / (float)(d1 - d0);
    int every = (int)ceilf(18.f / fmaxf(perDec, 1.f)); if (every < 1) every = 1;
    for (int d = d0; d <= d1; d++) {
        float py = p.y + p.height - (float)(d - d0) / (d1 - d0) * p.height;
        bool lab = (d1 - d) % every == 0;
        DrawRectangleRec((Rectangle){ p.x, py, p.width, 1 }, lab ? TH.grid : ui_alpha(TH.grid, 0.45f));
        if (!lab) continue;
        char t[24];
        if (d >= -2 && d <= 3) snprintf(t, sizeof t, "%g%s", pow(10, d), unit); else snprintf(t, sizeof t, "1e%d%s", d, unit);
        ui_text(F_MONO, 11, t, p.x - 8 - ui_text_w(F_MONO, 11, t), py - 7, TH.text3);
    }
}
static void range_of(const float *const *v, int nv, int n, int *d0, int *d1, int lo, int hi)
{
    float mn = 1e30f, mx = 0;
    for (int s = 0; s < nv; s++) for (int i = 0; i < n; i++) if (v[s][i] > 0) { mn = fminf(mn, v[s][i]); mx = fmaxf(mx, v[s][i]); }
    if (mx <= 0) { *d0 = lo; *d1 = hi; return; }
    *d0 = (int)floorf(log10f(mn)); *d1 = (int)ceilf(log10f(mx));
    if (*d0 > lo) *d0 = lo;
    if (*d1 < hi) *d1 = hi;
    if (*d0 < *d1 - 12) *d0 = *d1 - 12;
    if (*d1 <= *d0) *d1 = *d0 + 1;
}
static void hover_box(float mx, Rectangle p, const char *const *lines, const Color *dots, int n)
{
    float tw = 0; for (int i = 0; i < n; i++) tw = fmaxf(tw, ui_text_w(F_MONO, 12, lines[i]));
    float bw = tw + 36, bh = 14 + n * 18;
    float bx = mx + 14 + bw > p.x + p.width ? mx - 14 - bw : mx + 14;
    Rectangle box = { bx, p.y + 8, bw, bh };
    ui_rect(box, 8, ui_alpha(TH.raised, 0.97f));
    ui_rect_lines(box, 8, 1, TH.line);
    for (int i = 0; i < n; i++) {
        if (dots[i].a) DrawCircleV((Vector2){ box.x + 14, box.y + 16 + i * 18 }, 3.5f, dots[i]);
        ui_text(F_MONO, 12, lines[i], box.x + 24, box.y + 9 + i * 18, i ? TH.text2 : TH.text);
    }
}

/* each Newton iteration's residual and correction (in % as CalculiX writes them) with its acceptance lines */
static void conv_plot(Rectangle r, const CcxConv *c, float top, float right)   /* right: the legend wraps before it */
{
    if (!c->n) { ui_text_center(F_REG, 13, "No iterations yet: the first increment is being set up.", (Rectangle){ r.x, r.y + r.height / 2 - 10, r.width, 20 }, TH.text3); return; }
    const float *v[2]; const char *nm[2]; float lim[2] = { CCX_CONV_RES, CCX_CONV_COR };
    bool heat = c->flux && !c->force;
    v[0] = heat ? c->resQ : c->resF; v[1] = heat ? c->corT : c->corU;
    nm[0] = heat ? "residual flux" : "residual force"; nm[1] = heat ? "temperature correction" : "displacement correction";
    Color col[2] = { TH.series[0], TH.series[1] };
    /* legend: each series with its last value and the line it must get under */
    float lx = r.x + 16, ly = top;
    for (int s = 0; s < 2; s++) {
        char lab[96]; pl_fmt_ui(lab, sizeof lab, "%s  %.2g %%  (under %g %%)", nm[s], v[s][c->n - 1], lim[s]);
        float lw = ui_text_w(F_MED, 12, lab) + 26;
        if (lx + lw > right) { lx = r.x + 16; ly += 24; }
        DrawCircleV((Vector2){ lx + 6, ly + 9 }, 4, col[s]);
        ui_text(F_MED, 12, lab, lx + 16, ly + 2, TH.text2);
        lx += lw;
    }
    ly += 28;
    Rectangle p = { r.x + 58, ly + 4, r.width - 58 - 18, r.y + r.height - ly - 4 - 30 };
    if (p.height < 40) return;
    int d0, d1; range_of(v, 2, c->n, &d0, &d1, -1, 1);
    decades(p, d0, d1, "%");
    float xs = c->n > 1 ? p.width / (float)(c->n - 1) : 0;
    #define XI(i) (c->n > 1 ? p.x + (float)(i) * xs : p.x + p.width / 2)
    /* increments as bands, cutbacks as red lines */
    ui_clip_push(ui_inset(p, -2, -2));
    for (int i = 0, b = 0; i < c->n; ) {
        int j = i; while (j + 1 < c->n && c->inc[j + 1] == c->inc[i]) j++;
        if (b++ % 2) DrawRectangleRec((Rectangle){ XI(i) - xs / 2, p.y, XI(j) - XI(i) + xs, p.height }, ui_alpha(TH.text3, 0.07f));
        i = j + 1;
    }
    for (int i = 1; i < c->n; i++)
        if (c->inc[i] == c->inc[i - 1] && c->att[i] > c->att[i - 1]) DrawRectangleRec((Rectangle){ XI(i) - xs / 2, p.y, 1.5f, p.height }, ui_alpha(TH.err, 0.7f));
    for (int s = 0; s < 2; s++) dashed(p.x, p.x + p.width, ylog(lim[s], d0, d1, p), ui_alpha(col[s], 0.75f));
    for (int s = 0; s < 2; s++) {
        Vector2 prev = { 0 }; bool have = false;
        for (int i = 0; i < c->n; i++) {
            bool restart = i && (c->inc[i] != c->inc[i - 1] || c->att[i] != c->att[i - 1]);   /* each attempt its own descent */
            /* a residual of exactly 0 (forces balanced to the last digit) sits on the floor */
            Vector2 pt = { XI(i), v[s][i] > 0 ? ylog(v[s][i], d0, d1, p) : p.y + p.height };
            if (have && !restart) DrawLineEx(prev, pt, 1.7f, col[s]);
            if (c->n < 400) DrawCircleV(pt, 2.5f, col[s]);
            prev = pt; have = true;
        }
    }
    ui_clip_pop();
    /* x: iterations, labelled by increment */
    int lastInc = c->inc[c->n - 1];
    char xl[96]; pl_fmt_ui(xl, sizeof xl, "%d Newton iterations over %d increment%s (bands); red: a cutback", c->n, lastInc, lastInc == 1 ? "" : "s");
    ui_text_clip(F_REG, 11.5f, xl, p.x, p.y + p.height + 8, p.width, TH.text3);
    Vector2 mp = ui_mouse();
    if (ui_hovered(p)) {
        int i = c->n > 1 ? (int)lroundf((mp.x - p.x) / xs) : 0; if (i < 0) i = 0; if (i >= c->n) i = c->n - 1;
        int it = 1; for (int k = i - 1; k >= 0 && c->inc[k] == c->inc[i] && c->att[k] == c->att[i]; k--) it++;
        DrawRectangleRec((Rectangle){ XI(i), p.y, 1, p.height }, ui_alpha(TH.text3, 0.6f));
        char l0[80], l1[80], l2[80];
        pl_fmt_ui(l0, sizeof l0, "increment %d, attempt %d, iteration %d", c->inc[i], c->att[i], it);
        pl_fmt_ui(l1, sizeof l1, "%s %.3g %%", nm[0], v[0][i]);
        pl_fmt_ui(l2, sizeof l2, "%s %.3g %%", nm[1], v[1][i]);
        const char *L[3] = { l0, l1, l2 }; Color D[3] = { BLANK, col[0], col[1] };
        hover_box(mp.x, p, L, D, 3);
    }
    #undef XI
}

/* each converged increment's size against the time (or load fraction) it reached; red dots were cut back first */
static void inc_plot(Rectangle r, const CcxConv *c, float top, float right)
{
    if (!c->nInc) { ui_text_center(F_REG, 13, "No increment has converged yet.", (Rectangle){ r.x, r.y + r.height / 2 - 10, r.width, 20 }, TH.text3); return; }
    int cuts = 0, its = 0; for (int i = 0; i < c->nInc; i++) { cuts += c->incAtt[i] - 1; its += c->incIt[i]; }
    char lab[160]; pl_fmt_ui(lab, sizeof lab, "increment size  %.3g (last)   ·   %d increment%s, %d cutback%s, %.1f iterations each", c->dt[c->nInc - 1],
                             c->nInc, c->nInc == 1 ? "" : "s", cuts, cuts == 1 ? "" : "s", (double)its / c->nInc);
    DrawCircleV((Vector2){ r.x + 22, top + 9 }, 4, TH.series[2]);
    ui_text_clip(F_MED, 12, lab, r.x + 32, top + 2, right - r.x - 40, TH.text2);
    float ly = top + 28;
    Rectangle p = { r.x + 58, ly + 4, r.width - 58 - 18, r.y + r.height - ly - 4 - 30 };
    if (p.height < 40) return;
    const float *v[1] = { c->dt };
    int d0, d1; range_of(v, 1, c->nInc, &d0, &d1, 0, 0);
    if (d1 - d0 < 2) { d0--; d1++; }
    decades(p, d0, d1, "");
    float t1 = c->tot[c->nInc - 1] > 0 ? c->tot[c->nInc - 1] : 1;
    for (int k = 0; k <= 4; k++) {
        float px = p.x + p.width * k / 4.f;
        DrawRectangleRec((Rectangle){ px, p.y, 1, p.height }, ui_alpha(TH.grid, 0.6f));
        char t[24]; snprintf(t, sizeof t, "%.3g", t1 * k / 4.f);
        ui_text(F_REG, 11, t, px - ui_text_w(F_REG, 11, t) / 2, p.y + p.height + 6, TH.text3);
    }
    #define XT(i) (p.x + c->tot[i] / t1 * p.width)
    ui_clip_push(ui_inset(p, -4, -4));
    Vector2 prev = { 0 };
    for (int i = 0; i < c->nInc; i++) {
        Vector2 pt = { XT(i), ylog(c->dt[i], d0, d1, p) };
        if (i) DrawLineEx(prev, pt, 1.7f, TH.series[2]);
        prev = pt;
    }
    for (int i = 0; i < c->nInc; i++) DrawCircleV((Vector2){ XT(i), ylog(c->dt[i], d0, d1, p) }, c->incAtt[i] > 1 ? 4.f : 2.5f, c->incAtt[i] > 1 ? TH.err : TH.series[2]);
    ui_clip_pop();
    Vector2 mp = ui_mouse();
    if (ui_hovered(p)) {
        int best = 0; float bd = 1e30f;
        for (int i = 0; i < c->nInc; i++) { float d = fabsf(XT(i) - mp.x); if (d < bd) { bd = d; best = i; } }
        DrawRectangleRec((Rectangle){ XT(best), p.y, 1, p.height }, ui_alpha(TH.text3, 0.6f));
        char l0[80], l1[80], l2[80];
        pl_fmt_ui(l0, sizeof l0, "increment %d, reached %.4g", best + 1, c->tot[best]);
        pl_fmt_ui(l1, sizeof l1, "size %.4g", c->dt[best]);
        pl_fmt_ui(l2, sizeof l2, "%d iteration%s, %d attempt%s", c->incIt[best], c->incIt[best] == 1 ? "" : "s", c->incAtt[best], c->incAtt[best] == 1 ? "" : "s");
        const char *L[3] = { l0, l1, l2 }; Color D[3] = { BLANK, TH.series[2], c->incAtt[best] > 1 ? TH.err : BLANK };
        hover_box(mp.x, p, L, D, 3);
    }
    ui_text_clip(F_REG, 11.5f, "reached (time, or the fraction of the load)", p.x + p.width / 2 - 120, p.y + p.height + 20, 260, ui_alpha(TH.text3, 0.8f));
    #undef XT
}

bool ccx_conv_chart(Rectangle r, const char *dir, const char *job, bool live, LogMon *pm)
{
    const CcxConv *c = conv_get(dir, job, live);
    if (!c) return false;
    static int tab;
    static const char *TABS[3] = { "Convergence", "Increments", "Log" };
    float tw = fminf(330, r.width - 120);
    ui_segmented(ui_id("ccx-chart"), (Rectangle){ r.x, r.y, tw, 28 }, TABS, 3, &tab);
    Rectangle b = { r.x, r.y + 36, r.width, r.height - 36 };
    if (tab == 2) { run_chart(b, pm); return true; }
    ui_rect(b, 12, TH.chartBg);
    ui_rect_lines(b, 12, 1, TH.lineSoft);
    float ew = chart_max_button(b.x + b.width - 10, b.y + 10);
    if (tab == 0) conv_plot(b, c, b.y + 14, b.x + b.width - 22 - ew);
    else inc_plot(b, c, b.y + 14, b.x + b.width - 22 - ew);
    return true;
}

/* ============================================================================ the cutback watch and the fixes */
static float fix_buttons(const char *const *labels, int n, float x, float y, float w, int *clicked)
{
    float bx = x, by = y;
    *clicked = -1;
    for (int i = 0; i < n; i++) {
        float bw = ui_button_width(NULL, labels[i]);
        if (bx + bw > x + w) { bx = x; by += 38; }
        if (ui_button(ui_idn(ui_id("ccx-fix"), i), (Rectangle){ bx, by, bw, 30 }, NULL, labels[i], i == n - 1 ? BTN_PRIMARY : BTN_SECONDARY)) *clicked = i;
        bx += bw + 8;
    }
    return by + 38 - y;
}

float ccx_watch_panel(const char *dir, const char *job, float x, float y, float w, bool live, const char *fatalMsg, bool stopped)
{
    const CcxConv *c = conv_get(dir, job, live);
    FeStudy *s = fea_is_study(dir) ? fea_study(dir) : NULL;
    FeIncs ic = { 0 };
    bool inc = s && fe_an_incremental(s);
    if (inc) fe_study_incs(s, &ic);
    float y0 = y;
    char t[200], d[700];
    if (live) {
        CcxWatch wt; ccx_watch(c, inc && !s->run.fixed ? ic.min : 0, inc ? ic.period : 0, &wt);
        if (!wt.level) return 0;
        pl_strlcpy(t, wt.level == 2 ? "Cutback watch: near the smallest increment" : "Cutback watch", sizeof t);
        pl_fmt_ui(d, sizeof d, "%s.%s", wt.text, wt.level == 2 && s ? " Stopping now and starting with increments a tenth the size usually gets through." : "");
        float ch = callout_height(w, t, d);
        callout((Rectangle){ x, y, w, ch }, TOAST_WARN, ICON_TRIANGLE_ALERT, t, d);
        y += ch + 8;
        if (wt.level == 2 && s && inc) {
            const char *L[1] = { "Stop, and start smaller" }; int k;
            y += fix_buttons(L, 1, x, y, w, &k);
            if (k == 0) { job_stop(A.cj, GetTime()); set_first(s, ic.first / 10); fea_study_changed(); ui_toast(TOAST_INFO, "Stopped. The first increment is now %.3g: run again", ic.first / 10); }
        }
        return y - y0 + 4;
    }
    int kind = ccx_failure_kind(fatalMsg);
    if (kind >= CCXF_MININC && kind <= CCXF_ITERS) {
        double reached = c && c->nInc ? c->tot[c->nInc - 1] : 0;
        char at[120] = ""; if (inc) pl_fmt_ui(at, sizeof at, " It got to %.3g of %.3g%s.", reached, ic.period, ic.time ? " s" : " (the whole load is 1)");
        switch (kind) {
        case CCXF_MININC:
            pl_strlcpy(t, "It couldn't converge even at the smallest increment", sizeof t);
            pl_fmt_ui(d, sizeof d, "CalculiX kept halving an increment that wouldn't balance and went below the smallest allowed%s%s.%s Usually the load "
                      "is too much to take in one go, the material yields right through (the part collapses: no smaller step helps), or "
                      "something isn't held. Start smaller, or allow smaller increments.", inc ? " (" : "", inc ? TextFormat("%.3g)", ic.min) : "", at);
            break;
        case CCXF_CUTBACKS:
            pl_strlcpy(t, "Too many cutbacks in a row", sizeof t);
            pl_fmt_ui(d, sizeof d, "One increment was halved again and again without converging.%s Start with smaller increments, so each change is one Newton "
                      "iterations can follow; check that the part is held and the loads are what you meant.", at);
            break;
        case CCXF_MAXINC:
            pl_strlcpy(t, "It ran out of increments", sizeof t);
            pl_fmt_ui(d, sizeof d, "The run used all the increments allowed (%d) before the end of the step.%s Allow more, or let them grow larger.", inc ? ic.maxInc : 0, at);
            break;
        default:
            pl_strlcpy(t, "An increment needed too many iterations", sizeof t);
            pl_fmt_ui(d, sizeof d, "Newton iterations didn't settle within the limit for one increment, and with fixed increments it can't cut back.%s "
                      "Start smaller, or let CalculiX choose the increments.", at);
        }
        float ch = callout_height(w, t, d);
        callout((Rectangle){ x, y, w, ch }, TOAST_WARN, ICON_WRENCH, t, d);
        y += ch + 8;
        if (inc) {
            const char *L[4]; int act[4], n = 0;
            if (kind != CCXF_MAXINC) { L[n] = "Start smaller"; act[n++] = 0; }
            if (kind == CCXF_MININC && !s->run.fixed) { L[n] = "Allow smaller"; act[n++] = 1; }
            if (kind == CCXF_MAXINC) { L[n] = "Allow more increments"; act[n++] = 2; if (!s->run.fixed && ic.max < ic.period) { L[n] = "Larger increments"; act[n++] = 3; } }
            if (s->run.fixed) { L[n] = "Let CalculiX choose"; act[n++] = 4; }
            L[n] = "Run again"; act[n++] = 5;
            int k; y += fix_buttons(L, n, x, y, w, &k);
            if (k >= 0) {
                switch (act[k]) {
                case 0: set_first(s, ic.first / 10); ui_toast(TOAST_INFO, "First increment %.3g (was %.3g): run again", ic.first / 10, ic.first); break;
                case 1: s->run.incMin = ic.min / 100; ui_toast(TOAST_INFO, "Smallest increment %.3g (was %.3g): run again", ic.min / 100, ic.min); break;
                case 2: s->run.maxInc = ic.maxInc * 5; ui_toast(TOAST_INFO, "Up to %d increments (was %d): run again", ic.maxInc * 5, ic.maxInc); break;
                case 3: s->run.incMax = fmin(ic.period, ic.max * 4); ui_toast(TOAST_INFO, "Largest increment %.3g (was %.3g): run again", fmin(ic.period, ic.max * 4), ic.max); break;
                case 4: s->run.fixed = false; ui_toast(TOAST_INFO, "Increments automatic: run again"); break;
                default: A.runPending = true; break;
                }
                if (act[k] != 5) fea_study_changed();
            }
        }
        return y - y0 + 4;
    }
    if (stopped && c && c->nInc) {
        pl_fmt_ui(d, sizeof d, "Stopped by you after %d increment%s, at %.4g%s. What was written up to then is in %s.frd, so Results shows it.",
                  c->nInc, c->nInc == 1 ? "" : "s", c->tot[c->nInc - 1], inc ? (ic.time ? " s" : " of the load") : "", job);
        ui_icon(ICON_INFO, x + 8, y + 9, 14, TH.text3);
        y += ui_text_wrap(F_REG, 13, d, (Rectangle){ x + 24, y, w - 24, 80 }, 19, TH.text2, true) + 10;
    }
    return y - y0;
}

/* ============================================================================ the report (plan B6) */
static struct { char proj[PL_PATH]; long long sig; FeReport r; bool ok; } RP;
static const FeReport *report_get(const char *proj)
{
    char fp[PL_PATH], dp[PL_PATH]; pl_join(fp, sizeof fp, proj, "study.frd"); pl_join(dp, sizeof dp, proj, "study.dat");
    long long sg = file_sig(fp) * 31 + file_sig(dp);
    if (strcmp(RP.proj, proj) || sg != RP.sig) {
        pl_strlcpy(RP.proj, proj, sizeof RP.proj); RP.sig = sg;
        FeStudy *s = fea_study(proj);
        const FeMesh *m = fea_mesh();
        RP.ok = s && m && sg && fe_report_make(proj, s, m, &RP.r);
    }
    return RP.ok ? &RP.r : NULL;
}

static float rep_row(const char *icon, Color ic, const char *t, const char *d, float x, float y, float w)
{
    ui_icon(icon, x + 10, y + 13, 15, ic);
    ui_text_clip(F_MED, 14, t, x + 28, y + 3, w - 40, TH.text);
    if (!d || !d[0]) return 32;
    float h = ui_text_wrap(F_REG, 12.5f, d, (Rectangle){ x + 28, y + 24, w - 40, 60 }, 18, TH.text3, true);
    return 28 + h + 6;
}

float fea_report_panel(const char *proj, float x, float y, float w)
{
    const FeReport *r = report_get(proj);
    if (!r) return 0;
    FeStudy *s = fea_study(proj);
    float y0 = y;
    char t[300], d[600];
    float rbw = ui_button_width(ICON_FILE_TEXT, "Write a report");
    if (ui_button(ui_id("fea-report-go"), (Rectangle){ x + w - rbw, y, rbw, 32 }, ICON_FILE_TEXT, "Write a report", BTN_SECONDARY)) {
        char out[PL_PATH], err[300];
        if (fea_write_report(proj, out, sizeof out, err, sizeof err)) ui_toast(TOAST_OK, "Wrote %s", out); else ui_toast(TOAST_ERR, "%s", err);
    }
    ui_tooltip((Rectangle){ x + w - rbw, y, rbw, 32 }, "report/report.md: what the study found, the hand check, the studies' tables and charts, the Visualization pictures (report.html too with pandoc)");
    y += section_head(x, y, w - rbw - 12, "What the study found", FE_AN_NAME[s->analysis]);
    pl_fmt_ui(t, sizeof t, "Mass %.4g kg", r->mass);
    pl_fmt_ui(d, sizeof d, "%.6g mm³ of %s", r->volume, s->material);
    y += rep_row(ICON_BOX, TH.text3, t, d, x, y, w);
    if (r->hasPeak) {
        pl_fmt_ui(t, sizeof t, "Peak displacement %.4g mm", r->peakU);
        pl_fmt_ui(d, sizeof d, s->analysis == AN_HARMONIC ? "at %.4g Hz, %s: the part shakes most at a natural frequency, held back only by damping"
                                                         : "at t = %.4g s, %s", r->peakAt, r->uWhere);
        y += rep_row(ICON_ACTIVITY, TH.accent, t, d, x, y, w);
    } else if (r->hasU && !r->nModes && !r->nBuck) {
        pl_fmt_ui(t, sizeof t, "Largest displacement %.4g mm", r->uMax);
        pl_fmt_ui(d, sizeof d, "%s, at (%.4g, %.4g, %.4g) mm", r->uWhere, r->uAt[0], r->uAt[1], r->uAt[2]);
        y += rep_row(ICON_ARROW_RIGHT, TH.accent, t, d, x, y, w);
    }
    if (r->hasS && !r->nModes && !r->nBuck) {
        pl_fmt_ui(t, sizeof t, "Largest von Mises stress %.4g MPa", r->vmMax);
        pl_fmt_ui(d, sizeof d, "%s, at (%.4g, %.4g, %.4g) mm. A sharp inside corner or a load on a point or an edge makes a peak that grows as the mesh is "
                  "refined (a [[singularity]]): look at where it is before trusting it.", r->vmWhere, r->vmAt[0], r->vmAt[1], r->vmAt[2]);
        y += rep_row(ICON_GAUGE, TH.accent, t, d, x, y, w);
        if (r->sfMin > 0) {
            pl_fmt_ui(t, sizeof t, "Least safety factor %.3g against yielding", r->sfMin);
            pl_fmt_ui(d, sizeof d, "%s [[yield-strength|yields]] at %.4g MPa; %s", s->material, r->yield, r->sfMin < 1 ? "the part yields there: a linear answer no longer holds (run it as Nonlinear)"
                      : r->sfMin < 1.5 ? "little margin for a structure (1.5 to 2 is usual)" : "the stress is well within the material's strength");
            y += rep_row(r->sfMin < 1.5 ? ICON_TRIANGLE_ALERT : ICON_CIRCLE_CHECK, r->sfMin < 1.5 ? TH.warn : TH.ok, t, d, x, y, w);
        }
    }
    if (r->hasT) { pl_fmt_ui(t, sizeof t, "Temperature from %.4g to %.4g K (%.4g to %.4g °C)", r->tMin, r->tMax, r->tMin - 273.15, r->tMax - 273.15); y += rep_row(ICON_THERMOMETER, TH.accent, t, NULL, x, y, w); }
    /* the supports' reactions against the loads */
    if (r->nSup) {
        y += 6;
        ui_text(F_SEMI, 13, ui_cap("Reactions at the supports"), x, y, TH.text2); y += 24;
        float c0 = x + 10, c1 = x + w * 0.52f, cw = (w * 0.48f) / 3;
        static const char *H[3] = { "Fx (N)", "Fy (N)", "Fz (N)" };
        for (int k = 0; k < 3; k++) ui_text(F_MED, 12, H[k], c1 + k * cw, y, TH.text3);
        y += 22;
        double sum[3] = { 0, 0, 0 };
        for (int i = 0; i < r->nSup; i++) {
            ui_text_clip(F_REG, 13, r->sup[i].name, c0, y, w * 0.5f - 14, TH.text);
            for (int k = 0; k < 3; k++) {
                char v[32]; if (r->sup[i].have) { pl_fmt_ui(v, sizeof v, "%.4g", fabs(r->sup[i].f[k]) < 1e-9 * (fabs(r->sup[i].f[0]) + fabs(r->sup[i].f[1]) + fabs(r->sup[i].f[2]) + 1e-30) ? 0.0 : r->sup[i].f[k]); sum[k] += r->sup[i].f[k]; } else pl_strlcpy(v, "-", sizeof v);
                ui_text(F_MONO, 12.5f, v, c1 + k * cw, y, TH.text);
            }
            y += 22;
        }
        if (r->loadKnown) {
            double res = 0, mag = 0; for (int k = 0; k < 3; k++) { res += (sum[k] + r->load[k]) * (sum[k] + r->load[k]); mag += r->load[k] * r->load[k]; }
            res = sqrt(res); mag = sqrt(mag);
            bool ok = mag > 0 ? res < 0.01 * mag : res < 1e-6;
            pl_fmt_ui(t, sizeof t, ok ? "They balance the loads (%.4g, %.4g, %.4g) N" : "They don't balance the loads (%.4g, %.4g, %.4g) N", r->load[0], r->load[1], r->load[2]);
            y += rep_row(ok ? ICON_CIRCLE_CHECK : ICON_TRIANGLE_ALERT, ok ? TH.ok : TH.warn, t,
                         ok ? "Equilibrium: what holds the part pushes back exactly as hard as it is loaded (the [[reaction-force|reactions]])." : "Check a load on a held face (it goes straight into the support) or a pressure on a curved face.", x, y + 4, w) + 4;
        }
    }
    if (r->nHeat) {
        y += 6;
        ui_text(F_SEMI, 13, ui_cap("Heat through the held faces"), x, y, TH.text2); y += 24;
        double net = 0;
        for (int i = 0; i < r->nHeat; i++) {
            ui_text_clip(F_REG, 13, r->heat[i].name, x + 10, y, w * 0.6f, TH.text);
            char v[48]; pl_fmt_ui(v, sizeof v, "%+.4g W %s", r->heat[i].w, r->heat[i].w >= 0 ? "in" : "out");
            ui_text(F_MONO, 12.5f, v, x + w * 0.62f, y, TH.text); y += 22; net += r->heat[i].w;
        }
        y += 6;
    }
    if (r->nModes) {                                          /* frequencies and the mass each mode moves */
        y += 6;
        ui_text(F_SEMI, 13, ui_cap("Natural frequencies"), x, y, TH.text2); y += 24;
        float c[5] = { x + 10, x + 70, x + w * 0.4f, x + w * 0.6f, x + w * 0.8f };
        static const char *H[5] = { "Mode", "Hz", "Mass moving x", "y", "z" };
        for (int k = 0; k < 5; k++) ui_text(F_MED, 12, H[k], c[k], y, TH.text3);
        y += 22;
        for (int i = 0; i < r->nModes; i++) {
            char v[32];
            snprintf(v, sizeof v, "%d", i + 1); ui_text(F_MONO, 12.5f, v, c[0], y, TH.text3);
            pl_fmt_ui(v, sizeof v, "%.5g", r->hz[i]); ui_text(F_MONO, 12.5f, v, c[1], y, TH.text);
            for (int k = 0; k < 3; k++) { pl_fmt_ui(v, sizeof v, "%.1f %%", 100 * r->mfrac[i][k]); ui_text(F_MONO, 12.5f, v, c[2 + k], y, r->mfrac[i][k] > 0.1 ? TH.text : TH.text3); }
            y += 22;
        }
        y += ui_text_wrap(F_REG, 12.5f, "The mass moving is each mode's [[effective-mass|effective mass]] as a share of all of it: a mode with a big share in a direction is the one a "
                          "shake in that direction excites. If the shares add up to well under 80 %, ask for more modes.", (Rectangle){ x + 10, y + 4, w - 20, 60 }, 18, TH.text3, true) + 12;
    }
    if (r->nBuck) {
        y += 6;
        ui_text(F_SEMI, 13, ui_cap("Buckling"), x, y, TH.text2); y += 24;
        for (int i = 0; i < r->nBuck; i++) {
            char v[160]; pl_fmt_ui(v, sizeof v, "Shape %d: load factor %.5g", i + 1, r->bf[i]);
            ui_text(F_MONO, 12.5f, v, x + 10, y, i == 0 ? TH.text : TH.text3); y += 22;
        }
        pl_fmt_ui(d, sizeof d, "It buckles at %.4g times the loads put on it (the first [[buckling-factor|factor]]). Under 1, it buckles before the full load; a real part, never "
                  "perfectly straight, goes at less: keep a margin of 3 or more.", r->bf[0]);
        y += ui_text_wrap(F_REG, 12.5f, d, (Rectangle){ x + 10, y + 4, w - 20, 60 }, 18, r->bf[0] < 3 ? TH.warn : TH.text3, true) + 12;
    }
    /* plan B8: checked by hand, when the part is a bar with a textbook answer */
    static FeHand hc;
    if (fea_mesh() && fe_hand_check(s, fea_mesh(), r, &hc)) {
        y += 6;
        ui_text(F_SEMI, 13, ui_cap("Checked by hand"), x, y, TH.text2); y += 24;
        double diff = !isnan(hc.fe) && hc.hand != 0 ? (hc.fe - hc.hand) / hc.hand * 100 : NAN;
        pl_fmt_ui(t, sizeof t, "%s: by hand %.5g %s, CalculiX %.5g %s%s", hc.title, hc.hand, hc.unit, hc.fe, hc.unit, isnan(diff) ? "" : TextFormat(" (%+.2f %%)", diff));
        bool close = !isnan(diff) && fabs(diff) < 5;
        y += rep_row(close ? ICON_CIRCLE_CHECK : ICON_INFO, close ? TH.ok : TH.text3, t, hc.why, x, y, w);
        y += teach_working("fea-hand-wk", x + 28, y, w - 28, &hc.wk) + 8;
    }
    ui_divider(x, y, w);
    return y + 16 - y0;
}

/* plan B8: the study written up: report/report.md (what it found, the hand check, each study's table and chart), report.html
   too when pandoc is there. out: the path written */
bool fea_write_report(const char *proj, char *out, int ocap, char *err, int ecap)
{
    const FeReport *r = report_get(proj);
    FeStudy *s = fea_study(proj);
    if (!r || !s) { snprintf(err, (size_t)ecap, "No results yet: run the study first"); return false; }
    char dir[PL_PATH]; pl_join(dir, sizeof dir, proj, "report");
    if (!pl_mkdirs(dir)) { snprintf(err, (size_t)ecap, "Could not make %s", dir); return false; }
    Str md; str_init(&md);
    char date[64]; time_t now = time(NULL); strftime(date, sizeof date, "%Y-%m-%d %H:%M", localtime(&now));
    str_catf(&md, "# %s\n\nA CalculiX part study, written up by Q-Continuum on %s.\n\n", pl_basename(proj), date);
    str_catf(&md, "- Material: %s; elements %s; %d supports, %d loads, %d thermal conditions\n\n", s->material, s->order == 1 ? "linear" : "quadratic", s->nFix, s->nLoad, s->nTh);
    fe_report_markdown(r, s, &md);
    static FeHand hc;
    if (fea_mesh() && fe_hand_check(s, fea_mesh(), r, &hc)) {
        static char wt[6000]; wk_text(&hc.wk, wt, sizeof wt);
        str_catf(&md, "## Checked by hand\n\n%s: by hand %.5g %s, CalculiX %.5g %s", hc.title, hc.hand, hc.unit, hc.fe, hc.unit);
        if (!isnan(hc.fe) && hc.hand != 0) str_catf(&md, " (%+.2f %%)", (hc.fe - hc.hand) / hc.hand * 100);
        char why[400]; gloss_strip(hc.why, why, sizeof why, NULL, 0);
        str_catf(&md, ". %s\n\n```\n%s\n```\n\n", why, wt);
    }
    /* each study of the part: its table, a chart of the first answer */
    static FeSweep sw[16]; int ns = fe_sweep_list(proj, sw, 16);
    for (int i = 0; i < ns; i++) {
        FeSweepRes rs[SW_MAXV]; int qs[SQ__N], nq = 0;
        for (int v = 0; v < sw[i].n; v++) { char vd[PL_PATH]; fe_sweep_variant(proj, &sw[i], v, vd, sizeof vd); fe_sweep_result(vd, &rs[v]); }
        for (int q = 0; q < SQ__N; q++) for (int v = 0; v < sw[i].n; v++) if (rs[v].done && !isnan(rs[v].q[q])) { qs[nq++] = q; break; }
        str_catf(&md, "## Study %s (%s)\n\n| %s | Elements |", sw[i].name, SW_NAME[sw[i].kind], SW_NAME[sw[i].kind]);
        for (int j = 0; j < nq; j++) str_catf(&md, " %s%s%s%s |", SQ_NAME[qs[j]], SQ_UNIT[qs[j]][0] ? " (" : "", SQ_UNIT[qs[j]], SQ_UNIT[qs[j]][0] ? ")" : "");
        str_cat(&md, "\n|---|---|"); for (int j = 0; j < nq; j++) str_cat(&md, "---|"); str_cat(&md, "\n");
        float xs[SW_MAXV], ys[SW_MAXV]; int np = 0;
        for (int v = 0; v < sw[i].n; v++) {
            str_catf(&md, "| %s | %s |", sw[i].val[v], rs[v].done ? TextFormat("%d", rs[v].elems) : rs[v].failed ? "failed" : "not run");
            for (int j = 0; j < nq; j++) { if (rs[v].done && !isnan(rs[v].q[qs[j]])) str_catf(&md, " %.5g |", rs[v].q[qs[j]]); else str_cat(&md, " - |"); }
            str_cat(&md, "\n");
            if (nq && rs[v].done && !isnan(rs[v].q[qs[0]])) { xs[np] = (float)fe_sweep_x(&sw[i], v); ys[np] = (float)rs[v].q[qs[0]]; np++; }
        }
        if (np >= 2) {
            char svg[PL_PATH], nm[96]; snprintf(nm, sizeof nm, "%s.svg", sw[i].name); pl_join(svg, sizeof svg, dir, nm);
            RptSeries se = { SQ_NAME[qs[0]], xs, ys, np };
            if (rpt_svg(svg, SQ_NAME[qs[0]], SW_NAME[sw[i].kind], SQ_UNIT[qs[0]], &se, 1, false)) str_catf(&md, "\n![%s](%s)\n", SQ_NAME[qs[0]], nm);
        }
        str_cat(&md, "\n");
    }
    /* the Visualization page's screenshots */
    char vd[PL_PATH]; pl_join(vd, sizeof vd, proj, "visualization");
    NameList pngs = { 0 };
    if (pl_is_dir(vd) && pl_list_dir(vd, &pngs, false, true) > 0) {
        bool any = false;
        for (int i = 0; i < pngs.n; i++) if (pl_ends_with(pngs.names[i], ".png")) { if (!any) { str_cat(&md, "## Pictures\n\n"); any = true; } str_catf(&md, "![%s](../visualization/%s)\n\n", pngs.names[i], pngs.names[i]); }
    }
    names_free(&pngs);
    char p[PL_PATH]; pl_join(p, sizeof p, dir, "report.md");
    bool ok = pl_write_file(p, md.s, md.len);
    str_free(&md);
    if (!ok) { snprintf(err, (size_t)ecap, "Could not write %s", p); return false; }
    char pd[PL_PATH];
    if (pl_which("pandoc", pd, sizeof pd)) {
        char qd[PL_PATH + 8], cmd[PL_PATH * 2]; pl_shell_quote(qd, sizeof qd, dir);
        snprintf(cmd, sizeof cmd, "cd %s && pandoc -s report.md -o report.html --metadata title=Report >/dev/null 2>&1", qd);
        if (system(cmd)) {}
    }
    pl_strlcpy(out, p, (size_t)ocap);
    return true;
}

/* plan B8: run.sh beside the study: the whole study from the command line (Q-Continuum's own, else ccx on the deck as it is) */
bool fea_export_runsh(const char *proj, char *err, int ecap)
{
    const char *sh =
        "#!/bin/bash\n"
        "# Runs this CalculiX part study without the Q-Continuum window: meshes the part when needed, writes study.inp from\n"
        "# study.ini, runs CalculiX and writes report.md. Arguments go to q-continuum fea (--mesh, --no-run, --threads N).\n"
        "cd \"$(dirname \"$0\")\" || exit 1\n"
        "if command -v q-continuum >/dev/null 2>&1; then exec q-continuum fea . \"$@\"; fi\n"
        "# No Q-Continuum here: CalculiX on the deck as Q-Continuum last wrote it (study.inp, study_mesh.inp)\n"
        "export OMP_NUM_THREADS=${OMP_NUM_THREADS:-4}\n"
        "export CCX_NPROC_EQUATION_SOLVER=${CCX_NPROC_EQUATION_SOLVER:-1}   # SPOOLES threaded solves wrongly now and then in this ccx\n"
        "exec ccx -i study\n";
    char p[PL_PATH]; pl_join(p, sizeof p, proj, "run.sh");
    if (!pl_write_file(p, sh, strlen(sh))) { snprintf(err, (size_t)ecap, "Could not write run.sh in the project folder"); return false; }
    chmod(p, 0755);
    return true;
}

/* ============================================================================ studies of the part (plan B7) */
static struct {
    char proj[PL_PATH]; double at;
    FeSweep w[16]; int n;
    struct { long long sig; FeSweepRes r; } res[16][SW_MAXV];
    int kind; char vals[160]; bool mat[32]; int q[16];
} SW = { .q = { 0 } };

static long long variant_sig(const char *vd)
{
    char a[PL_PATH], b[PL_PATH]; pl_join(a, sizeof a, vd, "study.frd"); pl_join(b, sizeof b, vd, "log.calculix.study");
    return file_sig(a) * 7 + file_sig(b);
}

static void sweep_defaults(const char *proj)
{
    FeStudy *s = fea_study(proj);
    SW.kind = SW_LOAD;
    pl_strlcpy(SW.vals, "0.5 1 1.5 2", sizeof SW.vals);
    memset(SW.mat, 0, sizeof SW.mat);
    for (int i = 0; i < CCX_LIB_N && i < 32; i++) if (!strcasecmp(CCX_LIB[i].name, s->material)) SW.mat[i] = true;
    if (CCX_LIB_N > 2) { SW.mat[0] = true; SW.mat[2] = true; }
}

static bool sweep_run(const char *proj, const FeSweep *w)
{
    Job *j = job_slot_for(proj);
    if (j == &A.jobs[MAX_JOBS] || j->active) { ui_toast(TOAST_WARN, "Something is already running there"); return false; }
    char exe[PL_PATH]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) { ui_toast(TOAST_ERR, "Could not find Q-Continuum's own program"); return false; }
    exe[n] = 0;
    char title[128]; snprintf(title, sizeof title, "Study %s: %d variants", w->name, w->n);
    job_reset(j, title);
    for (int i = 0; i < w->n; i++) {
        char vd[PL_PATH], qv[PL_PATH + 8], qe[PL_PATH + 8], cmd[3 * PL_PATH], id[16], label[160], log[200];
        fe_sweep_variant(proj, w, i, vd, sizeof vd);
        pl_shell_quote(qv, sizeof qv, vd); pl_shell_quote(qe, sizeof qe, exe);
        snprintf(cmd, sizeof cmd, "cd %s && %s fea . --threads %d\nrc=$?\necho \"Q-Continuum: exit $rc\"\nexit $rc", qv, qe, fea_study(proj)->run.threads > 0 ? fea_study(proj)->run.threads : 4);
        snprintf(id, sizeof id, "v%d", i + 1);
        snprintf(label, sizeof label, "%s %s", SW_NAME[w->kind], w->val[i]);
        snprintf(log, sizeof log, "studies/%s/log.v%d", w->name, i + 1);
        job_add(j, id, label, cmd, log, true);
    }
    j->procs = fea_study(proj)->run.threads > 0 ? fea_study(proj)->run.threads : 4;   /* its threads, on cores of their own */
    if (!job_start(j, proj, "", GetTime())) { ui_toast(TOAST_ERR, "Could not start the study"); return false; }
    j->isRun = true;
    ui_toast(TOAST_INFO, "%s started: %d runs, one after another", title, w->n);
    return true;
}

static void sweep_chart(Rectangle r, const FeSweep *w, int si, int q)
{
    ui_rect(r, 10, TH.chartBg); ui_rect_lines(r, 10, 1, TH.lineSoft);
    double xs[SW_MAXV], ys[SW_MAXV]; int n = 0;
    for (int i = 0; i < w->n; i++) if (SW.res[si][i].r.done && !isnan(SW.res[si][i].r.q[q])) { xs[n] = fe_sweep_x(w, i); ys[n] = SW.res[si][i].r.q[q]; n++; }
    if (n < 1) { ui_text_center(F_REG, 12.5f, "The chart fills in as the runs finish.", (Rectangle){ r.x, r.y + r.height / 2 - 10, r.width, 20 }, TH.text3); return; }
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    for (int i = 0; i < n; i++) { x0 = fmin(x0, xs[i]); x1 = fmax(x1, xs[i]); y0 = fmin(y0, ys[i]); y1 = fmax(y1, ys[i]); }
    if (w->kind == SW_MATERIAL) { x0 = 0.5; x1 = w->n + 0.5; }
    if (x1 - x0 < 1e-12) { x0 -= 1; x1 += 1; }
    double pad = (y1 - y0) * 0.15; if (pad <= 0) pad = fabs(y1) * 0.1 + 1e-12; y0 -= pad; y1 += pad;
    Rectangle p = { r.x + 64, r.y + 16, r.width - 84, r.height - 46 };
    for (int k = 0; k <= 4; k++) {
        float py = p.y + p.height * k / 4.f; DrawRectangleRec((Rectangle){ p.x, py, p.width, 1 }, TH.grid);
        char t[32]; pl_fmt_ui(t, sizeof t, "%.4g", y1 - (y1 - y0) * k / 4); ui_text(F_MONO, 11, t, p.x - 8 - ui_text_w(F_MONO, 11, t), py - 7, TH.text3);
    }
    Vector2 prev = { 0 };
    for (int i = 0; i < n; i++) {
        Vector2 pt = { p.x + (float)((xs[i] - x0) / (x1 - x0)) * p.width, p.y + p.height - (float)((ys[i] - y0) / (y1 - y0)) * p.height };
        if (i && w->kind != SW_MATERIAL) DrawLineEx(prev, pt, 2, TH.series[0]);
        DrawCircleV(pt, 4, TH.series[0]);
        prev = pt;
    }
    for (int i = 0; i < w->n; i++) {
        float px = p.x + (float)((fe_sweep_x(w, i) - x0) / (x1 - x0)) * p.width;
        const char *lab = w->val[i];
        float lw = fminf(ui_text_w(F_REG, 11, lab), p.width / w->n);
        ui_text_clip(F_REG, 11, lab, px - lw / 2, p.y + p.height + 8, p.width / w->n, TH.text3);
    }
}

float fea_sweeps_panel(const char *proj, float x, float y, float w)
{
    float y0 = y;
    FeStudy *s = fea_study(proj);
    if (!s) return 0;
    if (strcmp(SW.proj, proj)) { pl_strlcpy(SW.proj, proj, sizeof SW.proj); SW.at = -100; sweep_defaults(proj); memset(SW.res, 0, sizeof SW.res); }
    bool busyNow = A.cj->active && !strcmp(A.cj->casePath, proj);
    static bool wasBusy;
    if (wasBusy != busyNow) { wasBusy = busyNow; SW.at = -100; }     /* a study just started or ended: read at once */
    if (GetTime() - SW.at > 2) {
        SW.at = GetTime();
        SW.n = fe_sweep_list(proj, SW.w, 16);
        for (int si = 0; si < SW.n; si++) for (int i = 0; i < SW.w[si].n; i++) {
            char vd[PL_PATH]; fe_sweep_variant(proj, &SW.w[si], i, vd, sizeof vd);
            long long sg = variant_sig(vd);
            if (sg != SW.res[si][i].sig) { SW.res[si][i].sig = sg; fe_sweep_result(vd, &SW.res[si][i].r); }
        }
    }
    bool busy = A.cj->active && !strcmp(A.cj->casePath, proj);
    y += section_head(x, y, w, "Studies of this part", "The same study again with one thing changed, each run on its own: how the answer moves with the load, "
                      "which material does best, and whether the mesh is fine enough (the answer stops changing as the elements get smaller).");
    /* ---- a new one */
    static const char *K[SW__N] = { "Load", "Material", "Element size" };
    int k = SW.kind;
    if (ui_segmented(ui_id("fea-sw-kind"), (Rectangle){ x, y, fminf(w, 420), 32 }, K, SW__N, &k) && k != SW.kind) {
        SW.kind = k;
        if (k == SW_LOAD) pl_strlcpy(SW.vals, "0.5 1 1.5 2", sizeof SW.vals);
        if (k == SW_SIZE) {
            const FeMesh *m = fea_mesh(); double L = 0; if (m) for (int d = 0; d < 3; d++) L = fmax(L, m->hi[d] - m->lo[d]);
            double h = s->size > 0 ? s->size : L > 0 ? L / 20 : 5;
            pl_fmt_ui(SW.vals, sizeof SW.vals, "%.3g %.3g %.3g", h * 2, h * 1.41421356, h);
        }
    }
    y += 40;
    if (SW.kind == SW_MATERIAL) {
        float cx = x, cw = 220;
        for (int i = 0; i < CCX_LIB_N && i < 32; i++) {
            if (cx + cw > x + w) { cx = x; y += 28; }
            ui_checkbox(ui_idn(ui_id("fea-sw-mat"), i), (Rectangle){ cx, y, cw - 8, 22 }, &SW.mat[i], CCX_LIB[i].name);
            cx += cw;
        }
        y += 34;
    } else {
        ui_text(F_MED, 13, SW.kind == SW_LOAD ? "Load factors" : "Element sizes (mm)", x, y + 8, TH.text2);
        ui_input(ui_id("fea-sw-vals"), (Rectangle){ x + 150, y, fminf(w - 150, 360), 32 }, SW.vals, sizeof SW.vals, NULL, INPUT_MONO);
        y += 38;
        y += ui_text_wrap(F_REG, 12, SW.kind == SW_LOAD ? "Every load times each factor (supports and heat as they are). A linear study scales exactly; a nonlinear one shows where it stops being linear."
                                                       : "Each size meshed again in SALOME and run: three or more, each about 1.4 times the last, give the Grid Convergence Index.",
                          (Rectangle){ x, y, w, 60 }, 17, TH.text3, true) + 8;
    }
    ui_disable(busy);
    if (ui_button(ui_id("fea-sw-go"), (Rectangle){ x, y, ui_button_width(ICON_PLAY, "Make the study and run it"), 34 }, ICON_PLAY, "Make the study and run it", BTN_PRIMARY)) {
        char vals[SW_MAXV][64]; int n = 0;
        if (SW.kind == SW_MATERIAL) { for (int i = 0; i < CCX_LIB_N && i < 32 && n < SW_MAXV; i++) if (SW.mat[i]) pl_strlcpy(vals[n++], CCX_LIB[i].name, 64); }
        else { char b[160]; pl_strlcpy(b, SW.vals, sizeof b); for (char *t = strtok(b, " ,;"); t && n < SW_MAXV; t = strtok(NULL, " ,;")) if (atof(t) > 0) pl_strlcpy(vals[n++], t, 64); }
        FeSweep nw; char err[300];
        if (fe_sweep_create(proj, SW.kind, vals, n, &nw, err, sizeof err)) { SW.at = -100; sweep_run(proj, &nw); }
        else ui_toast(TOAST_ERR, "%s", err);
    }
    ui_disable(false);
    y += 46;
    /* ---- each study */
    for (int si = 0; si < SW.n; si++) {
        const FeSweep *sw = &SW.w[si];
        int done = 0, failed = 0; for (int i = 0; i < sw->n; i++) { if (SW.res[si][i].r.done) done++; if (SW.res[si][i].r.failed) failed++; }
        ui_divider(x, y, w); y += 12;
        char t[200]; pl_fmt_ui(t, sizeof t, "%s: %s, %d of %d done%s", sw->name, SW_NAME[sw->kind], done, sw->n, failed ? TextFormat(", %d failed", failed) : "");
        ui_text(F_SEMI, 14, t, x, y + 6, TH.text);
        float bw = ui_button_width(ICON_PLAY, "Run again"), dw = ui_button_width(ICON_TRASH_2, NULL);
        ui_disable(busy);
        if (ui_button(ui_idn(ui_id("fea-sw-run"), si), (Rectangle){ x + w - bw - dw - 8, y, bw, 30 }, ICON_PLAY, done ? "Run again" : "Run", BTN_SECONDARY)) sweep_run(proj, sw);
        if (ui_button(ui_idn(ui_id("fea-sw-del"), si), (Rectangle){ x + w - dw, y, dw, 30 }, ICON_TRASH_2, NULL, BTN_GHOST)) { fe_sweep_delete(proj, sw); SW.at = -100; memset(SW.res[si], 0, sizeof SW.res[si]); }
        ui_disable(false);
        y += 40;
        /* the table: the value, the mesh, each answer any variant has */
        int qs[SQ__N], nq = 0;
        for (int q = 0; q < SQ__N; q++) for (int i = 0; i < sw->n; i++) if (SW.res[si][i].r.done && !isnan(SW.res[si][i].r.q[q])) { qs[nq++] = q; break; }
        float c0 = x + 10, cv = 140, cn = 110, cq = nq ? (w - cv - cn - 20) / nq : 0;
        ui_text(F_MED, 12, SW_NAME[sw->kind], c0, y, TH.text3);
        ui_text(F_MED, 12, "Elements", c0 + cv, y, TH.text3);
        for (int j = 0; j < nq; j++) { char h[96]; pl_fmt_ui(h, sizeof h, "%s%s%s%s", SQ_NAME[qs[j]], SQ_UNIT[qs[j]][0] ? " (" : "", SQ_UNIT[qs[j]], SQ_UNIT[qs[j]][0] ? ")" : ""); ui_text_clip(F_MED, 12, h, c0 + cv + cn + j * cq, y, cq - 8, TH.text3); }
        y += 22;
        for (int i = 0; i < sw->n; i++) {
            const FeSweepRes *r = &SW.res[si][i].r;
            char v[80]; pl_fmt_ui(v, sizeof v, "%s%s", sw->val[i], sw->kind == SW_LOAD ? " x" : sw->kind == SW_SIZE ? " mm" : "");
            ui_text_clip(F_REG, 13, v, c0, y, cv - 8, TH.text);
            if (r->done) { pl_fmt_ui(v, sizeof v, "%d", r->elems); ui_text(F_MONO, 12.5f, v, c0 + cv, y, TH.text2); }
            else ui_text(F_REG, 12.5f, r->failed ? "failed" : busy ? "waiting / running" : "not run", c0 + cv, y, r->failed ? TH.err : TH.text3);
            for (int j = 0; j < nq && r->done; j++) { pl_fmt_ui(v, sizeof v, isnan(r->q[qs[j]]) ? "-" : "%.4g", r->q[qs[j]]); ui_text(F_MONO, 12.5f, v, c0 + cv + cn + j * cq, y, TH.text); }
            y += 22;
        }
        if (!nq) { y += 6; continue; }
        /* the chart of one answer against the value */
        int qi = SW.q[si] < nq ? SW.q[si] : 0;
        const char *qn[SQ__N]; for (int j = 0; j < nq; j++) qn[j] = SQ_NAME[qs[j]];
        y += 6;
        if (nq > 1 && ui_segmented(ui_idn(ui_id("fea-sw-q"), si), (Rectangle){ x, y, fminf(w, 200.f * nq), 30 }, qn, nq, &qi)) SW.q[si] = qi;
        if (nq > 1) y += 38;
        sweep_chart((Rectangle){ x, y, w, 200 }, sw, si, qs[qi]);
        y += 212;
        /* a size study: is the mesh fine enough? */
        if (sw->kind == SW_SIZE) {
            GciIn gi = { 0 }; gi.formalOrder = 2;
            for (int i = 0; i < sw->n && gi.n < GCI_MAX; i++) if (SW.res[si][i].r.done && !isnan(SW.res[si][i].r.q[qs[qi]])) {
                gi.h[gi.n] = gci_h(SW.res[si][i].r.elems, 3); gi.f[gi.n] = SW.res[si][i].r.q[qs[qi]]; gi.n++;
            }
            GciOut o; Working wk; gci_compute(&gi, &o, &wk);
            if (!o.ok) y += ui_text_wrap(F_REG, 12.5f, o.why[0] ? o.why : "Two or more sizes run give the Grid Convergence Index.", (Rectangle){ x, y, w, 40 }, 18, TH.text3, true) + 8;
            else {
                const char *vt = o.verdict == 0 ? "Fine enough" : o.verdict == 1 ? "Close" : "Not yet";
                float ch = callout_height(w, vt, o.verdictText);
                callout((Rectangle){ x, y, w, ch }, o.verdict == 0 ? TOAST_OK : o.verdict == 1 ? TOAST_WARN : TOAST_ERR, o.verdict == 0 ? ICON_CIRCLE_CHECK : ICON_TRIANGLE_ALERT, vt, o.verdictText);
                y += ch + 8;
                if (o.kind == GCI_DIVERGING && (qs[qi] == SQ_VM || qs[qi] == SQ_SF)) {
                    y += ui_text_wrap(F_REG, 12.5f, "A peak stress that keeps rising as the elements get smaller is usually a singularity: a sharp inside corner, or a "
                                      "load or support on an edge or a point, where the exact stress is infinite. No mesh converges it. Judge the stress a little "
                                      "way from the spot (a section plane on Visualization), round the corner in the part, or spread the load; the displacement "
                                      "converges either way.", (Rectangle){ x, y, w, 100 }, 18, TH.warn, true) + 8;
                }
                pl_fmt_ui(t, sizeof t, "Mesh-independent estimate %.5g  ·  GCI %.3g %%  ·  order %.3g%s  ·  %s  ·  %d meshes", o.fExt, o.gci * 100, o.p, o.pAssumed ? " (assumed)" : "", GCI_KIND_NAME[o.kind], o.used);
                ui_text_wrap(F_MONO, 12, t, (Rectangle){ x, y, w, 40 }, 18, TH.text2, true);
                y += 26;
                y += teach_working("fea-sw-gci", x, y, w, &wk) + 8;
            }
        }
    }
    return y - y0 + 10;
}
