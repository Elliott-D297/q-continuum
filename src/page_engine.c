/* page_engine.c -- the engine cylinder on the pages (docs/ENGINE_PLAN.md steps E1, E2): the form over engine.ini that makes the
 * cylinder's mesh on Mesh > Block builder (page_blocks.c draws the preview and writes the file), and the New case card that
 * makes a case of it. The mesh is engmesh.c, its motored run engcase.c. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "engcase.h"

/* a number shown in the form's unit (`per` of them to the SI unit) */
static bool row(const char *id, float x, float *y, float w, const char *label, const char *unit, double per, double *v, double lo, double hi, const char *hint)
{
    double shown = *v * per;
    bool set = blocks_num_row(id, x, *y, 190, fminf(190, w - 190), label, unit, &shown, lo, hi);
    if (hint) ui_tooltip((Rectangle){ x, *y, 182, 32 }, hint);
    if (set) *v = shown / per;
    *y += 38;
    return set;
}

static bool pick(const char *id, float x, float *y, float w, const char *label, const char **items, int n, int *sel, const char *hint)
{
    ui_text_clip(F_REG, 13, label, x, *y + 9, 182, TH.text2);
    if (hint) ui_tooltip((Rectangle){ x, *y, 182, 32 }, hint);
    int was = *sel;
    ui_segmented(ui_id(id), (Rectangle){ x + 190, *y, fminf(300, w - 190), 32 }, items, n, sel);
    *y += 38;
    return *sel != was;
}

static float head(float x, float y, const char *t) { ui_text(F_SEMI, 13.5f, ui_cap(t), x, y + 6, TH.text); return 30; }

static void hours(double h, char *out, size_t cap)
{
    if (h < 1.0 / 60) snprintf(out, cap, "under a minute");
    else if (h < 1.5) snprintf(out, cap, "about %.0f minutes", ceil(h * 60));
    else if (h < 72) snprintf(out, cap, "about %.0f hours", h);
    else snprintf(out, cap, "about %.0f days", h / 24);
}

/* what stops this engine being meshed, and what is worth knowing; false: it can't be */
bool engine_mesh_ok(const EngineDef *e, char *out, size_t cap)
{
    EngineDef t = *e; EngMeshInfo in; int notes = 0;
    t.study = ES_MOTORED;                                                  /* the spark isn't the mesh's business */
    if (eng_check(&t, out, (int)cap, &notes)) return false;
    char why[400] = "";
    if (eng_mesh_info(e, &in, why, sizeof why)) return true;
    pl_strlcpy(out, why, cap);
    return false;
}

/* the finished (or running) motored run against p V^k, read again every 2 s; false: nothing to compare */
static bool motored_result(Case *c, char *out, size_t cap)
{
    static struct { char path[PL_PATH]; double next; bool ok; EngMotoredCheck r; EngineDef e; } M;
    if (strcmp(M.path, c->s.path) || GetTime() >= M.next) {
        pl_strlcpy(M.path, c->s.path, sizeof M.path); M.next = GetTime() + 2;
        char ini[PL_PATH], res[PL_PATH]; eng_ini_path(c->s.path, ini, sizeof ini); pl_join(res, sizeof res, c->s.path, "postProcessing/cylinder");
        /* sizes written since the run began: its results are another engine's */
        M.ok = eng_load(c->s.path, &M.e) && M.e.study == ES_MOTORED && pl_is_dir(res) && pl_mtime(res) >= pl_mtime(ini) && eng_motored_check(c->s.path, &M.e, &M.r);
    }
    if (!M.ok) return false;
    bool done = M.r.lastDeg >= M.e.end - 0.5;
    pl_fmt_ui(out, cap, "The run %s %.0f°: highest pressure %.2f bar at %.1f°. Its pressure is within %.2f %% of p V^k (furthest off at %.0f°).",
              done ? "reached" : "so far, to", M.r.lastDeg, M.r.pMax / 1e5, M.r.pMaxDeg, fmax(0.01, fabs(M.r.worst) * 100), M.r.worstDeg);
    return true;
}

