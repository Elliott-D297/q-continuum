/* page_layercheck.c -- the prism layer check (layercheck.h) on Mesh > Quality: how much of the wall carries the layers asked
   for, patch by patch and by the kind of place, why the rest doesn't, and a button that asks for a stack these cells take
   and redoes the layers. Also the result and the colours both mesh views (page_meshview.c, page_xsection.c) paint with. */
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "page_stlmesh_int.h"
#include "layercheck.h"
#include "yplus.h"

/* read on a worker: a million cells take a second. Two slots: the one shown stays until the next is in */
static struct {
    pthread_t  th;
    atomic_int state;                       /* 0 idle, 1 reading, 2 read: waiting to be taken */
    LayerCheck r[2]; int cur;               /* the one shown; the worker fills the other      */
    char       path[PL_PATH], want[PL_PATH];
    long long  sig, wantSig;
    char       err[200];
} L;

static void *worker(void *arg)
{
    (void)arg;
    lc_check(L.want, &L.r[!L.cur]);
    atomic_store(&L.state, 2);
    return NULL;
}

static long long mesh_sig(const char *casePath)
{
    static const char *const F[] = { "constant/polyMesh/owner", "constant/polyMesh/points", "log.snappyLayers" };
    long long s = 0;
    for (int i = 0; i < 3; i++) {
        char p[PL_PATH]; pl_join(p, sizeof p, casePath, F[i]);
        struct stat st;
        if (stat(p, &st) != 0) { if (i == 0) return 0; continue; }
        s = s * 31 + (long long)st.st_mtim.tv_sec * 1000000007LL + st.st_mtim.tv_nsec + (long long)st.st_size * 131;
    }
    return s ? s : 1;
}

const LayerCheck *layercheck_get(Case *c, const char **err)
{
    if (err) *err = NULL;
    if (atomic_load(&L.state) == 2) {
        pthread_join(L.th, NULL);
        atomic_store(&L.state, 0);
        lc_free(&L.r[L.cur]);
        L.cur = !L.cur;
        pl_strlcpy(L.path, L.want, sizeof L.path); L.sig = L.wantSig;
        pl_strlcpy(L.err, L.r[L.cur].err, sizeof L.err);
    }
    /* the files are looked at twice a second, not each frame */
    static char sp[PL_PATH]; static double at = -1e9; static long long sig;
    if (strcmp(sp, c->s.path) || GetTime() - at > 0.5) { pl_strlcpy(sp, c->s.path, sizeof sp); at = GetTime(); sig = mesh_sig(c->s.path); }
    if (!sig) { if (err) *err = "No mesh yet"; return NULL; }
    if (!strcmp(L.path, c->s.path) && L.sig == sig) {
        if (L.r[L.cur].ok) return &L.r[L.cur];
        if (err) *err = L.err;
        return NULL;
    }
    /* not while a mesh job writes these files */
    bool meshing = A.cj->active && !strcmp(A.cj->title, "Mesh") && !strcmp(A.cj->casePath, c->s.path);
    if (atomic_load(&L.state) == 0 && !meshing) {
        pl_strlcpy(L.want, c->s.path, sizeof L.want); L.wantSig = sig;
        atomic_store(&L.state, 1);
        if (pthread_create(&L.th, NULL, worker, NULL) != 0) worker(NULL), atomic_store(&L.state, 0), lc_free(&L.r[!L.cur]);
    }
    ui_request_frames(2);
    return NULL;
}

long long layercheck_sig(void) { return L.sig; }

Color layercheck_color(int layers, int asked)
{
    if (layers <= 0) return TH.err;
    if (layers >= asked) return TH.ok;
    return ui_mix(TH.warn, TH.ok, 0.6f * (float)layers / (float)asked);
}

void layercheck_scale(float x, float y, float w, int asked)
{
    int n = asked + 1; float bw = w / (float)n;
    for (int k = 0; k < n; k++) DrawRectangleRec((Rectangle){ x + k * bw, y + 2, bw - (bw > 4 ? 1 : 0), 10 }, layercheck_color(k, asked));
    char t[32]; snprintf(t, sizeof t, "all %d", asked);
    ui_text(F_REG, 11.5f, "No layers", x, y + 15, TH.text3);
    ui_text(F_REG, 11.5f, t, x + w - ui_text_w(F_REG, 11.5f, t), y + 15, TH.text3);
}

static void len_txt(char *b, size_t cap, double v)
{
    if (!(v >= 0)) snprintf(b, cap, "-");
    else if (v < 1e-3) pl_fmt_ui(b, cap, "%.3g µm", v * 1e6);
    else pl_fmt_ui(b, cap, "%.3g mm", v * 1e3);
}

