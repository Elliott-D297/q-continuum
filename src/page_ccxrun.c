/* page_ccxrun.c -- a CalculiX run on the Run page (improvement plan B5): the part study's run controls (increments, large
 * deflection, the solver, how often results are written), the convergence chart read from CalculiX's own files while it runs
 * (<job>.cvg: each Newton iteration's residual and correction against the criteria; <job>.sta: each increment's size, cutbacks
 * marked), the cutback watch, and the fixes offered when a run stops on one of CalculiX's convergence errors. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "app.h"
#include "ccxmodel.h"
#include "fea_int.h"
#include "festudy.h"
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
                                      : "The load goes on as a fraction of the whole, from 0 to 1. CalculiX grows an increment that converges easily "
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
        y += note(lg ? "The stiffness follows the shape as it changes: a thin part that bends a long way, a cable or a membrane taking load as "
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
        if (fe_an_eigen(an)) y += note("On several threads the eigensolver can now and then return a spurious mode (found here on 4 threads, "
                                       "1 run in 4). 1 thread is always the same.", x, y, w);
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