void engine_mesh_steps(const char *casePath, Job *j)
{
    char p[PL_PATH]; pl_join(p, sizeof p, casePath, ENC_ZONES_DICT);
    if (pl_is_file(p)) job_add(j, "topoSet-engine", "topoSet: the planes the piston moves", "topoSet -dict " ENC_ZONES_DICT, "log.topoSet.engine", false);
}

float engine_form(Case *c, EngineDef *e, float x, float y, float w, bool *changed)
{
    float y0 = y; bool ch = false, runs = eng_case_runs(c->s.path);
    ui_text(F_SEMI, 16, "Engine cylinder", x, y, TH.text); y += 26;
    y += ui_text_wrap(F_REG, 13, "The gas in one cylinder with the valves shut, at the crank angle the run starts from. The sizes are kept in engine.ini.", (Rectangle){ x, y, w, 60 }, 19, TH.text3, true) + 8;
    char done[300];
    if (runs && motored_result(c, done, sizeof done)) y += ui_text_wrap(F_REG, 13, done, (Rectangle){ x, y, w, 80 }, 19, TH.ok, true) + 8;
    float b1 = ui_button_width(NULL, "2.0 L petrol car"), b2 = ui_button_width(NULL, "Cummins X15 on H2");
    int preset = 0;
    if (ui_button(ui_id("en-car"), (Rectangle){ x, y, b1, 32 }, NULL, "2.0 L petrol car", BTN_GHOST)) preset = 1;
    if (ui_button(ui_id("en-x15"), (Rectangle){ x + b1 + 8, y, b2, 32 }, NULL, "Cummins X15 on H2", BTN_GHOST)) preset = 2;
    if (preset) {
        EngMeshKind mesh = e->mesh; double cell = e->cell; EngStudy study = e->study;
        if (preset == 1) eng_defaults(e); else eng_preset_x15_h2(e);
        e->mesh = mesh; e->cell = cell; e->study = study; ch = true;
    }
    y += 38;
    y += head(x, y, "The engine");
    ch |= row("en-bore", x, &y, w, "Bore", "mm", 1e3, &e->bore, 1, 2000, "The cylinder's diameter");
    ch |= row("en-stroke", x, &y, w, "Stroke", "mm", 1e3, &e->stroke, 1, 4000, "How far the piston moves from top to bottom");
    ch |= row("en-rod", x, &y, w, "Connecting rod", "mm", 1e3, &e->rod, 1, 8000, "Its length between the centres of its two ends");
    ch |= row("en-cr", x, &y, w, "Compression ratio", "", 1, &e->cr, 1.1, 40, "Volume at the bottom of the stroke over volume at the top. It sets the gap left above the piston");
    static const char *CROWN[] = { "Flat", "Bowl" }, *KIND[] = { "2-D section", "Full 3-D" };
    int s = e->crown;
    if (pick("en-crown", x, &y, w, "Piston crown", CROWN, 2, &s, "Flat, or with a round bowl in the middle. A bowl takes its volume from the gap, so the compression ratio stays")) { e->crown = s; ch = true; }
    if (e->crown == ECROWN_BOWL) {
        ch |= row("en-bowld", x, &y, w, "Bowl diameter", "mm", 1e3, &e->bowlDia, 0.5, 2000, NULL);
        ch |= row("en-bowlh", x, &y, w, "Bowl depth", "mm", 1e3, &e->bowlDepth, 0.1, 500, NULL);
    }
    y += head(x, y, "The part of the cycle");
    ch |= row("en-start", x, &y, w, "Starts at", "° crank", 1, &e->start, e->ivc, e->evo, "0 is the piston at the top as the charge fires; negative is before it. The mesh is made with the piston here");
    ch |= row("en-end", x, &y, w, "Ends at", "° crank", 1, &e->end, e->ivc, e->evo, NULL);
    ch |= row("en-rpm", x, &y, w, "Engine speed", "rpm", 1, &e->rpm, 1, 30000, NULL);
    if (runs) {
        y += head(x, y, "The gas");
        char at[140]; snprintf(at, sizeof at, "In the cylinder as the inlet valve closes, at %g°. The run starts from it squeezed to the start angle", e->ivc);
        ch |= row("en-p", x, &y, w, "Pressure, valve shut", "bar", 1e-5, &e->pIvc, 0.05, 20, at);
        ch |= row("en-t", x, &y, w, "Temperature then", "K", 1, &e->tIvc, 150, 1500, at);
        ch |= row("en-k", x, &y, w, "Heat ratio k", "", 1, &e->k, 1.01, 1.67, "Cp over Cv, the same all through the run: about 1.4 for cold air, 1.35 for a warm petrol mixture");
    }
    y += head(x, y, "The mesh");
    s = e->mesh;
    if (pick("en-mesh", x, &y, w, "Shape", KIND, 2, &s, "2-D: a 5° slice round the axis, thousands of cells, for anything the same all the way round. 3-D: the whole cylinder, for swirl, tumble and LES")) { e->mesh = s; ch = true; }
    ch |= row("en-cell", x, &y, w, "Cell size", "mm", 1e3, &e->cell, ENM_CELL_LO * 1e3, ENM_CELL_HI * 1e3, "The same everywhere: no jumps in size for a flame to cross");
    EngMeshInfo in; char err[1200];
    bool ok = engine_mesh_ok(e, err, sizeof err) && eng_mesh_info(e, &in, err + strlen(err), (int)(sizeof err - strlen(err)));
    double budget = ok ? in.cells : 0;
    if (row("en-budget", x, &y, w, "or at most", "cells", 1, &budget, 100, 1e9, "Type how many cells you can afford: the cell size is worked out")) {
        double c = eng_mesh_cell_for(e, budget);
        if (c > 0) { e->cell = c; ch = true; }
        else ui_toast(TOAST_ERR, "This cylinder can't be meshed with %.0f cells or fewer", budget);
    }
    if (ch) ok = engine_mesh_ok(e, err, sizeof err) && eng_mesh_info(e, &in, err + strlen(err), (int)(sizeof err - strlen(err)));
    y += 4;
    char t[700];
    if (ok) {
        pl_fmt_ui(t, sizeof t, "%.0f cc swept, %.1f cc left at the top, where the crown is %.2f mm from the head.", eng_vd(e) * 1e6, eng_vc(e) * 1e6, eng_clearance(e) * 1e3);
        y += ui_text_wrap(F_REG, 13, t, (Rectangle){ x, y, w, 60 }, 19, TH.text2, true) + 6;
        pl_fmt_ui(t, sizeof t, "%.0f cells, %d between crown and head. They stretch as the piston moves: %.2g mm tall at the start, %.2g mm at the closest, %.2g mm at the furthest.",
                  in.cells, in.nGap, in.hStart * 1e3, in.hMin * 1e3, in.hMax * 1e3);
        y += ui_text_wrap(F_REG, 13, t, (Rectangle){ x, y, w, 80 }, 19, in.hMax > 12 * e->cell || in.hMin < e->cell / 12 ? TH.warn : TH.text2, true) + 6;
        extern int run_procs_for_check(void);
        int np = run_procs_for_check(); if (np < 1) np = 1;
        EngCost q; char hr[48];
        if (runs) {
            double T, pr; eng_motored(e, fmin(fmax(0, e->start), e->end), &T, &pr);
            pl_fmt_ui(t, sizeof t, "With no spark, p V^k gives a highest pressure of %.2f bar, at %.0f K.", pr / 1e5, T);
            y += ui_text_wrap(F_REG, 13, t, (Rectangle){ x, y, w, 60 }, 19, TH.text2, true) + 6;
            eng_motored_cost(e, &in, &q); hours(q.coreHours / np, hr, sizeof hr);
            pl_fmt_ui(t, sizeof t, "The run over %.0f° would take %s on %d core%s (%.0f steps). A rough guide.", e->end - e->start, hr, np, np == 1 ? "" : "s", q.steps);
        } else {
            eng_mesh_cost(e, &in, &q); hours(q.coreHours / np, hr, sizeof hr);
            pl_fmt_ui(t, sizeof t, "A flame run over %.0f° would take %s on %d core%s (%.0f steps). A rough guide from the X15 runs: it can be twice that, or half.",
                      e->end - e->start, hr, np, np == 1 ? "" : "s", q.steps);
        }
        y += ui_text_wrap(F_REG, 13, t, (Rectangle){ x, y, w, 80 }, 19, TH.text3, true) + 6;
        if (err[0]) y += ui_text_wrap(F_REG, 13, err, (Rectangle){ x, y, w, 120 }, 19, TH.warn, true) + 6;
    } else y += ui_text_wrap(F_REG, 13, err, (Rectangle){ x, y, w, 160 }, 19, TH.err, true) + 6;
    y += ui_text_wrap(F_REG, 12.5f, runs ? "Writing sets up the mesh and a motored run: the piston moves, nothing burns, and the walls take no heat. Then press Run. The spark comes in a later step."
                                         : "This case has fields of its own, so only the mesh is made here. New case > Engine cylinder makes one whose piston moves.",
                      (Rectangle){ x, y, w, 60 }, 18, TH.text3, true) + 10;
    if (ch) *changed = true;
    return y - y0;
}

