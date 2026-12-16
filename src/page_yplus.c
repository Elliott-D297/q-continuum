/* page_yplus.c -- the walls' y+ in one place (2026-12-16, the user: "taking the y+ calculator and this prism layer check into
   account ... double check and vamp up the y+ calculator"). Puts together what the setup wants (setup_wall_goal: wallyplus.h on
   the case's openings), what the last run measured on each wall (its yPlus function object) and the wall cells the mesh really
   has (the prism layer check), for the y+ helper, the Calculators dialog, the mid-run fix, Mesh > Quality and Improve.

   Why the mesh's own cells: the helper used to hold a run's y+ against the first layer the settings ask for at the target
   surface size. snappyHexMesh sizes the layers to each surface cell, so on the user's manifold (2.5 mm asked, most of the wall
   refined to 0.6 to 0.75 mm) the real first cell was a quarter of that; and where layers were missing the wall cell was many
   times thicker, so a y+ raised by bare walls asked for thinner layers, which grow worse still. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "page_stlmesh_int.h"
#include "layercheck.h"
#include "yplus.h"

static double mt(const char *casePath, const char *rel)
{
    char p[PL_PATH]; struct stat st;
    pl_join(p, sizeof p, casePath, rel);
    return stat(p, &st) ? 0 : (double)st.st_mtim.tv_sec + st.st_mtim.tv_nsec * 1e-9;
}

static struct {
    char      path[PL_PATH];
    WpCal     cal; bool haveCal; double calAt, lookedAt;
    YplusNow  now;
    double    key[8]; const LayerCheck *lc; long long sig;
} Y;

/* each wall's friction velocity from the run's y+ and its wall cells' real height, when both are of this mesh and setup */
static void learn(Case *c, const WallGoal *g, const LayerCheck *lc)
{
    YpWallNow w[WP_WALLS]; double at = 0;
    int n = chart_yplus_walls(w, WP_WALLS, &at);
    if (n < 1 || !lc || !lc->ok || stlmesh_mesh_current(c) != 1) return;
    bool running = A.cj->active && A.cj->isRun && !strcmp(A.cj->casePath, c->s.path);
    if (running && !chart_yplus_settled()) return;
    if (at < mt(c->s.path, "constant/polyMesh/owner") || at + 1 < mt(c->s.path, "simulation.ini")) return;   /* another mesh's, or before the setup changed */
    WpCal k; memset(&k, 0, sizeof k);
    k.geo = stlmesh_part_sig(c);
    for (int i = 0; i < lc->nPatch; i++)
        for (int j = 0; j < n; j++)
            if (!strcmp(w[j].name, lc->p[i].name)) wp_learn(&k, w[j].name, w[j].avg, w[j].max, lc->p[i].firstMean, g->nu, g->utau);
    if (k.n < 1) return;
    bool same = Y.haveCal && Y.cal.n == k.n;
    for (int i = 0; same && i < k.n; i++) same = !strcmp(k.w[i].name, Y.cal.w[i].name) && fabs(k.w[i].k - Y.cal.w[i].k) < 0.01 * k.w[i].k;
    if (same) return;
    Y.cal = k; Y.haveCal = true;
    wp_cal_save(c->s.path, &k);
    Y.calAt = mt(c->s.path, "mesher/yplus.ini");
}

const YplusNow *yplus_now(Case *c)
{
    WallGoal g;
    if (!c || !setup_wall_goal(c, &g)) return NULL;
    if (strcmp(Y.path, c->s.path)) { memset(&Y, 0, sizeof Y); pl_strlcpy(Y.path, c->s.path, sizeof Y.path); Y.lookedAt = -1e9; }
    const LayerCheck *lc = layercheck_get(c, NULL);
    if (GetTime() - Y.lookedAt > 1) {
        Y.lookedAt = GetTime();
        double at = mt(c->s.path, "mesher/yplus.ini");
        if (at != Y.calAt) { Y.calAt = at; Y.haveCal = wp_cal_load(c->s.path, stlmesh_part_sig(c), &Y.cal); }
        learn(c, &g, lc);
    }
    double key[8] = { g.target, g.resolved, g.nu, g.utau, g.h1, Y.haveCal ? Y.calAt : 0, Y.haveCal ? Y.cal.w[0].k : 0, Y.haveCal ? Y.cal.n : 0 };
    long long sig = lc ? layercheck_sig() : 0;
    if (Y.now.have && lc == Y.lc && sig == Y.sig && !memcmp(key, Y.key, sizeof key)) return &Y.now;
    memcpy(Y.key, key, sizeof key); Y.lc = lc; Y.sig = sig;
    YplusNow *o = &Y.now;
    memset(o, 0, sizeof *o);
    o->have = true; o->g = g; o->measured = Y.haveCal; o->lc = lc;
    if (Y.haveCal) o->cal = Y.cal;
    o->want = g.h1;
    if (lc) {
        double area[LC_MAX_PATCHES];
        for (int i = 0; i < lc->nPatch; i++) { o->utau[i] = g.utau * wp_wall_k(&o->cal, lc->p[i].name); area[i] = lc->p[i].area; }
        if (o->measured) o->want = wp_first_cell(o->utau, area, lc->nPatch, g.nu, g.target, g.resolved);
        o->onMesh = lc_yplus(lc, o->utau, g.nu, g.target, g.resolved, &o->y);
    } else if (o->measured) {
        double u[WP_WALLS], a[WP_WALLS];
        for (int i = 0; i < o->cal.n; i++) { u[i] = g.utau * o->cal.w[i].k; a[i] = 1; }
        o->want = wp_first_cell(u, a, o->cal.n, g.nu, g.target, g.resolved);
    }
    return o;
}