/* a share for people: 0.4 % isn't 0, 99.6 % isn't 100 */
static void pct_txt(char *b, size_t cap, double part, double all)
{
    double p = all > 0 ? 100 * part / all : 0;
    if (p > 0 && p < 0.1) snprintf(b, cap, "< 0.1 %%");
    else snprintf(b, cap, (p > 0 && p < 1) || (p > 99 && p < 100) ? "%.1f %%" : "%.0f %%", p > 99.9 && p < 100 ? 99.9 : p);
}

/* one row: a name, the wall's area split into all / some / none, and the numbers */
static void row(float x, float y, float w, const char *name, bool mono, double full, double none, double area, const char *right)
{
    float nw = fminf(230, w * 0.28f), rw = fminf(330, w * 0.36f), bx = x + nw, bw = w - nw - rw - 14;
    ui_text_clip(mono ? F_MONO_MED : F_MED, 13, name, x, y + 6, nw - 10, TH.text);
    if (area > 0) {
        float a = (float)(full / area) * bw, c = (float)(none / area) * bw;
        ui_rect((Rectangle){ bx, y + 7, bw, 14 }, 0, layercheck_color(1, 2));
        ui_rect((Rectangle){ bx, y + 7, a, 14 }, 0, layercheck_color(1, 1));
        ui_rect((Rectangle){ bx + bw - c, y + 7, c, 14 }, 0, layercheck_color(0, 1));
    }
    ui_text_clip(F_REG, 12.5f, right, bx + bw + 14, y + 6, rw, TH.text2);
}

static void key(float *x, float y, Color c, const char *t)
{
    ui_rect((Rectangle){ *x, y + 3, 12, 12 }, 2, c);
    ui_text(F_REG, 12, t, *x + 18, y + 1, TH.text3);
    *x += 18 + ui_text_w(F_REG, 12, t) + 18;
}