/* ---------------------------------------------------------------- New case > Engine cylinder */
void engine_new_case_card(Rectangle card)
{
    UiId id = ui_id("starter-engine");
    bool hov = ui_hovered(card);
    float h = ui_anim(id, hov ? 1.f : 0.f, 7.f);
    Color cc = TH.cat[1];
    Rectangle r = card;
    if (TH.lcars) { lc_panel(r, cc, h * 0.6f, false); r.x += 16; r.width -= 16; }
    else { ui_rect(r, 12, TH.surface); ui_rect_lines(r, 12, 1, ui_mix(TH.lineSoft, TH.line, h)); }
    ui_icon(ICON_FLAME, r.x + 26, r.y + 28, 18, cc);
    ui_text_clip(F_SEMI, 15, "Engine cylinder", r.x + 46, r.y + 18, r.width - 64, TH.text);
    ui_text_wrap(F_REG, 13, "One cylinder from its bore, stroke and compression ratio, with the piston moving: a 2-D section or full 3-D, flat or bowl.",
                 (Rectangle){ r.x + 18, r.y + 50, r.width - 36, 60 }, 19, TH.text2, true);
    ui_badge(r.x + 18, r.y + r.height - 34, NULL, "rhoPimpleFoam · no spark yet", TH.lcars ? cc : TH.text2, TH.lineSoft);
    ui_register(id, card, "Engine cylinder");
    if (hov) ui_cursor(MOUSE_CURSOR_POINTING_HAND);
    if (!ui_clicked(card)) return;
    char ws[PL_PATH], dst[PL_PATH], err[400], name[64] = "engine";
    pl_expand_home(ws, sizeof ws, A.set.workspace);
    for (int n = 2; n < 1000; n++) { pl_join(dst, sizeof dst, ws, name); if (!pl_exists(dst)) break; snprintf(name, sizeof name, "engine-%d", n); }
    EngineDef e; eng_defaults(&e);
    if (!pl_mkdirs(dst) || !eng_case_write(dst, &e, err, sizeof err)) { ui_toast(TOAST_ERR, "Not made: %s", pl_is_dir(dst) ? err : dst); return; }
    app_rescan_cases(true);
    app_open_case(dst, PG_MESH);
    if (A.cs && !strcmp(A.cs->s.path, dst)) A.meshTab = 5;
    ui_toast(TOAST_OK, "Made %s: put your engine's sizes in, then Write and mesh, then Run", name);
}