void yplus_tick(void)
{
    static double at = -1e9;
    if (!A.cs || GetTime() - at < 2) return;
    at = GetTime();
    double a, m;
    if (chart_yplus_now(&a, &m)) yplus_now(A.cs);          /* a run's y+ learnt whichever page is open, before its results are cleaned */
}

static void len_s(char *b, size_t cap, double v)
{
    if (v < 1e-3) pl_fmt_ui(b, cap, "%.3g µm", v * 1e6); else pl_fmt_ui(b, cap, "%.3g mm", v * 1e3);
}

/* "y+ about 3.2 on the layers, 64 % of the wall suits (wants about 1)"; kind: 0 it suits, 1 it doesn't */
int yplus_line(const YplusNow *o, char *b, size_t cap)
{
    char h[32]; len_s(h, sizeof h, o->want);
    if (!o->onMesh) { pl_fmt_ui(b, cap, "y+ ≈ %.3g wants a first cell of %s", o->g.target, h); return 0; }
    bool good = o->y.on >= YP_ON_GOOD;
    pl_fmt_ui(b, cap, "y+ ≈ %.2g where the layers stand, %.2g or less on 95 %% of the wall; %.0f %% of it %s (%s, from %s)", o->y.med, o->y.p95, 100 * o->y.on,
              o->g.resolved ? "is at 2 or less" : "is between 30 and 300", o->g.noLog ? "resolved walls want about 1; this flow is too slow for wall functions" : o->g.resolved ? "resolved walls want about 1" : "wall functions want 30 to 300",
              o->measured ? "the last run's y+" : "the openings' flow");
    return good ? 0 : 1;
}

/* opening by opening: the speed, the size and the y+ the one first cell gives there */
float yplus_openings(const WpOut *o, float x, float y, float w)
{
    if (!o || o->n < 2) return 0;
    float y0 = y, c[5] = { x, x + w * 0.30f, x + w * 0.48f, x + w * 0.66f, x + w * 0.82f };
    static const char *const H[5] = { "Opening", "Mean speed", "Hydraulic diameter", "Reynolds number", "y+ beside it" };
    for (int k = 0; k < 5; k++) ui_text_clip(F_REG, 12, ui_cap(H[k]), c[k], y, (k < 4 ? c[k + 1] : x + w) - c[k] - 8, TH.text3);
    y += 22;
    for (int i = 0; i < o->n; i++) {
        if (!ui_culled(y, y + 24)) {
            const WpPassage *p = &o->p[i];
            char b[5][64];
            pl_fmt_ui(b[0], 64, "%s%s", p->name, i == o->gov ? " (sets it)" : "");
            pl_fmt_ui(b[1], 64, "%.3g m/s", p->U);
            len_s(b[2], 64, p->D);
            pl_fmt_ui(b[3], 64, "%.3g", p->Re);
            pl_fmt_ui(b[4], 64, "%.3g", p->yp);
            for (int k = 0; k < 5; k++) ui_text_clip(k ? F_REG : F_MONO_MED, 13, b[k], c[k], y, (k < 4 ? c[k + 1] : x + w) - c[k] - 8, k ? TH.text2 : TH.text);
        }
        y += 24;
    }
    return y + 8 - y0;
}

/* wall by wall: its friction velocity, the first cell there and the y+ that gives */
float yplus_table(const YplusNow *o, float x, float y, float w)
{
    if (!o || !o->onMesh || !o->lc) return 0;
    float y0 = y, c[5] = { x, x + w * 0.30f, x + w * 0.48f, x + w * 0.66f, x + w * 0.82f };
    static const char *const H[5] = { "Wall", "Friction velocity", "First cell now", "y+ there", "First cell wanted" };
    for (int k = 0; k < 5; k++) ui_text_clip(F_REG, 12, ui_cap(H[k]), c[k], y, (k < 4 ? c[k + 1] : x + w) - c[k] - 8, TH.text3);
    y += 22;
    for (int i = 0; i < o->lc->nPatch; i++) {
        if (!ui_culled(y, y + 24)) {
            const LcPatch *q = &o->lc->p[i];
            char b[5][64], h[32]; double yp = o->y.patch[i];
            pl_strlcpy(b[0], q->name, 64);
            bool known = false;
            for (int k = 0; k < o->cal.n; k++) known = known || !strcmp(o->cal.w[k].name, q->name);
            pl_fmt_ui(b[1], 64, "%.3g m/s%s", o->utau[i], known ? "" : " (est.)");
            len_s(h, sizeof h, q->firstMed); pl_strlcpy(b[2], h, 64);
            pl_fmt_ui(b[3], 64, "%.3g", yp);
            len_s(h, sizeof h, 2 * o->g.target * o->g.nu / o->utau[i]); pl_strlcpy(b[4], h, 64);
            bool ok = o->g.resolved ? yp <= 2 * o->g.target : yp >= 30 && yp <= 300;
            for (int k = 0; k < 5; k++)
                ui_text_clip(k ? F_REG : F_MONO_MED, 13, b[k], c[k], y, (k < 4 ? c[k + 1] : x + w) - c[k] - 8, k == 3 ? (ok ? TH.ok : TH.warn) : k ? TH.text2 : TH.text);
        }
        y += 24;
    }
    return y + 6 - y0;
}