float layercheck_section(Case *c, float x, float y, float w)
{
    float y0 = y;
    if (c->region[0]) return 0;
    const char *why = NULL;
    const LayerCheck *r = layercheck_get(c, &why);
    stlmesh_two_d(c);                                      /* (the STL mesher's page on this case) */
    if (!STLP.loaded && (!r || r->asked < 1)) return 0;    /* a mesh made another way, without layers: nothing to check */
    y += section_head(x, y, w, "Prism layer check", "The [[prism-layers]] that really stand on each wall face, counted in the mesh itself: where they run on, "
                                                     "where they stop, and why.");
    if (!r) {
        ui_text(F_REG, 13, why ? why : "Counting the layers ...", x, y, TH.text3);
        return y + 34 - y0;
    }
    if (r->asked < 1) {
        ui_text_wrap(F_REG, 13, "There are no prism layers on the walls. The STL mesher's Mesh settings grow them (Prism layers on the walls).",
                     (Rectangle){ x, y, w, 60 }, 19, TH.text3, true);
        return y + 44 - y0;
    }
    /* the settings the layers were made with: the STL mesher's, if this is its mesh (what the log asked for is still set) */
    MeshCfg m = { 0 }; double h = 0; bool even = false;
    bool mine = r->askedKnown && stlmesh_improve_cfg(c, &m, &h, &even) && m.prism && m.layers > 0, same = mine && m.layers == r->asked;
    LcStack s = { 0 };
    if (same) lc_stack(&m, &s);

    char v[4][48], sub[4][64], a[32];
    snprintf(v[0], 48, "%.1f of %d", r->grown, r->asked); snprintf(sub[0], 64, r->askedKnown ? "average over the walls" : "the most on any wall: %d", r->asked);
    pct_txt(v[1], 48, r->full, r->area); snprintf(sub[1], 64, "of the wall's area");
    pct_txt(v[2], 48, r->none, r->area); snprintf(sub[2], 64, "of the wall's area");
    len_txt(v[3], 48, r->firstMed); len_txt(a, sizeof a, r->firstMax); pl_fmt_ui(sub[3], 64, "median; the thickest %s", a);
    static const char *const T[4] = { "Layers standing", "Wall with every layer", "Wall with none", "Cell on the wall" };
    static const char *const I[4] = { ICON_LAYERS, ICON_CIRCLE_CHECK, ICON_TRIANGLE_ALERT, ICON_GAUGE };
    float gap = 12, tw = (w - 3 * gap) / 4;
    for (int k = 0; k < 4; k++) stat_tile((Rectangle){ x + k * (tw + gap), y, tw, 86 }, I[k], T[k], v[k], sub[k]);
    y += 86 + 14;

    /* the verdict */
    int ly = lc_why(r, same ? &s : NULL);
    char d[1100], first[32], cell[32]; const char *t; int kind = TOAST_WARN;
    len_txt(first, sizeof first, s.first * s.h); len_txt(cell, sizeof cell, s.h);
    if (ly == LY_NONE) {
        t = "The layers run on"; kind = TOAST_OK;
        snprintf(d, sizeof d, "Every layer asked for stands on %s of the wall.", v[1]);
    } else if (r->full >= 0.8 * r->area && r->none <= 0.02 * r->area && lc_round_corners(r) < 0.7) {
        char cs[24]; pct_txt(cs, sizeof cs, r->place[LC_CORNER].full, r->place[LC_CORNER].area);
        t = "The layers stop at the corners";
        pl_fmt_ui(d, sizeof d, "Every layer asked for stands on %s of the wall, but on only %s of it at the sharp corners: they thin out and end there instead of "
                  "running on round the part. %s", v[1], cs, same && m.layerWrap ? "Fewer, thicker layers carry further round; Tune the layers tries that."
                  : "snappyHexMesh stops a layer where the wall turns sharply and gives up the whole stack where one layer fails. Grown one at a time and "
                    "wrapped round the edges they carry on; Tune the layers does that.");
    } else if (r->full >= 0.8 * r->area && r->none <= 0.02 * r->area) {
        t = "The layers run on nearly everywhere"; kind = TOAST_INFO;
        snprintf(d, sizeof d, "Every layer asked for stands on %s of the wall and %s has none. The rest thins out %s.", v[1], v[2],
                 ly == LY_STEPS ? "mostly where the surface cells change size (Even surface cells under the layers closes those, for more cells)"
                 : ly == LY_SHAPE ? "mostly at corners and openings, where snappyHexMesh tapers the layers off" : "here and there");
    } else if (ly == LY_THIN) {
        t = "The first layer is too thin for its cells";
        char fl[64]; static char lp[PL_PATH], what[48]; static long n; static const LayerCheck *of; static long long ofSig;
        if (of != r || ofSig != L.sig) {                   /* snappy's own words, once per mesh */
            of = r; ofSig = L.sig;
            pl_join(lp, sizeof lp, c->s.path, "log.snappyLayers");
            char *log = pl_read_file(lp, NULL); n = lc_log_first_try(log, what, sizeof what); free(log);
        }
        snprintf(fl, sizeof fl, "%.2g %%", 100 * s.first);
        pl_fmt_ui(d, sizeof d, "%d layers growing by %.3g from an outer one %.0f %% of the wall cell start at %s of it (%s on a %s cell). Cells "
                          "that flat fail snappyHexMesh's quality checks, and it takes the layers off there",
                          m.layers, m.stretch, 100 * s.first * pow(m.stretch, m.layers - 1), fl, first, cell);
        size_t k = strlen(d);
        if (n > 0) pl_fmt_ui(d + k, sizeof d - k, " (at its first try %ld faces failed the %s check)", n, what);
        k = strlen(d);
        pl_fmt_ui(d + k, sizeof d - k, ". Each place that fails also thins the layers on the faces around it, so a scatter of them leaves hardly any "
                          "wall with the whole stack. From about %.0f %% of the cell they hold.", 100 * s.lim.first);
    } else if (ly == LY_THICK) {
        t = "The stack is thicker than its cells";
        pl_fmt_ui(d, sizeof d, "The layers together are %.2g wall cells thick (the cells %s). Over about %.2g they fold at bends, and snappyHexMesh takes "
                  "them off there and around it.", s.stack, cell, s.lim.stack);
    } else if (ly == LY_STEPS) {
        t = "The layers break where the cells change size";
        pl_fmt_ui(d, sizeof d, "snappyHexMesh sizes each layer to the cell under it, so where the surface cells halve the stacks beside each other don't meet. "
                  "Even surface cells under the layers (Mesh settings) makes the walls' cells one size; it takes more cells.");
    } else if (ly == LY_SHAPE) {
        t = "The layers stop at corners and openings";
        snprintf(d, sizeof d, "Most of the wall without its whole stack is at sharp corners or next to openings, where snappyHexMesh tapers the layers off. "
                 "Some of that is normal; finer cells there keep it narrow.");
    } else {
        t = "Layers are missing";
        snprintf(d, sizeof d, same ? "The stack suits its cells and the gaps aren't tied to corners, openings or size steps. Improve the mesh tries other changes one by one."
                 : "The STL mesher's settings have changed since this mesh, or it was made another way, so the check can't say which setting did it.");
    }
    float ch = callout_height(w, t, d);
    callout((Rectangle){ x, y, w, ch }, kind, kind == TOAST_OK ? ICON_CIRCLE_CHECK : ICON_TRIANGLE_ALERT, t, d);
    y += ch + 12;

    /* what to do, and where to look */
    float bx = x;
    MeshCfg fix = m;
    fix.layerWrap = true;                                  /* one at a time, round the corners */
    if (mine) bx += tune_button(c, "lc-tune", bx, y, &m, 34, kind == TOAST_WARN);
    if (same && (ly == LY_THIN || ly == LY_THICK) && lc_fix(&fix, h)) {
        char lab[96]; snprintf(lab, sizeof lab, "Grow %d layer%s at %.3g instead", fix.layers, fix.layers == 1 ? "" : "s", fix.stretch);
        float bw = ui_button_width(ICON_LAYERS, lab);
        ui_disable(A.cj->active || meshimp_busy(c->s.path));
        if (ui_button(ui_id("lc-fix"), (Rectangle){ bx, y, bw, 34 }, ICON_LAYERS, lab, BTN_SECONDARY)) {
            if (fix.evenLayers < 0) fix.evenLayers = even ? 1 : 0;   /* the cells as they are: the mesh before the layers still fits */
            A.meshTab = 3;
            if (!stlmesh_improve_pass(c, &fix, true)) ui_toast(TOAST_INFO, "The new layers are set: Generate makes them");
        }
        ui_disable(false);
        LcStack q; lc_stack(&fix, &q);
        char f2[32], tip[400]; len_txt(f2, sizeof f2, q.first * q.h);
        pl_fmt_ui(tip, sizeof tip, "Sets %d layers growing by %.3g from %s, %.2g wall cells thick, and redoes the layers on the mesh kept from before them. "
                  "For a thinner first layer than that the wall cells have to be smaller (Minimum surface size).", fix.layers, fix.stretch, f2, q.stack);
        ui_tooltip((Rectangle){ bx, y, bw, 34 }, tip);
        bx += bw + 10;
    }
    static const char *const SHOW[2] = { "Show on the walls", "Show in the cross section" };
    for (int k = 0; k < 2; k++) {
        float bw = ui_button_width(ICON_EYE, SHOW[k]);
        if (bx + bw > x + w) { bx = x; y += 42; }
        if (ui_button(ui_idn(ui_id("lc-show"), k), (Rectangle){ bx, y, bw, 34 }, ICON_EYE, SHOW[k], BTN_SECONDARY)) page_case_show_layers(c, k == 0);
        bx += bw + 10;
    }
    y += 34 + 18;

    /* the y+ these wall cells give, against what the setup wants */
    const YplusNow *yp = yplus_now(c);
    if (yp && yp->onMesh) {
        char yl[400]; int off = yplus_line(yp, yl, sizeof yl);
        ui_icon(off ? ICON_TRIANGLE_ALERT : ICON_CIRCLE_CHECK, x + 10, y + 10, 16, off ? TH.warn : TH.ok);
        y += fmaxf(24, ui_text_wrap(F_REG, 13.5f, yl, (Rectangle){ x + 28, y, w - 28, 60 }, 20, TH.text2, true)) + 12;
        y += yplus_table(yp, x, y, w) + 8;
    }

    /* the tables */
    float kx = x;
    key(&kx, y, layercheck_color(1, 1), "every layer"); key(&kx, y, layercheck_color(1, 2), "some"); key(&kx, y, layercheck_color(0, 1), "none");
    y += 28;
    char rt[160], p1[24], p2[24];
    ui_text(F_SEMI, 13, ui_cap("By kind of place"), x, y, head_color()); y += 24;
    for (int k = 0; k < LC__PLACES; k++) {
        const LcPlace *q = &r->place[k];
        if (!(q->area > 0)) continue;
        pct_txt(p1, sizeof p1, q->area, r->area); pct_txt(p2, sizeof p2, q->none, q->area);
        pl_fmt_ui(rt, sizeof rt, "%.1f layers  ·  %s bare  ·  %s of the wall", q->grown / q->area, p2, p1);
        row(x, y, w, LC_PLACE[k], false, q->full, q->none, q->area, rt);
        y += 28;
    }
    y += 10;
    ui_text(F_SEMI, 13, ui_cap("By wall"), x, y, head_color()); y += 24;
    for (int k = 0; k < r->nPatch; k++) {
        const LcPatch *q = &r->p[k];
        if (!ui_culled(y, y + 28)) {
            len_txt(a, sizeof a, q->firstMed); pct_txt(p2, sizeof p2, q->none, q->area);
            pl_fmt_ui(rt, sizeof rt, "%.1f of %d layers  ·  %s bare  ·  first cell %s", q->grown, q->asked, p2, a);
            row(x, y, w, q->name, true, q->full, q->none, q->area, rt);
        }
        y += 28;
    }
    y += 8;
    if (r->source == LC_SRC_SHAPE)
        y += ui_text_wrap(F_REG, 12.5f, "This mesh doesn't say which of its cells are layers: they are told by their shape here (flat cells on the wall, growing away from it).",
                          (Rectangle){ x, y, w, 60 }, 18, TH.text3, true) + 10;
    return y + 8 - y0;
}
