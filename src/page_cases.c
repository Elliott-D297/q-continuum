/* page_cases.c -- case list and "new case from tutorial" */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "app.h"
#include "plume.h"
#include "teachcases.h"
#include "program.h"
#include "progblank.h"

static void fmt_int(char *out, size_t cap, long v)
{
    if (v < 0) { snprintf(out, cap, "-"); return; }
    char tmp[32]; snprintf(tmp, sizeof tmp, "%ld", v);
    int n = (int)strlen(tmp), k = 0;
    char res[48];
    for (int i = 0; i < n; i++) {
        res[k++] = tmp[i];
        if ((n - i - 1) % 3 == 0 && i < n - 1) res[k++] = ',';
    }
    res[k] = 0;
    snprintf(out, cap, "%s", res);
}

static void status_chip(float x, float y, CaseStatus s, bool right, bool program)
{
    const char *t = program && s == CS_NEW ? "Not run yet" : status_name(s);
    Color c = status_color(s);
    if (TH.lcars) {
        float bw = ui_badge_width(NULL, t);
        if (right) x -= bw;
        float pulse = s == CS_RUNNING ? 0.6f + 0.4f * sinf((float)ui_time() * 5) : 1.0f;
        ui_badge(x, y, NULL, t, ui_alpha(c, pulse), BLANK);
        return;
    }
    float w = ui_text_w(F_MED, 12, t) + 24;
    if (right) x -= w;
    ui_rect((Rectangle){ x, y, w, 22 }, 11, ui_alpha(c, 0.14f));
    float pulse = s == CS_RUNNING ? 0.5f + 0.5f * sinf((float)ui_time() * 5) : 1.0f;
    DrawCircleV((Vector2){ x + 10, y + 11 }, 3.5f, ui_alpha(c, pulse));
    ui_text(F_MED, 12, t, x + 18, y + 4, c);
}

/* ============================================================================ case list */
static void case_card(Rectangle r, const CaseSummary *s, int idx)
{
    UiId id = ui_idn(ui_id("case-card"), idx);
    bool hov = ui_hovered(r);
    float h = ui_anim(id, hov ? 1.f : 0.f, 7.f);
    bool other = s->prog != PROG_OPENFOAM;
    Color cc = other ? prog_color(s->prog) : cat_color(s->cat);
    const char *ic = other ? prog_icon(s->prog) : cat_icon(s->cat);
    if (TH.lcars) {
        lc_panel(r, cc, h * 0.6f, false);
        r.x += 16; r.width -= 16;
        ui_icon(ic, r.x + 36, r.y + 36, 20, cc);
    } else {
        if (h > 0.01f) ui_shadow(r, 12, h);
        ui_rect(r, 12, TH.surface);
        ui_rect_lines(r, 12, 1, ui_mix(TH.lineSoft, TH.line, h));
        Rectangle ib = { r.x + 18, r.y + 18, 36, 36 };
        ui_rect(ib, 9, ui_alpha(cc, 0.16f));
        ui_icon(ic, ib.x + 18, ib.y + 18, 18, cc);
    }
    status_chip(r.x + r.width - 16, r.y + 20, s->status, true, s->prog != PROG_OPENFOAM);
    ui_text_clip(F_SEMI, TH.lcars ? 18 : 15.5f, s->name, r.x + 66, r.y + (TH.lcars ? 16 : 17), r.width - 66 - 110, TH.lcars ? cc : TH.text);
    char line[160];
    if (other) pl_fmt_ui(line, sizeof line, "%s%s%s", prog_info(s->prog)->name, s->input[0] ? "  ·  " : "", s->input);
    else pl_fmt_ui(line, sizeof line, "%s%s", s->app[0] ? s->app : "No application set", "  ·  OpenFOAM");
    if (flavour_case_tag(s->path)) { char t2[160]; pl_fmt_ui(t2, sizeof t2, "%s  ·  %s", flavour_case_tag(s->path), line); pl_strlcpy(line, t2, sizeof line); }
    ui_text_clip(F_REG, 13, line, r.x + 66, r.y + 38, r.width - 80, TH.text3);

    char cells[48];
    float y = r.y + 76;
    float mx = r.x + r.width * 0.5f;
    if (other) {
        ui_icon(ICON_FILE_TEXT, r.x + 26, y + 9, 14, TH.text3);
        pl_fmt_ui(line, sizeof line, "%d %s%s", s->nInputs, prog_info(s->prog)->inputWord, s->nInputs == 1 ? "" : "s");
        ui_text_clip(F_REG, 13, line, r.x + 40, y, r.width * 0.5f - 50, TH.text2);
        ui_icon(ICON_BOXES, mx + 8, y + 9, 14, TH.text3);
        pl_fmt_ui(line, sizeof line, s->nTimes ? "%d result%s" : "No results yet", s->nTimes, s->nTimes == 1 ? "" : "s");
        ui_text_clip(F_REG, 13, line, mx + 22, y, r.width * 0.5f - 34, TH.text2);
    } else {
        fmt_int(cells, sizeof cells, s->nCells);
        ui_icon(ICON_GRID_3X3, r.x + 26, y + 9, 14, TH.text3);
        if (s->meshed) snprintf(line, sizeof line, s->nCells >= 0 ? "%s cells" : "Meshed (decomposed)", cells);
        else snprintf(line, sizeof line, "No mesh yet");
        ui_text(F_REG, 13, line, r.x + 40, y, TH.text2);
        ui_icon(ICON_CLOCK, mx + 8, y + 9, 14, TH.text3);
        if (s->latest[0]) snprintf(line, sizeof line, "t = %s of %g", s->latest, s->endTime);
        else snprintf(line, sizeof line, "End time %g", s->endTime);
        ui_text_clip(F_REG, 13, line, mx + 22, y, r.width * 0.5f - 34, TH.text2);
    }

    ui_divider(r.x + 18, r.y + r.height - 42, r.width - 36);
    char ago[48]; pl_time_ago(ago, sizeof ago, s->activity);
    char ws[PL_PATH]; pl_expand_home(ws, sizeof ws, A.set.workspace);
    const char *shown = pl_starts_with(s->path, ws) ? s->path + strlen(ws) + 1 : s->path;
    ui_text_clip(F_REG, 12.5f, shown, r.x + 18, r.y + r.height - 30, r.width - 36 - ui_text_w(F_REG, 12.5f, ago) - 16, TH.text3);
    ui_text(F_REG, 12.5f, ago, r.x + r.width - 18 - ui_text_w(F_REG, 12.5f, ago), r.y + r.height - 30, TH.text3);
    Rectangle del = { r.x + r.width - 46, r.y + 44, 30, 30 };
    bool delClicked = false;
    Rectangle dup = { del.x - 34, del.y, 30, 30 };
    bool dupClicked = false;
    if (hov) {                                                  /* delete: only while hovering, never by a stray click on the card */
        delClicked = ui_button(ui_idn(ui_id("case-del"), idx), del, ICON_TRASH_2, NULL, BTN_ICON);
        ui_tooltip(del, "Delete this case...");
        if (s->prog == PROG_OPENFOAM) {
            dupClicked = ui_button(ui_idn(ui_id("case-dup"), idx), dup, ICON_COPY, NULL, BTN_ICON);
            ui_tooltip(dup, "Duplicate: its setup and mesh, without results");
        }
    }
    bool onBtn = ui_hovered(del) || (s->prog == PROG_OPENFOAM && ui_hovered(dup));
    if (delClicked) app_ask_delete_case(s->path);
    else if (dupClicked) app_duplicate_case(s->path);
    else if (ui_clicked(r) && !onBtn) app_open_case(s->path, PG_OVERVIEW);
    if (hov && !onBtn) ui_cursor(MOUSE_CURSOR_POINTING_HAND);
}

static bool cat_matches(const CaseSummary *s)
{
    if (A.catFilter > 0 && s->prog != A.catFilter - 1) return false;
    if (s->prog != PROG_OPENFOAM || A.catFilter != 1 || A.physFilter == 0) return true;
    if (A.physFilter == 4) return s->cat == CAT_COMP || s->cat == CAT_OTHER;
    return (int)s->cat == A.physFilter - 1;
}

void page_cases(Rectangle r)
{
    app_rescan_cases(false);
    UiScroll *sc = &A.scr[0];
    float top = ui_scroll_begin(sc, r);
    float x = r.x + PAGE_PAD, w = r.width - 2 * PAGE_PAD;
    float y = top + 30;

    char ws[PL_PATH]; pl_expand_home(ws, sizeof ws, A.set.workspace);
    char sub[PL_PATH + 400];
    pl_fmt_ui(sub, sizeof sub, "OpenFOAM cases in %s, and the projects of the other programs (DEME, CalculiX, MOOSE, code_aster, "
             "code_saturne, Elmer, SPARTA, Chrono) found there and in your home folder. Open one to set it up, run it and watch it.", ws);
    float bw1 = ui_button_width(ICON_FOLDER_PLUS, "New case"), bw2 = ui_button_width(ICON_FOLDER_OPEN, "Open folder");
    float bw3 = ui_button_width(ICON_BOX, "Mesh a part"), bw4 = ui_button_width(ICON_GRID_3X3, "Import a mesh");
    float hh = page_header(x, y, w - bw1 - bw2 - bw3 - bw4 - 50, "Cases", sub);
    if (ui_button(ui_id("cases-stl"), (Rectangle){ x + w - bw1 - bw2 - bw3 - 20, y + 2, bw3, 36 }, ICON_BOX, "Mesh a part", BTN_SECONDARY)) stlmesh_new_case();
    if (ui_button(ui_id("cases-import"), (Rectangle){ x + w - bw1 - bw2 - bw3 - bw4 - 30, y + 2, bw4, 36 }, ICON_GRID_3X3, "Import a mesh", BTN_SECONDARY))
        salome_import_new_case();
    if (ui_button(ui_id("cases-new"), (Rectangle){ x + w - bw1, y + 2, bw1, 36 }, ICON_FOLDER_PLUS, "New case", BTN_PRIMARY)) app_go(PG_NEW);
    if (ui_button(ui_id("cases-open"), (Rectangle){ x + w - bw1 - bw2 - 10, y + 2, bw2, 36 }, ICON_FOLDER_OPEN, "Open folder", BTN_SECONDARY)) {
        A.modal = MD_OPEN_FOLDER; A.mText[0] = 0; A.mErr[0] = 0;
    }
    y += hh;

    if (!env_active(&A.env, &A.set)) {
        const char *msg = "Q-Continuum looks for OpenFOAM in /usr/lib/openfoam. Install v2606 with the commands in Settings, "
                          "or point Settings at another etc/bashrc.";
        float ch = callout_height(w, "OpenFOAM is not installed", msg);
        callout((Rectangle){ x, y, w, ch }, TOAST_WARN, ICON_TRIANGLE_ALERT, "OpenFOAM is not installed", msg);
        Rectangle b = { x + w - 150, y + 12, 136, 30 };
        if (ui_button(ui_id("cases-setup"), b, ICON_SETTINGS, "Open Settings", BTN_SECONDARY)) app_go(PG_SETTINGS);
        y += ch + 20;
    }

    ui_input(ui_id("cases-search"), (Rectangle){ x, y, 300, 36 }, A.search, sizeof A.search, "Search cases", INPUT_LIVE | INPUT_SEARCH);
    /* a pill per program that has projects here (and always OpenFOAM) */
    {
        int count[PROG_COUNT] = { 0 };
        for (int i = 0; i < A.nList; i++) if (A.list[i].prog >= 0 && A.list[i].prog < PROG_COUNT) count[A.list[i].prog]++;
        float px = x + 316;
        for (int k = -1; k < PROG_COUNT; k++) {
            if (k > 0 && !count[k] && A.catFilter != k + 1) continue;
            char lab[64];
            if (k < 0) pl_fmt_ui(lab, sizeof lab, "All  %d", A.nList);
            else pl_fmt_ui(lab, sizeof lab, "%s  %d", prog_info(k)->name, count[k]);
            float pw = ui_text_w(F_MED, 13, lab) + (k < 0 ? 28 : 46);
            if (px + pw > x + w) { px = x + 316; y += 42; }
            Rectangle pr = { px, y + 2, pw, 32 };
            bool on = A.catFilter == k + 1, hov = ui_hovered(pr);
            if (hov) ui_cursor(MOUSE_CURSOR_POINTING_HAND);
            Color pc = k < 0 ? TH.accent : (k == PROG_OPENFOAM ? TH.accent : prog_color(k));
            ui_rect(pr, 16, on ? pc : hov ? TH.hover : TH.surface);
            if (!on) ui_rect_lines(pr, 16, 1, TH.lineSoft);
            if (k >= 0) ui_icon(k == PROG_OPENFOAM ? ICON_DROPLETS : prog_icon(k), px + 18, y + 18, 14, on ? TH.textOnAccent : pc);
            ui_text(F_MED, 13, lab, px + (k < 0 ? 14 : 32), y + 9, on ? TH.textOnAccent : TH.text2);
            char rid[48]; pl_fmt_ui(rid, sizeof rid, "cases-prog:%s", k < 0 ? "all" : prog_info(k)->key);
            ui_register(ui_id(rid), pr, lab);
            if (ui_clicked(pr)) { A.catFilter = k + 1; A.physFilter = 0; }
            px += pw + 8;
        }
    }
    y += 50;
    if (A.catFilter == 1) {                                     /* OpenFOAM: by physics too */
        static const char *cats[] = { "All physics", "Incompressible", "Heat transfer", "Multiphase", "Other" };
        ui_segmented(ui_id("cases-cat"), (Rectangle){ x, y, fminf(620, w), 34 }, cats, 5, &A.physFilter);
        y += 48;
    }
    y += 6;

    /* nothing at all: say what to do first */
    if (A.nList == 0) {
        Rectangle e = { x, y, w, 230 };
        ui_rect(e, 14, TH.surface);
        ui_rect_lines(e, 14, 1, TH.lineSoft);
        ui_icon(ICON_FOLDER_OPEN, e.x + e.width / 2, e.y + 56, 34, TH.text3);
        ui_text_center(F_SEMI, 17, ui_cap_words("No cases here yet"), (Rectangle){ e.x, e.y + 86, e.width, 24 }, TH.text);
        float dw = fminf(560, e.width - 40);
        /* bug hunt 2026-11-01: a cases folder that doesn't exist (moved, a typo in Settings) looked just like an empty one */
        char wsx[PL_PATH]; pl_expand_home(wsx, sizeof wsx, A.set.workspace);
        const char *msg = pl_is_dir(wsx) ? "Start from an OpenFOAM tutorial (the lid-driven cavity is a good first case) or a starter for DEME, "
                                           "CalculiX, MOOSE, Elmer, SPARTA or code_aster, or open a folder you already have."
                                         : TextFormat("The cases folder %s doesn't exist (Settings > Workspace): it is made with the first new case, "
                                                      "or pick another one in Settings.", wsx);
        ui_text_wrap(F_REG, 13.5f, msg, (Rectangle){ e.x + (e.width - dw) / 2, e.y + 118, dw, 60 }, 20, pl_is_dir(wsx) ? TH.text2 : TH.warn, true);
        float b1 = ui_button_width(ICON_LIBRARY, "Start a new case"), b2 = ui_button_width(ICON_FOLDER_OPEN, "Open a case folder");
        float bx = e.x + (e.width - b1 - b2 - 12) / 2;
        if (ui_button(ui_id("empty-new"), (Rectangle){ bx, e.y + 168, b1, 36 }, ICON_LIBRARY, "Start a new case", BTN_PRIMARY)) app_go(PG_NEW);
        if (ui_button(ui_id("empty-open"), (Rectangle){ bx + b1 + 12, e.y + 168, b2, 36 }, ICON_FOLDER_OPEN, "Open a case folder", BTN_SECONDARY)) {
            A.modal = MD_OPEN_FOLDER; A.mText[0] = 0; A.mErr[0] = 0;
        }
        y += 250;
    }

    int shown = 0;
    float gap = 18, minW = 330;
    int cols = (int)((w + gap) / (minW + gap));
    if (cols < 1) cols = 1;
    float cw = (w - gap * (cols - 1)) / cols, ch = 152;
    for (int i = 0; i < A.nList; i++) {
        const CaseSummary *s = &A.list[i];
        if (!cat_matches(s)) continue;
        if (A.search[0] && !pl_contains_ci(s->name, A.search) && !pl_contains_ci(s->app, A.search) && !pl_contains_ci(s->path, A.search) &&
            !pl_contains_ci(s->input, A.search)) continue;
        int col = shown % cols, row = shown / cols;
        Rectangle cr = { x + col * (cw + gap), y + row * (ch + gap), cw, ch };
        if (cr.y + ch > r.y && cr.y < r.y + r.height) case_card(cr, s, i);
        shown++;
    }
    int rows = (shown + cols - 1) / cols;
    y += rows * (ch + gap);

    if (shown == 0 && A.nList) {                          /* cases exist, none match */
        Rectangle e = { x, y, w, 194 };
        ui_rect(e, 14, TH.surface);
        ui_rect_lines(e, 14, 1, TH.lineSoft);
        ui_icon(ICON_SEARCH, e.x + e.width / 2, e.y + 50, 30, TH.text3);
        ui_text_center(F_SEMI, 17, ui_cap_words("No cases match"), (Rectangle){ e.x, e.y + 78, e.width, 24 }, TH.text);
        ui_text_center(F_REG, 13.5f, "Try another search or category.", (Rectangle){ e.x, e.y + 108, e.width, 22 }, TH.text2);
        float bw = ui_button_width(ICON_X, "Show all cases");
        if (ui_button(ui_id("cases-clear"), (Rectangle){ e.x + (e.width - bw) / 2, e.y + 140, bw, 34 }, ICON_X, "Show all cases", BTN_SECONDARY)) {
            A.search[0] = 0; A.catFilter = 0; A.physFilter = 0;
        }
        y += 214;
    }
    ui_scroll_end(sc, y - top + 40);
}

/* ============================================================================ new case */
/* W8 (workflow plan): each starter says what it teaches and the answer to expect; the case made from it keeps both in
   .qc-starter (Overview and Results show them) */
typedef struct { const char *suffix[3]; const char *title; const char *desc; const char *learn; const char *expect; } Starter;
static const Starter STARTERS[] = {
    { { "incompressible/icoFoam/cavity/cavity", "incompressibleFluid/cavity", NULL }, "Lid-driven cavity",
      "A moving lid drives a laminar vortex in a square box. The classic first case.",
      "how a moving wall drives a flow, a transient laminar solver (PISO) and how the Courant number sets the time step",
      "Re = U L / nu = 1 x 0.1 / 0.01 = 10: one vortex, a little towards the moving lid, steady after about 0.3 s. For Re 100 set nu to 0.001 "
      "(Physics): the vortex centre then sits at about (0.62, 0.74) of the box, as Ghia, Ghia and Shin (1982) measured." },
    { { "incompressible/simpleFoam/pitzDaily", "incompressibleFluid/pitzDailySteady", NULL }, "Backward-facing step",
      "Steady turbulent flow over a step, solved with the k-epsilon model.",
      "steady RANS (k-epsilon) with wall functions, and judging convergence by the residuals and the numbers settling",
      "A recirculation zone behind the 25.4 mm step; the flow reattaches roughly 6 to 7 step heights downstream (Pitz and Daily's experiment, "
      "1983: about 7; k-epsilon reattaches a little early). simpleFoam converges in about 300 iterations." },
    { { "heatTransfer/buoyantSimpleFoam/buoyantCavity", "fluid/buoyantCavity", NULL }, "Heated cavity",
      "Natural convection in a tall cavity between a hot and a cold wall.",
      "natural convection: buoyancy, the Rayleigh number and heat through walls",
      "A thin rising layer on the hot wall, a falling one on the cold wall and a stratified core; the tutorial's validation data (Betts and "
      "Bokhari's measurements) gives the mean temperature across the cavity to compare with." },
    { { "heatTransfer/buoyantSimpleFoam/hotRadiationRoom", "fluid/hotRadiationRoom", NULL }, "Radiating room, P1",
      "A hot box heats a room by convection and thermal radiation, using the P1 model.",
      "thermal radiation (the P1 model) working alongside convection",
      "The walls facing the box warm by radiation as well as the rising plume; P1 is cheap and smooth but blurs shadows: compare with the fvDOM room." },
    { { "heatTransfer/buoyantSimpleFoam/hotRadiationRoomFvDOM", "fluid/hotRadiationRoomFvDOM", NULL }, "Radiating room, fvDOM",
      "The same room with discrete-ordinates radiation: one transport equation per ray direction.",
      "discrete-ordinates radiation: one equation per ray direction, sharper than P1 at a higher cost",
      "The wall temperatures against the P1 room's: fvDOM resolves the shadows behind the box that P1 smears out." },
    { { "multiphase/interFoam/laminar/damBreak/damBreak", "incompressibleVoF/damBreakLaminar/damBreak", NULL }, "Dam break",
      "A water column collapses under gravity, tracked with the volume-of-fluid method.",
      "two-phase flow with a free surface (volume of fluid), alpha.water and the interface Courant number",
      "The column collapses, the surge runs along the floor, hits the obstacle and splashes over it. alpha.water should stay between 0 and 1 with a "
      "sharp interface, and the interface Courant number under 1." },
};
#define N_STARTERS ((int)(sizeof STARTERS / sizeof STARTERS[0]))

static void ensure_tutorials(void)
{
    if (A.tutScanned) return;
    char dir[PL_PATH]; env_tutorials_dir(&A.env, &A.set, dir, sizeof dir);
    const char *over = getenv("QC_TUTORIALS");
    if (over && *over) pl_strlcpy(dir, over, sizeof dir);
    tutorials_scan(&A.tut, dir);
    A.tutScanned = true;
    A.tutSel = -1;
}

static void select_tutorial(int i)
{
    A.tutSel = i;
    A.cloneErr[0] = 0;
    if (i >= 0) {
        char ws[PL_PATH]; pl_expand_home(ws, sizeof ws, A.set.workspace);
        char cand[256]; snprintf(cand, sizeof cand, "%s", A.tut.t[i].name);
        for (int k = 2; k < 100; k++) {
            char p[PL_PATH]; pl_join(p, sizeof p, ws, cand);
            if (!pl_exists(p)) break;
            snprintf(cand, sizeof cand, "%s-%d", A.tut.t[i].name, k);
        }
        pl_strlcpy(A.cloneName, cand, sizeof A.cloneName);
    }
}

static void do_clone(void)
{
    if (A.tutSel < 0) return;
    const Tutorial *t = &A.tut.t[A.tutSel];
    pl_trim_inplace(A.cloneName);
    if (!A.cloneName[0] || strchr(A.cloneName, '/') || A.cloneName[0] == '.') {
        snprintf(A.cloneErr, sizeof A.cloneErr, "Use a plain folder name without '/'.");
        return;
    }
    const char *bad = foam_path_problem(A.cloneName);
    if (bad) { snprintf(A.cloneErr, sizeof A.cloneErr, "OpenFOAM can't run a case whose name has %s. Try %s with - or _ instead.", bad, "letters and digits"); return; }
    char ws[PL_PATH]; pl_expand_home(ws, sizeof ws, A.set.workspace);
    if ((bad = foam_path_problem(ws))) { snprintf(A.cloneErr, sizeof A.cloneErr, "The workspace folder's path has %s, which OpenFOAM can't run in. Choose another one in Settings.", bad); return; }
    char dst[PL_PATH]; pl_join(dst, sizeof dst, ws, A.cloneName);
    if (pl_exists(dst)) { pl_fmt_ui(A.cloneErr, sizeof A.cloneErr, "%s already exists. Pick another name.", A.cloneName); return; }
    if (!pl_mkdirs(ws)) { pl_fmt_ui(A.cloneErr, sizeof A.cloneErr, "Could not create the workspace folder %s.", ws); return; }
    char src[PL_PATH]; pl_join(src, sizeof src, A.tut.root, t->rel);
    char why[300];
    bool group = tutorial_needs_group(src, why, sizeof why);
    char from[PL_PATH];
    if (group) pl_dirname(from, sizeof from, src); else pl_strlcpy(from, src, sizeof from);
    char qs[PL_PATH + 8], qd[PL_PATH + 8], cmd[PL_PATH * 3 + 64];
    pl_shell_quote(qs, sizeof qs, from);
    pl_shell_quote(qd, sizeof qd, dst);
    if (!pl_fmt(cmd, sizeof cmd, "cp -a %s %s && chmod -R u+w %s", qs, qd, qd)) { snprintf(A.cloneErr, sizeof A.cloneErr, "The paths are too long to copy."); return; }
    if (pl_run_wait(cmd, NULL, 0) != 0) { snprintf(A.cloneErr, sizeof A.cloneErr, "Copying the tutorial failed."); return; }
    char open[PL_PATH];
    if (group) {
        pl_join(open, sizeof open, dst, pl_basename(src));
        ui_toast(TOAST_OK, "Created %s with its whole tutorial group: %s", A.cloneName, why);
    } else {
        pl_strlcpy(open, dst, sizeof open);
        ui_toast(TOAST_OK, "Created %s from %s", A.cloneName, t->rel);
    }
    /* a starter: what it teaches and the answer to expect, for Overview and Results (W8) */
    for (int i = 0; i < N_STARTERS; i++)
        for (int k = 0; k < 3 && STARTERS[i].suffix[k]; k++)
            if (pl_ends_with(t->rel, STARTERS[i].suffix[k])) {
                char sp[PL_PATH]; pl_join(sp, sizeof sp, open, ".qc-starter");
                Str o; str_init(&o);
                str_catf(&o, "title = %s\nlearn = %s\nexpect = %s\n", STARTERS[i].title, STARTERS[i].learn, STARTERS[i].expect);
                pl_write_file(sp, o.s, o.len);
                str_free(&o);
                i = N_STARTERS; break;
            }
    app_rescan_cases(true);
    app_open_case(open, PG_OVERVIEW);
}

/* a case made from a starter: its title, what it teaches and what to expect (false: not one) */
bool app_starter_info(const char *casePath, char *title, int tcap, char *learn, int lcap, char *expect, int ecap)
{
    char p[PL_PATH]; pl_join(p, sizeof p, casePath, ".qc-starter");
    char *t = pl_read_file(p, NULL);
    if (!t) return false;
    title[0] = learn[0] = expect[0] = 0;
    for (char *l = t; l && *l; ) {
        char *e = strchr(l, '\n'); if (e) *e = 0;
        if (!strncmp(l, "title = ", 8)) pl_strlcpy(title, l + 8, (size_t)tcap);
        else if (!strncmp(l, "learn = ", 8)) pl_strlcpy(learn, l + 8, (size_t)lcap);
        else if (!strncmp(l, "expect = ", 9)) pl_strlcpy(expect, l + 9, (size_t)ecap);
        l = e ? e + 1 : NULL;
    }
    free(t);
    return title[0] != 0;
}

/* the tour's practice case: OpenFOAM's lid-driven cavity copied into the workspace as tour-cavity and opened */
bool app_practice_case(void)
{
    ensure_tutorials();
    int k = -1;
    for (int i = 0; i < A.tut.n && k < 0; i++) {
        size_t L = strlen(A.tut.t[i].rel);
        if (L >= 21 && !strcmp(A.tut.t[i].rel + L - 21, "icoFoam/cavity/cavity")) k = i;
    }
    if (k < 0) { ui_toast(TOAST_WARN, "OpenFOAM's cavity tutorial wasn't found: check the OpenFOAM installation in Settings"); return false; }
    select_tutorial(k);
    pl_strlcpy(A.cloneName, "tour-cavity", sizeof A.cloneName);
    char ws[PL_PATH], p[PL_PATH]; pl_expand_home(ws, sizeof ws, A.set.workspace);
    for (int n = 2; n < 100; n++) {                         /* tour-cavity, tour-cavity-2 ... */
        pl_join(p, sizeof p, ws, A.cloneName);
        if (!pl_exists(p)) break;
        snprintf(A.cloneName, sizeof A.cloneName, "tour-cavity-%d", n);
    }
    do_clone();
    if (A.cloneErr[0]) { ui_toast(TOAST_ERR, "%s", A.cloneErr); return false; }
    return A.cs != NULL;
}

static void starter_card(Rectangle r, int i, int ti)
{
    const Starter *s = &STARTERS[i];
    const Tutorial *t = &A.tut.t[ti];
    UiId id = ui_idn(ui_id("starter"), i);
    bool sel = A.tutSel == ti;
    bool hov = ui_hovered(r);
    float h = ui_anim(id, hov ? 1.f : 0.f, 7.f);
    Color cc = cat_color(t->cat);
    if (TH.lcars) { lc_panel(r, cc, h * 0.6f, sel); r.x += 16; r.width -= 16; }
    else {
        ui_rect(r, 12, TH.surface);
        ui_rect_lines(r, 12, sel ? 1.5f : 1, sel ? TH.accent : ui_mix(TH.lineSoft, TH.line, h));
    }
    ui_icon(cat_icon(t->cat), r.x + 26, r.y + 28, 18, cc);
    ui_text_clip(F_SEMI, 15, s->title, r.x + 46, r.y + 18, r.width - 64, TH.text);
    float dh = ui_text_wrap(F_REG, 13, s->desc, (Rectangle){ r.x + 18, r.y + 50, r.width - 36, 60 }, 19, TH.text2, true);
    char ln[300]; pl_fmt_ui(ln, sizeof ln, "You'll learn %s.", s->learn);
    ui_text_wrap(F_REG, 12.5f, ln, (Rectangle){ r.x + 18, r.y + 54 + dh, r.width - 36, r.height - 54 - dh - 42 }, 17, TH.text3, true);
    ui_badge(r.x + 18, r.y + r.height - 34, NULL, t->solver, TH.lcars ? cc : TH.text2, TH.lineSoft);
    ui_register(id, r, s->title);
    if (hov) ui_cursor(MOUSE_CURSOR_POINTING_HAND);
    if (ui_clicked(r)) select_tutorial(ti);
}

/* ---------------------------------------------------------------- a blank case (user request, 2026-10-26) */
/* An OpenFOAM case with nothing in it but what makes it one (controlDict, fvSchemes, fvSolution), and the way to its mesh:
   an STL to mesh here, a mesh file to import, a blockMesh box, or nothing yet. Physics > Setup writes the rest. */
enum { BL_STL, BL_IMPORT, BL_BOX, BL_NONE };
static struct { bool init; char name[96]; int app, start; char err[300]; int prog; char block[3][24]; } BL;
static void prog_blank_modal(bool *close);

/* New case > Blank case for a program (OpenFOAM's own case, or CalculiX, Chrono, DEME projects) */
void blank_open(int prog)
{
    if (prog != PROG_OPENFOAM && prog != PROG_CALCULIX && prog != PROG_CHRONO && prog != PROG_DEME) prog = PROG_OPENFOAM;
    if (BL.prog != prog) BL.init = false;
    BL.prog = prog;
    A.modal = MD_BLANK;
}


static bool write_blank(const char *dir, bool transient, bool box, char *err, size_t cap)
{
    char cd[1200];
    snprintf(cd, sizeof cd, "FoamFile { version 2.0; format ascii; class dictionary; object controlDict; }\n\napplication     %s;\n"
             "startFrom       latestTime;\nstartTime       0;\nstopAt          endTime;\nendTime         %s;\ndeltaT          %s;\n"
             "writeControl    %s;\nwriteInterval   %s;\nwriteFormat     binary;\nrunTimeModifiable true;\n",
             transient ? "pimpleFoam" : "simpleFoam", transient ? "1" : "1000", transient ? "0.001" : "1",
             transient ? "adjustable" : "timeStep", transient ? "0.05" : "100");
    char bm[2400];
    snprintf(bm, sizeof bm, "FoamFile { version 2.0; format ascii; class dictionary; object blockMeshDict; }\n\n"
             "// a 1 m box, 20 cells each way: inlet at x = 0, outlet at x = 1, the other four sides walls. Change it here or on\n"
             "// Mesh > Dictionaries.\nscale 1;\n\nvertices\n(\n    (0 0 0) (1 0 0) (1 1 0) (0 1 0)\n    (0 0 1) (1 0 1) (1 1 1) (0 1 1)\n);\n\n"
             "blocks\n(\n    hex (0 1 2 3 4 5 6 7) (20 20 20) simpleGrading (1 1 1)\n);\n\nboundary\n(\n"
             "    inlet  { type patch; faces ((0 4 7 3)); }\n    outlet { type patch; faces ((1 2 6 5)); }\n"
             "    walls  { type wall;  faces ((0 1 5 4) (3 7 6 2) (0 3 2 1) (4 5 6 7)); }\n);\n");
    const char *F[][2] = {
        { "system/controlDict", cd },
        { "system/fvSchemes", "FoamFile { version 2.0; format ascii; class dictionary; object fvSchemes; }\n\nddtSchemes { default steadyState; }\n"
          "gradSchemes { default Gauss linear; }\ndivSchemes { default none; }\nlaplacianSchemes { default Gauss linear corrected; }\n"
          "interpolationSchemes { default linear; }\nsnGradSchemes { default corrected; }\n" },
        { "system/fvSolution", "FoamFile { version 2.0; format ascii; class dictionary; object fvSolution; }\n\nsolvers {}\nSIMPLE {}\nPIMPLE {}\n" },
        { "system/blockMeshDict", box ? bm : NULL },
        { "constant/.keep", "" } };
    for (size_t i = 0; i < sizeof F / sizeof F[0]; i++) {
        if (!F[i][1]) continue;
        char p[PL_PATH], d[PL_PATH]; pl_join(p, sizeof p, dir, F[i][0]);
        pl_dirname(d, sizeof d, p);
        if (!pl_mkdirs(d) || !pl_write_file(p, F[i][1], strlen(F[i][1]))) { snprintf(err, cap, "Could not write %.250s", p); return false; }
    }
    return true;
}

void blank_modal(bool *close)
{
    if (BL.prog != PROG_OPENFOAM) { prog_blank_modal(close); return; }
    char ws[PL_PATH]; pl_expand_home(ws, sizeof ws, A.set.workspace);
    if (!BL.init) {                                       /* a free name each time it opens */
        BL.init = true; BL.err[0] = 0;
        for (int k = 1; k < 100; k++) {
            char p[PL_PATH]; snprintf(BL.name, sizeof BL.name, k == 1 ? "case" : "case-%d", k);
            pl_join(p, sizeof p, ws, BL.name);
            if (!pl_exists(p)) break;
        }
    }
    Rectangle b = ui_modal_begin("New blank case", "An empty OpenFOAM case in your workspace: give it a mesh, then set the flow on Physics > Setup, "
                                 "which writes the fields and dictionaries for it.", 720, 470, close);
    float x = b.x, y = b.y + 4, w = b.width;
    ui_text(F_MED, 13, ui_cap("Name"), x, y, TH.text2);
    ui_input(ui_id("blank-name"), (Rectangle){ x, y + 20, w, 38 }, BL.name, sizeof BL.name, "folder name", INPUT_MONO);
    char where[PL_PATH + 32]; pl_fmt_ui(where, sizeof where, "in %s", ws);
    ui_text_clip(F_MONO, 12, where, x, y + 64, w, TH.text3);
    y += 92;
    ui_text(F_MED, 13, ui_cap("The flow"), x, y, TH.text2);
    static const char *apps[] = { "Steady (simpleFoam)", "Transient (pimpleFoam)" };
    ui_segmented(ui_id("blank-app"), (Rectangle){ x, y + 20, fminf(440, w), 34 }, apps, 2, &BL.app);
    y += 70;
    ui_text(F_MED, 13, ui_cap("Its mesh"), x, y, TH.text2);
    static const char *starts[] = { "Mesh a part (STL, STEP)", "Import a mesh", "A box (blockMesh)", "Later" };
    ui_segmented(ui_id("blank-start"), (Rectangle){ x, y + 20, w, 34 }, starts, 4, &BL.start);
    static const char *const SAY[] = {
        "Opens the STL mesher with the file dialog (STL, STEP or IGES): snappyHexMesh or SALOME, step by step.",
        "Opens Mesh > SALOME with the file dialog: a UNV or MED file or a saved study (.hdf) from SALOME, or a Gmsh .msh.",
        "A 1 m box of 20 x 20 x 20 cells with an inlet, an outlet and walls, in system/blockMeshDict; Mesh > Block builder changes it, or starts from a template (pipe, channel, step, airfoil ...).",
        "Just the case: Mesh has the STL mesher, the import and blockMesh when you want them." };
    y += 62;
    y += ui_text_wrap(F_REG, 13, SAY[BL.start], (Rectangle){ x, y, w, 60 }, 19, TH.text3, true) + 10;
    if (BL.err[0]) { ui_text_wrap(F_REG, 13, BL.err, (Rectangle){ x, y, w, 40 }, 19, TH.err, true); }
    float cw = ui_button_width(ICON_FOLDER_PLUS, "Create case");
    bool go = ui_button(ui_id("blank-create"), (Rectangle){ b.x + b.width - cw, b.y + b.height - 44, cw, 40 }, ICON_FOLDER_PLUS, "Create case", BTN_PRIMARY)
              || ui_input_entered(ui_id("blank-name"));
    if (!go) return;
    pl_trim_inplace(BL.name);
    const char *bad = foam_path_problem(BL.name);
    char dst[PL_PATH]; pl_join(dst, sizeof dst, ws, BL.name);
    if (!BL.name[0] || strchr(BL.name, '/') || BL.name[0] == '.') { snprintf(BL.err, sizeof BL.err, "Use a plain folder name without '/'."); return; }
    if (bad) { snprintf(BL.err, sizeof BL.err, "OpenFOAM can't run a case whose name has %s: use letters, digits, - and _.", bad); return; }
    if ((bad = foam_path_problem(ws))) { snprintf(BL.err, sizeof BL.err, "The workspace's path has %s, which OpenFOAM can't run in: choose another in Settings.", bad); return; }
    if (pl_exists(dst)) { pl_fmt_ui(BL.err, sizeof BL.err, "%s already exists: pick another name.", BL.name); return; }
    if (!write_blank(dst, BL.app == 1, BL.start == BL_BOX, BL.err, sizeof BL.err)) return;
    int start = BL.start;
    BL.init = false;
    *close = true;
    app_rescan_cases(true);
    app_open_case(dst, start == BL_NONE ? PG_OVERVIEW : PG_MESH);
    if (!A.cs || strcmp(A.cs->s.path, dst)) return;        /* held up by unsaved edits in the open case: it opens after */
    if (start == BL_STL) { A.meshTab = 3; stlmesh_choose(); }
    else if (start == BL_IMPORT) { A.meshTab = 1; salome_choose(); }
    else if (start == BL_BOX) A.meshTab = 5;
    ui_toast(TOAST_OK, "Made the blank case %s", pl_basename(dst));
}

/* ---------------------------------------------------------------- 4.4 the impinging-plume starter */
static struct { bool init; PlumeIn in; char f[12][32]; char name[96]; char err[300]; int gas; } PL;

static void plume_field(int i, const char *label, const char *unit, float x, float y, float w)
{
    ui_text(F_MED, 13, label, x, y + 9, TH.text2);
    ui_input(ui_idn(ui_id("pl-f"), i), (Rectangle){ x + w - 170, y, 120, 34 }, PL.f[i], sizeof PL.f[i], NULL, INPUT_MONO | INPUT_LIVE | INPUT_NUMERIC);
    ui_text(F_REG, 12.5f, unit, x + w - 42, y + 10, TH.text3);
}

void plume_modal(bool *close)
{
    if (!PL.init) {
        PL.init = true; plume_defaults(&PL.in);
        double v[11] = { PL.in.Me, PL.in.pe, PL.in.Te, PL.in.re, PL.in.H, PL.in.R, PL.in.pa, PL.in.Ta, PL.in.Tw, PL.in.cellsPerRadius, PL.in.maxCo };
        for (int i = 0; i < 11; i++) snprintf(PL.f[i], sizeof PL.f[i], "%g", v[i]);
        snprintf(PL.f[11], sizeof PL.f[11], "%g", PL.in.molWeight);
        snprintf(PL.name, sizeof PL.name, "plume");
    }
    PlumeIn in = PL.in;
    in.gas = PL.gas;
    double *dst[11] = { &in.Me, &in.pe, &in.Te, &in.re, &in.H, &in.R, &in.pa, &in.Ta, &in.Tw, NULL, &in.maxCo };
    for (int i = 0; i < 11; i++) if (dst[i]) *dst[i] = atof(PL.f[i]);
    in.cellsPerRadius = atoi(PL.f[9]);
    in.molWeight = atof(PL.f[11]);
    PlumeOut o; char err[300];
    bool ok = plume_compute(&in, &o, err, sizeof err);

    Rectangle b = ui_modal_begin("Plume on a surface", "An under-expanded jet from a nozzle exit onto a flat plate: axisymmetric (5-degree wedge), "
                                 "rhoCentralFoam with shock-capturing fluxes (Kurganov, vanLeer), laminar, Courant 0.2. Set from the nozzle exit state.",
                                 960, 700, close);
    float x = b.x, y = b.y + 4, cw = 400;
    static const char *gases[] = { "N2", "Air", "Other gas" };
    ui_text(F_MED, 13, "Gas", x, y + 9, TH.text2);
    ui_select(ui_id("pl-gas"), (Rectangle){ x + cw - 170, y, 160, 34 }, gases, 3, &PL.gas);
    y += 42;
    if (PL.gas == 2) { plume_field(11, "Molar mass", "kg/kmol", x, y, cw); y += 42; }
    plume_field(0, "Exit Mach number Me", "", x, y, cw); y += 42;
    plume_field(1, "Exit pressure pe", "Pa", x, y, cw); y += 42;
    plume_field(2, "Exit temperature Te", "K", x, y, cw); y += 42;
    plume_field(3, "Exit radius re", "m", x, y, cw); y += 42;
    plume_field(4, "Stand-off height H (exit to plate)", "m", x, y, cw); y += 42;
    plume_field(5, "Domain radius R", "m", x, y, cw); y += 42;
    plume_field(6, "Ambient pressure pa", "Pa", x, y, cw); y += 42;
    plume_field(7, "Ambient temperature", "K", x, y, cw); y += 42;
    plume_field(8, "Plate temperature", "K", x, y, cw); y += 42;
    plume_field(9, "Cells across the exit radius", "", x, y, cw); y += 42;
    plume_field(10, "Courant number (maxCo)", "", x, y, cw);

    /* the numbers it makes, live */
    float px = x + cw + 30, pw = b.width - cw - 30, py = b.y + 4;
    Rectangle pr = { px, py, pw, b.height - 60 };
    ui_rect(pr, 12, TH.surface); ui_rect_lines(pr, 12, 1, TH.lineSoft);
    float tx = px + 18, ty = py + 16, tw = pw - 36;
    if (!ok) ui_text_wrap(F_REG, 13.5f, err, (Rectangle){ tx, ty, tw, 200 }, 20, TH.err, true);
    else {
        char t[1600];
        double g = PL.gas == 2 ? in.gamma : 1.4;
        pl_fmt_ui(t, sizeof t,
            "a = sqrt(gamma·R·Te) = sqrt(%g × %.1f J/(kg·K) × %g K) = %.1f m/s\n"
            "Ue = Me·a = %g × %.1f = %.1f m/s\n"
            "ρe = pe/(R·Te) = %.4g kg/m³;  mdot = ρe·Ue·pi·re² = %.4g kg/s\n"
            "p0 = pe·(1 + (gamma-1)/2·Me²)^(gamma/(gamma-1)) = %.4g Pa\n"
            "pe/pa = %.3g (%s);  NPR = p0/pa = %.4g\n"
            "Mach disk (free jet, Ashkenas-Sherman): x ≈ 0.67·De·sqrt(p0/pa) = %.3g m, %s the plate (%g m)\n\n"
            "Mesh: %d × (%d + %d) = %ld cells, Δx = %.3g m at the axis\n"
            "Δt ≈ %g·Δx/(Ue + a) = %.3g s (about 7x less on the wedge near the axis)\n"
            "endTime = 2·(H + R)/Ue = %.3g s: about %ld steps, ~%.0f core-minutes",
            g, o.Rs, in.Te, o.ae, in.Me, o.ae, o.Ue, o.rhoe, o.mdot, o.p0, o.per, o.per > 1.01 ? "under-expanded" : o.per < 0.99 ? "over-expanded" : "matched",
            o.npr, o.xMach, o.xMach > in.H ? "beyond" : "before", in.H, o.nx, o.nr1, o.nr2, o.cells, o.dx, in.maxCo, o.dt0, o.endTime, o.steps, o.cpuSeconds / 60);
        ty += ui_text_wrap(F_REG, 13.5f, t, (Rectangle){ tx, ty, tw, 420 }, 21, TH.text, true) + 12;   /* the mono face has no γ, ρ, √ */
        if (o.warn[0]) ty += ui_text_wrap(F_REG, 13, o.warn, (Rectangle){ tx, ty, tw, 120 }, 19, TH.warn, true) + 8;
        ui_text_wrap(F_REG, 12.5f, "The Moon's surface is near 1e-10 Pa: a continuum solver needs a finite ambient. SENSOR SWEEP's continuum "
                     "check shows the Knudsen number where the gas is thinnest; beyond Kn 0.1 it is DSMC territory (SPARTA).",
                     (Rectangle){ tx, ty, tw, 80 }, 18, TH.text3, true);
    }
    float by = b.y + b.height - 38;
    ui_text(F_MED, 13, "Case name", x, by + 9, TH.text2);
    ui_input(ui_id("pl-name"), (Rectangle){ x + 90, by, 220, 38 }, PL.name, sizeof PL.name, "plume", INPUT_LIVE);
    if (PL.err[0]) ui_text_clip(F_REG, 12.5f, PL.err, x + 320, by + 11, b.width - 320 - 180, TH.err);
    ui_disable(!ok);
    float gw = ui_button_width(ICON_PLUS, "Create case");
    if (ui_button(ui_id("pl-go"), (Rectangle){ b.x + b.width - gw, by, gw, 38 }, ICON_PLUS, "Create case", BTN_PRIMARY)) {
        PL.err[0] = 0;
        char ws[PL_PATH]; pl_expand_home(ws, sizeof ws, A.set.workspace);
        pl_trim_inplace(PL.name);
        const char *bad = foam_path_problem(PL.name);
        char dst[PL_PATH];
        if (!PL.name[0] || strchr(PL.name, '/') || bad) snprintf(PL.err, sizeof PL.err, "Use a plain folder name (letters, digits, - and _).");
        else if (!pl_mkdirs(ws) || !pl_fmt(dst, sizeof dst, "%s/%s", ws, PL.name)) pl_fmt_ui(PL.err, sizeof PL.err, "Can't use the workspace %s", ws);
        else if (pl_exists(dst)) pl_fmt_ui(PL.err, sizeof PL.err, "%s already exists in the workspace.", PL.name);
        else if (!plume_write(dst, &in, PL.err, sizeof PL.err)) {}
        else {
            PL.in = in;
            ui_toast(TOAST_OK, "Created %s: %ld cells, rhoCentralFoam, endTime %.3g s", PL.name, o.cells, o.endTime);
            *close = true;
            app_rescan_cases(true);
            app_open_case(dst, PG_OVERVIEW);
        }
    }
    ui_disable(false);
}

/* ---------------------------------------------------------------- the other programs: starters and examples */
typedef struct { int kind; int idx; char name[96]; char note[200]; char path[PL_PATH]; } NewItem;   /* kind 0 starter, 1 example, 2 empty, 3 a part (FEA) */

/* a part from a file, for a CalculiX study (docs/FEA_PLAN.md): the file dialog, the path, its unit */
static struct { pid_t picker; char out[PL_PATH]; char path[PL_PATH]; int unit; } NP = { .picker = -1 };
/* which: 0 a part or a SALOME mesh (CalculiX), 1 a SALOME mesh only, 2 an STL or OBJ surface (Chrono, DEME) */
static void part_pick_start(int which)
{
    if (NP.picker > 0) { ui_toast(TOAST_INFO, "The file dialog is already open"); return; }
    snprintf(NP.out, sizeof NP.out, "/tmp/qc-fea-pick-%d.txt", (int)getpid());
    unlink(NP.out);
    char q[PL_PATH + 8]; pl_shell_quote(q, sizeof q, NP.out);
    char cmd[PL_PATH + 1400];
    static const char *const TITLE[] = { "Choose a part to simulate (STL, STEP, IGES, or a SALOME mesh)", "Choose a mesh made in SALOME (MED, UNV or a study .hdf)",
                                         "Choose a part (STL or OBJ)" };
    static const char *const WIN[] = {
        "Parts and meshes (*.stl;*.step;*.stp;*.iges;*.igs;*.brep;*.med;*.unv;*.hdf)|*.stl;*.STL;*.step;*.STEP;*.stp;*.STP;*.iges;*.IGES;*.igs;*.IGS;*.brep;*.med;*.unv;*.hdf|All files (*.*)|*.*",
        "SALOME meshes (*.med;*.unv;*.hdf)|*.med;*.MED;*.unv;*.UNV;*.hdf|All files (*.*)|*.*",
        "Surfaces (*.stl;*.obj)|*.stl;*.STL;*.obj;*.OBJ|All files (*.*)|*.*" };
    static const char *const ZEN[] = {
        "Parts and meshes | *.stl *.STL *.step *.STEP *.stp *.STP *.iges *.IGES *.igs *.IGS *.brep *.med *.unv *.hdf",
        "SALOME meshes | *.med *.MED *.unv *.UNV *.hdf", "Surfaces | *.stl *.STL *.obj *.OBJ" };
    if (which < 0 || which > 2) which = 0;
    const char *testPick = getenv("QC_TEST_PICK");
    if (testPick && *testPick) { char tq[PL_PATH + 8]; pl_shell_quote(tq, sizeof tq, testPick); if (!pl_fmt(cmd, sizeof cmd, "printf '%%s' %s > %s", tq, q)) return; }
    else if (A.env.wsl) pl_win_open_dialog_cmd(cmd, sizeof cmd, TITLE[which], WIN[which], q);
    else snprintf(cmd, sizeof cmd, "{ zenity --file-selection --title='%s' --file-filter='%s' "
                  "--file-filter='All files | *' 2>/dev/null || kdialog --getopenfilename ~ 2>/dev/null; } > %s; true", TITLE[which], ZEN[which], q);
    NP.picker = pl_spawn_shell(cmd, "/dev/null");
    if (NP.picker <= 0) ui_toast(TOAST_ERR, "Could not open a file dialog: type the path instead");
}
static void part_pick_poll(void)
{
    if (NP.picker <= 0) return;
    int st;
    if (waitpid(NP.picker, &st, WNOHANG) != NP.picker) { ui_request_frames(10); return; }
    NP.picker = -1;
    char *p = pl_read_file(NP.out, NULL);
    unlink(NP.out);
    if (!p) return;
    pl_trim_inplace(p);
    if (p[0]) pl_strlcpy(NP.path, p, sizeof NP.path);
    free(p);
}

/* a Windows path pasted under WSL (C:\...) made a Linux one */
static void wsl_path(char *src, size_t cap)
{
    pl_trim_inplace(src);
    if (!A.env.wsl || strlen(src) <= 2 || src[1] != ':') return;
    char cmd[PL_PATH + 40], q[PL_PATH + 8], out[PL_PATH];
    pl_shell_quote(q, sizeof q, src);
    snprintf(cmd, sizeof cmd, "wslpath -u %s", q);
    if (pl_run_wait(cmd, out, sizeof out) == 0) { pl_trim_inplace(out); pl_strlcpy(src, out, cap); }
}

/* the blank project of CalculiX, Chrono or DEME: your own part (a file) or a plain block, as OpenFOAM's blank case */
static void prog_blank_modal(bool *close)
{
    const int prog = BL.prog;
    char ws[PL_PATH]; app_prog_dir(prog, ws, sizeof ws);
    const bool fea = prog == PROG_CALCULIX, chrono = prog == PROG_CHRONO;
    if (!BL.init) {
        BL.init = true; BL.err[0] = 0; BL.start = 0; NP.path[0] = 0;
        const char *base = fea ? "part" : chrono ? "body" : "pour";
        for (int k = 1; k < 100; k++) {
            char p[PL_PATH]; snprintf(BL.name, sizeof BL.name, k == 1 ? "%s" : "%s-%d", base, k);
            pl_join(p, sizeof p, ws, BL.name);
            if (!pl_exists(p)) break;
        }
        static const char *const DEF[3][3] = { { "100", "20", "10" }, { "100", "50", "20" }, { "100", "100", "200" } };
        int d = fea ? 0 : chrono ? 1 : 2;
        for (int i = 0; i < 3; i++) pl_strlcpy(BL.block[i], DEF[d][i], sizeof BL.block[i]);
    }
    part_pick_poll();
    const char *sub = fea ? "A CalculiX part study of your own: the part is meshed in SALOME, then Setup shows it in 3-D to click its faces "
                            "for fixtures, forces and pressures."
                    : chrono ? "A Chrono project of your own: the part (or a block) is dropped onto the ground with contact. Its settings are in "
                               "params.ini, and src/body.cpp is yours to add bodies, joints and motors."
                             : "A DEME project of your own: grains poured onto your part (or into an open box) settle under gravity. Grain size, "
                               "box and fill follow the part; change them on Setup.";
    char title[64]; pl_fmt_ui(title, sizeof title, "New blank %s project", prog_info(prog)->name);
    Rectangle b = ui_modal_begin(title, sub, 720, 460, close);
    float x = b.x, y = b.y + 4, w = b.width;
    ui_text(F_MED, 13, ui_cap("Name"), x, y, TH.text2);
    ui_input(ui_id("blank-name"), (Rectangle){ x, y + 20, w, 38 }, BL.name, sizeof BL.name, "folder name", INPUT_MONO);
    char where[PL_PATH + 32]; pl_fmt_ui(where, sizeof where, "in %s", ws);
    ui_text_clip(F_MONO, 12, where, x, y + 64, w, TH.text3);
    y += 92;
    ui_text(F_MED, 13, ui_cap(fea ? "Its geometry" : chrono ? "The body" : "What the grains fall on"), x, y, TH.text2);
    static const char *FEA[] = { "A part (STL, STEP, IGES)", "A SALOME mesh", "A block" };
    static const char *CHR[] = { "A part (STL, OBJ)", "A block" };
    static const char *DEM[] = { "A part (STL, OBJ)", "An empty box" };
    int nOpt = fea ? 3 : 2;
    if (BL.start >= nOpt) BL.start = 0;
    ui_segmented(ui_id("blank-start"), (Rectangle){ x, y + 20, w, 34 }, fea ? FEA : chrono ? CHR : DEM, nOpt, &BL.start);
    y += 66;
    const bool block = BL.start == nOpt - 1;
    const char *say = fea ? (BL.start == 0 ? "STEP and IGES keep their CAD faces for picking; an STL is remeshed first. Quadratic tetrahedra (C3D10)."
                                           : BL.start == 1 ? "A MED or UNV file, or a saved SALOME study (.hdf): its face groups become the faces you pick."
                                                           : "A solid block with a corner at the origin, meshed in SALOME like any part: a quick start to learn on.")
                    : chrono ? (block ? "A block of the size below (mm). Edit params.ini to swap in a part later (geometry/part.obj)."
                                      : "A closed surface (watertight STL or OBJ): its mass and inertia come from its volume and the density.")
                             : (block ? "Walls all round, open at the top, of the size below (mm): a bed settles in it."
                                      : "The part stands on the floor of an open box, fixed; grains about a fortieth of its width fall onto it.");
    y += ui_text_wrap(F_REG, 13, say, (Rectangle){ x, y, w, 60 }, 19, TH.text3, true) + 12;
    bool noUnit = false;
    if (!block) {
        float bw = ui_button_width(ICON_FOLDER_OPEN, "Choose a file");
        if (ui_button(ui_id("blank-pick"), (Rectangle){ x, y, bw, 34 }, ICON_FOLDER_OPEN, "Choose a file", BTN_SECONDARY)) part_pick_start(fea ? BL.start : 2);
        ui_input(ui_id("blank-path"), (Rectangle){ x + bw + 10, y, w - bw - 10, 34 }, NP.path, sizeof NP.path,
                 A.env.wsl ? "or a path: /mnt/c/Users/you/part.stl" : "or a path to the file", INPUT_LIVE);
        y += 44;
        const char *e = strrchr(NP.path, '.');
        noUnit = !fea || (e && (!strcasecmp(e, ".stl") || !strcasecmp(e, ".brep") || !strcasecmp(e, ".med") || !strcasecmp(e, ".unv") || !strcasecmp(e, ".hdf")));
        if (noUnit) {
            static const char *U[] = { "Millimetres", "Metres", "Inches" };
            ui_text(F_MED, 13, "The file's unit", x, y + 8, TH.text2);
            ui_select(ui_id("blank-unit"), (Rectangle){ x + 130, y, 200, 34 }, U, 3, &NP.unit);
            y += 44;
        }
    } else {
        static const char *const L[3] = { "Length (x)", "Width (y)", "Height (z)" };
        float cw = (w - 20) / 3;
        for (int i = 0; i < 3; i++) {
            ui_text(F_MED, 13, L[i], x + i * (cw + 10), y, TH.text2);
            ui_input(ui_idn(ui_id("blank-size"), i), (Rectangle){ x + i * (cw + 10), y + 20, cw - 36, 34 }, BL.block[i], sizeof BL.block[i], NULL, INPUT_MONO | INPUT_LIVE | INPUT_NUMERIC);
            ui_text(F_REG, 12.5f, "mm", x + i * (cw + 10) + cw - 30, y + 30, TH.text3);
        }
        y += 64;
    }
    if (BL.err[0]) ui_text_wrap(F_REG, 13, BL.err, (Rectangle){ x, y, w, 40 }, 19, TH.err, true);
    float cw = ui_button_width(ICON_FOLDER_PLUS, "Create project");
    ui_disable(!block && !NP.path[0]);
    bool go = ui_button(ui_id("blank-create"), (Rectangle){ b.x + b.width - cw, b.y + b.height - 44, cw, 40 }, ICON_FOLDER_PLUS, "Create project", BTN_PRIMARY);
    ui_disable(false);
    if (!go) return;
    BL.err[0] = 0;
    pl_trim_inplace(BL.name);
    char dst[PL_PATH]; pl_join(dst, sizeof dst, ws, BL.name);
    if (!BL.name[0] || strchr(BL.name, '/') || strchr(BL.name, ' ') || BL.name[0] == '.') { snprintf(BL.err, sizeof BL.err, "Use a folder name without spaces or '/'."); return; }
    if (pl_exists(dst)) { pl_fmt_ui(BL.err, sizeof BL.err, "%s already exists: pick another name.", BL.name); return; }
    double size[3] = { 0 };
    for (int i = 0; block && i < 3; i++) {
        size[i] = atof(BL.block[i]);
        if (!(size[i] > 0)) { snprintf(BL.err, sizeof BL.err, "Give the block a length, width and height above zero."); return; }
    }
    char src[PL_PATH] = "";
    if (!block) {
        pl_strlcpy(src, NP.path, sizeof src); wsl_path(src, sizeof src);
        if (!pl_is_file(src)) { pl_fmt_ui(BL.err, sizeof BL.err, "%s is not a file.", src); return; }
    }
    if (!pl_mkdirs(ws)) { pl_fmt_ui(BL.err, sizeof BL.err, "Could not create the folder %s.", ws); return; }
    double unitM = NP.unit == 1 ? 1 : NP.unit == 2 ? 0.0254 : 0.001;    /* the file's unit in metres */
    bool ok;
    if (fea) {
        if (block) {
            char bp[PL_PATH]; pl_join(bp, sizeof bp, dst, "block.stl");
            ok = pl_mkdirs(dst) && block_stl(bp, size, BL.err, sizeof BL.err) && fea_new_project(bp, 1, dst, BL.err, sizeof BL.err);
        } else ok = fea_new_project(src, noUnit ? unitM * 1000 : 1, dst, BL.err, sizeof BL.err);
    } else {
        double m[3] = { size[0] / 1000, size[1] / 1000, size[2] / 1000 };
        ok = chrono ? chrono_write_blank(dst, block ? NULL : src, unitM, block ? m : NULL, BL.err, sizeof BL.err)
                    : deme_write_blank(dst, block ? NULL : src, unitM, block ? m : NULL, BL.err, sizeof BL.err);
    }
    if (!ok) { if (!BL.err[0]) snprintf(BL.err, sizeof BL.err, "Could not make the project."); return; }
    BL.init = false; NP.path[0] = 0;
    *close = true;
    pl_stat_cache_clear();
    app_rescan_cases(true);
    app_open_case(dst, fea ? PG_SETUP : PG_OVERVIEW);
    if (fea) fea_mesh_start(dst);
    ui_toast(TOAST_OK, "Made the blank %s project %s", prog_info(prog)->name, pl_basename(dst));
}

static int new_items(int prog, NewItem *out, int max)
{
    int n = 0;
    if (prog == PROG_CALCULIX && n < max) {
        out[n] = (NewItem){ 3, 0, "A part from a file", "STL, STEP, IGES or a mesh made in SALOME: hold it, load it, see the stress (like SolidWorks Simulation).", "" };
        n++;
    }
    for (int i = 0; i < PROG_N_TEMPLATES && n < max; i++) {
        if (PROG_TEMPLATES[i].prog != prog) continue;
        out[n] = (NewItem){ 0, i, "", "", "" };
        pl_strlcpy(out[n].name, PROG_TEMPLATES[i].name, sizeof out[n].name);
        pl_strlcpy(out[n].note, PROG_TEMPLATES[i].note, sizeof out[n].note);
        n++;
    }
    if (prog == PROG_SATURNE && n < max) {
        out[n] = (NewItem){ 2, 0, "Empty case", "code_saturne create: DATA, SRC and RESU folders, set up in the code_saturne GUI.", "" };
        n++;
    }
    static ProgExample ex[128]; static int nex = -1;
    if (nex < 0) nex = prog_examples(ex, 128);
    for (int i = 0; i < nex && n < max; i++) {
        if (ex[i].prog != prog) continue;
        out[n] = (NewItem){ 1, i, "", "", "" };
        pl_strlcpy(out[n].name, ex[i].name, sizeof out[n].name);
        pl_fmt_ui(out[n].note, sizeof out[n].note, "Example: %s", ex[i].path);
        pl_strlcpy(out[n].path, ex[i].path, sizeof out[n].path);
        n++;
    }
    return n;
}

static void new_program_case(int prog, const NewItem *it)
{
    pl_trim_inplace(A.cloneName);
    if (!A.cloneName[0] || strchr(A.cloneName, '/') || strchr(A.cloneName, ' ') || A.cloneName[0] == '.') {
        snprintf(A.cloneErr, sizeof A.cloneErr, "Use a folder name without spaces or '/'."); return;
    }
    char ws[PL_PATH]; app_prog_dir(prog, ws, sizeof ws);
    char dst[PL_PATH]; pl_join(dst, sizeof dst, ws, A.cloneName);
    if (pl_exists(dst)) { pl_fmt_ui(A.cloneErr, sizeof A.cloneErr, "%s already exists. Pick another name.", A.cloneName); return; }
    if (!pl_mkdirs(ws)) { pl_fmt_ui(A.cloneErr, sizeof A.cloneErr, "Could not create the folder %s.", ws); return; }
    char err[300] = "";
    bool ok = false;
    if (it->kind == 0 && prog == PROG_DEME) ok = deme_write_project(dst, PROG_TEMPLATES[it->idx].id, err, sizeof err);
    else if (it->kind == 0) ok = prog_template_write(&PROG_TEMPLATES[it->idx], dst, err, sizeof err);
    else if (it->kind == 1) ok = prog_example_copy(it->path, dst, err, sizeof err); else {
        char qw[PL_PATH + 8], qn[300], cmd[PL_PATH + 400];
        pl_shell_quote(qw, sizeof qw, ws); pl_shell_quote(qn, sizeof qn, A.cloneName);
        snprintf(cmd, sizeof cmd, "cd %s && code_saturne create -c %s --noref -q 2>&1", qw, qn);
        char out[600] = "";
        ok = pl_run_wait(cmd, out, sizeof out) == 0 && pl_is_dir(dst);
        if (!ok) pl_fmt_ui(err, sizeof err, "code_saturne create failed: %s", out);
    }
    if (!ok) { pl_strlcpy(A.cloneErr, err, sizeof A.cloneErr); return; }
    pl_stat_cache_clear();
    ui_toast(TOAST_OK, "Created %s (%s)", A.cloneName, it->name);
    app_rescan_cases(true);
    app_open_case(dst, PG_OVERVIEW);
}

static void new_name_for(const char *base)
{
    char ws[PL_PATH]; app_prog_dir(A.newProg, ws, sizeof ws);
    char cand[256]; pl_strlcpy(cand, base, sizeof cand);
    for (char *c = cand; *c; c++) if (*c == ' ' || *c == '/') *c = '-'; else *c = (char)tolower((unsigned char)*c);
    char b2[256]; pl_strlcpy(b2, cand, sizeof b2);
    for (int k = 2; k < 100; k++) {
        char p[PL_PATH]; pl_join(p, sizeof p, ws, cand);
        if (!pl_exists(p)) break;
        pl_fmt_ui(cand, sizeof cand, "%s-%d", b2, k);
    }
    pl_strlcpy(A.cloneName, cand, sizeof A.cloneName);
    A.cloneErr[0] = 0;
}

/* the Blank case banner at the top of New case: the way in for a part of your own (OpenFOAM, CalculiX, Chrono, DEME) */
static float blank_banner(float x, float y, float w, int prog)
{
    static const char *const SAY[] = {
        [PROG_OPENFOAM] = "Your own geometry: an empty case, then mesh an STL, import a mesh or start from a box. Ctrl+Shift+N",
        [PROG_CALCULIX] = "Your own part: an STL, STEP or IGES file or a SALOME mesh, or a block; click faces to hold and load it. Ctrl+Shift+N",
        [PROG_CHRONO]   = "Your own part (STL or OBJ) or a block, dropped onto the ground with contact: a driver to build on. Ctrl+Shift+N",
        [PROG_DEME]     = "Your own part (STL or OBJ) with grains poured onto it, or an empty box to fill. Ctrl+Shift+N" };
    Rectangle br = { x, y, w, 64 };
    char rid[48]; pl_fmt_ui(rid, sizeof rid, prog == PROG_OPENFOAM ? "starter-blank" : "starter-blank:%s", prog_info(prog)->key);
    UiId id = ui_id(rid);
    bool hov = ui_hovered(br);
    float h = ui_anim(id, hov ? 1.f : 0.f, 7.f);
    Color cc = prog == PROG_OPENFOAM ? TH.accent : prog_color(prog);
    Rectangle rr = br;
    if (TH.lcars) { lc_panel(rr, cc, h * 0.6f, false); rr.x += 16; rr.width -= 16; }
    else { ui_rect(rr, 12, TH.surface); ui_rect_lines(rr, 12, 1, ui_mix(TH.lineSoft, TH.line, h)); }
    ui_icon(ICON_FOLDER_PLUS, rr.x + 26, rr.y + 32, 20, cc);
    ui_text(F_SEMI, 15, "Blank case", rr.x + 50, rr.y + 12, TH.text);
    ui_text_clip(F_REG, 13, SAY[prog], rr.x + 50, rr.y + 36, rr.width - 70, TH.text2);
    ui_register(id, br, "Blank case");
    if (hov) ui_cursor(MOUSE_CURSOR_POINTING_HAND);
    if (ui_clicked(br)) blank_open(prog);
    return 64 + 22;
}

static float new_program_section(float x, float y, float w, int prog)
{
    NewItem it[96]; int n = new_items(prog, it, 96);
    char exe[PL_PATH], why[300];
    if (!prog_exe(prog, exe, sizeof exe, why, sizeof why)) {
        float ch = callout_height(w, NULL, why);
        callout((Rectangle){ x, y, w, ch }, TOAST_WARN, ICON_TRIANGLE_ALERT, NULL, why);
        y += ch + 16;
    }
    if (prog == PROG_CALCULIX || prog == PROG_CHRONO || prog == PROG_DEME) y += blank_banner(x, y, w, prog);
    float lw = w * 0.58f, dx = x + lw + 24, dw = w - lw - 24;
    float top = y, rowH = 64;
    y += section_head(x, y, lw, ui_cap_words("Starters and examples"), prog_info(prog)->what);
    if (!n) { ui_text(F_REG, 13.5f, "No starters for this program yet: open a folder you have (Cases > Open folder).", x, y, TH.text3); y += 30; }
    for (int i = 0; i < n; i++) {
        Rectangle rr = { x, y, lw, rowH - 6 };
        if (ui_row(ui_idn(ui_id("np-item"), i), rr, A.newSel == i)) { A.newSel = i; new_name_for(it[i].kind == 1 ? it[i].name : it[i].name); }
        ui_register(ui_idn(ui_id("np-item"), i), rr, it[i].name);
        ui_icon(it[i].kind == 1 ? ICON_BOOK_OPEN : prog_icon(prog), rr.x + 22, rr.y + rr.height / 2, 16, it[i].kind == 1 ? TH.text3 : prog_color(prog));
        ui_text_clip(F_SEMI, 14, it[i].name, rr.x + 44, rr.y + 10, rr.width - 56, TH.text);
        ui_text_clip(F_REG, 12.5f, it[i].note, rr.x + 44, rr.y + 32, rr.width - 56, TH.text3);
        y += rowH;
    }
    /* the detail */
    Rectangle dr = { dx, top, dw, 400 };
    ui_rect(dr, 12, TH.surface);
    ui_rect_lines(dr, 12, 1, TH.lineSoft);
    if (A.newSel < 0 || A.newSel >= n) {
        ui_icon(ICON_ARROW_LEFT, dr.x + 30, dr.y + 36, 18, TH.text3);
        ui_text_wrap(F_REG, 14, "Pick a starter or an example. It is written (or copied) into this program's own folder as a project of its own, "
                     "ready to set up and run.", (Rectangle){ dr.x + 24, dr.y + 60, dr.width - 48, 200 }, 21, TH.text2, true);
    } else {
        const NewItem *s = &it[A.newSel];
        float yy = dr.y + 22, xx = dr.x + 24, ww = dr.width - 48;
        if (s->kind == 3) {                                  /* a part from a file: choose it, its unit, the project's name */
            part_pick_poll();
            ui_text_clip(F_SEMI, 18, s->name, xx, yy, ww, TH.text); yy += 32;
            yy += ui_text_wrap(F_REG, 13, "The part is meshed in SALOME (quadratic tetrahedra), then Setup shows it in 3-D: click its faces to hold them "
                               "or put forces and pressures on them, pick the material, run.", (Rectangle){ xx, yy, ww, 80 }, 19, TH.text2, true) + 10;
            float bw = ui_button_width(ICON_FOLDER_OPEN, "Choose a file");
            if (ui_button(ui_id("np-part-pick"), (Rectangle){ xx, yy, bw, 34 }, ICON_FOLDER_OPEN, "Choose a file", BTN_SECONDARY)) part_pick_start(0);
            yy += 42;
            char before[PL_PATH]; pl_strlcpy(before, NP.path, sizeof before);
            ui_input(ui_id("np-part-path"), (Rectangle){ xx, yy, ww, 34 }, NP.path, sizeof NP.path, A.env.wsl ? "or a path: /mnt/c/Users/you/part.step" : "or a path to the file", INPUT_LIVE);
            if (strcmp(before, NP.path) && NP.path[0]) {           /* a path pasted: the name follows it */
                char nm[128]; pl_strlcpy(nm, pl_basename(NP.path), sizeof nm); char *dot = strrchr(nm, '.'); if (dot) *dot = 0;
                new_name_for(nm);
            }
            yy += 42;
            const char *e = strrchr(NP.path, '.');
            bool noUnit = e && (!strcasecmp(e, ".stl") || !strcasecmp(e, ".brep") || !strcasecmp(e, ".med") || !strcasecmp(e, ".unv") || !strcasecmp(e, ".hdf"));
            if (noUnit) {
                static const char *U[] = { "Millimetres", "Metres", "Inches" };
                ui_text(F_MED, 13, "The file's unit", xx, yy + 8, TH.text2);
                ui_select(ui_id("np-part-unit"), (Rectangle){ xx + 120, yy, ww - 120, 34 }, U, 3, &NP.unit);
                yy += 42;
            }
            ui_text(F_MED, 13.5f, "Name", xx, yy, TH.text); yy += 22;
            ui_input(ui_id("clone-name"), (Rectangle){ xx, yy, ww, 34 }, A.cloneName, sizeof A.cloneName, "my-part", INPUT_LIVE);
            yy += 42;
            if (A.cloneErr[0]) ui_text_wrap(F_REG, 13, A.cloneErr, (Rectangle){ xx, yy, ww, 60 }, 19, TH.err, true);
            ui_disable(!NP.path[0]);
            if (ui_button(ui_id("clone-go"), (Rectangle){ xx, dr.y + dr.height - 60, ww, 38 }, ICON_FOLDER_PLUS, "Create the study and mesh it", BTN_PRIMARY)) {
                char src[PL_PATH]; pl_strlcpy(src, NP.path, sizeof src); pl_trim_inplace(src);
                if (A.env.wsl && strlen(src) > 2 && src[1] == ':') { char cmd[PL_PATH + 40], q[PL_PATH + 8], out[PL_PATH]; pl_shell_quote(q, sizeof q, src);
                    snprintf(cmd, sizeof cmd, "wslpath -u %s", q); if (pl_run_wait(cmd, out, sizeof out) == 0) { pl_trim_inplace(out); pl_strlcpy(src, out, sizeof src); } }
                pl_trim_inplace(A.cloneName);
                char ws[PL_PATH]; app_prog_dir(prog, ws, sizeof ws);
                char dst[PL_PATH]; pl_join(dst, sizeof dst, ws, A.cloneName);
                char err[300];
                if (!A.cloneName[0] || strchr(A.cloneName, '/') || strchr(A.cloneName, ' ')) pl_strlcpy(A.cloneErr, "Use a folder name without spaces or '/'.", sizeof A.cloneErr);
                else if (pl_exists(dst)) pl_fmt_ui(A.cloneErr, sizeof A.cloneErr, "%s already exists. Pick another name.", A.cloneName);
                else if (!pl_is_file(src)) pl_fmt_ui(A.cloneErr, sizeof A.cloneErr, "%s is not a file.", src);
                else if (!pl_mkdirs(ws) || !fea_new_project(src, noUnit ? (NP.unit == 1 ? 1000 : NP.unit == 2 ? 25.4 : 1) : 1, dst, err, sizeof err)) pl_strlcpy(A.cloneErr, err, sizeof A.cloneErr);
                else {
                    pl_stat_cache_clear();
                    ui_toast(TOAST_OK, "Created %s from %s", A.cloneName, pl_basename(src));
                    NP.path[0] = 0;
                    app_rescan_cases(true);
                    app_open_case(dst, PG_SETUP);
                    fea_mesh_start(dst);
                }
            }
            ui_disable(false);
            goto detail_done;
        }
        ui_text_clip(F_SEMI, 18, s->name, xx, yy, ww, TH.text); yy += 32;
        yy += ui_text_wrap(F_REG, 13, s->note, (Rectangle){ xx, yy, ww, 80 }, 19, TH.text2, true) + 8;
        if (s->kind == 0 && PROG_TEMPLATES[s->idx].learn) {    /* what the starter teaches (C4) */
            char ln[400]; pl_fmt_ui(ln, sizeof ln, "You'll learn %s.", PROG_TEMPLATES[s->idx].learn);
            yy += ui_text_wrap(F_REG, 12.5f, ln, (Rectangle){ xx, yy, ww, 80 }, 18, TH.text3, true) + 8;
        }
        yy += 4;
        ui_text(F_MED, 13.5f, "Name", xx, yy, TH.text); yy += 24;
        ui_input(ui_id("clone-name"), (Rectangle){ xx, yy, ww, 36 }, A.cloneName, sizeof A.cloneName, "my-project", INPUT_LIVE);
        yy += 46;
        char ws[PL_PATH]; app_prog_dir(prog, ws, sizeof ws);
        char dest[PL_PATH + 300]; pl_fmt_ui(dest, sizeof dest, "Made in %s/%s (Settings > Workspace sets this folder)", ws, A.cloneName);
        yy += ui_text_wrap(F_REG, 12.5f, dest, (Rectangle){ xx, yy, ww, 60 }, 18, TH.text3, true) + 10;
        if (A.cloneErr[0]) ui_text_wrap(F_REG, 13, A.cloneErr, (Rectangle){ xx, yy, ww, 60 }, 19, TH.err, true);
        if (ui_button(ui_id("clone-go"), (Rectangle){ xx, dr.y + dr.height - 60, ww, 38 }, ICON_FOLDER_PLUS, "Create project", BTN_PRIMARY))
            new_program_case(prog, s);
    }
    detail_done:;
    return fmaxf(y, top + 420);
}

void page_new(Rectangle r)
{
    ensure_tutorials();
    UiScroll *sc = &A.scr[1];
    float top = ui_scroll_begin(sc, r);
    float x = r.x + PAGE_PAD, w = r.width - 2 * PAGE_PAD;
    float y = top + 30;
    y += page_header(x, y, w, "New case",
                     A.newProg == PROG_OPENFOAM ? "Copy a tutorial into your workspace and make it yours. Tutorials ship with OpenFOAM, so they match the version you run."
                                                : "Start a project of another program from a starter Q-Continuum writes, or from an example installed with it.");
    /* the program */
    {
        float px = x;
        for (int k = 0; k < PROG_COUNT; k++) {
            float pw = ui_text_w(F_MED, 13, prog_info(k)->name) + 46;
            if (px + pw > x + w) { px = x; y += 42; }
            Rectangle pr = { px, y, pw, 32 };
            bool on = A.newProg == k, hov = ui_hovered(pr);
            if (hov) ui_cursor(MOUSE_CURSOR_POINTING_HAND);
            Color pc = k == PROG_OPENFOAM ? TH.accent : prog_color(k);
            ui_rect(pr, 16, on ? pc : hov ? TH.hover : TH.surface);
            if (!on) ui_rect_lines(pr, 16, 1, TH.lineSoft);
            ui_icon(k == PROG_OPENFOAM ? ICON_DROPLETS : prog_icon(k), px + 18, y + 16, 14, on ? TH.textOnAccent : pc);
            ui_text(F_MED, 13, prog_info(k)->name, px + 32, y + 7, on ? TH.textOnAccent : TH.text2);
            char rid[48]; pl_fmt_ui(rid, sizeof rid, "new-prog:%s", prog_info(k)->key);
            ui_register(ui_id(rid), pr, prog_info(k)->name);
            if (ui_clicked(pr) && A.newProg != k) { A.newProg = k; A.newSel = -1; A.cloneErr[0] = 0; }
            px += pw + 8;
        }
        y += 52;
    }
    if (A.newProg != PROG_OPENFOAM) {
        y = new_program_section(x, y, w, A.newProg);
        ui_scroll_end(sc, y - top + 40);
        return;
    }

    if (A.tut.n == 0) {
        const char *msg = "No tutorials were found. They are installed with OpenFOAM (the openfoam2606-default package includes them). "
                          "Check the OpenFOAM installation in Settings.";
        float ch = callout_height(w, "Tutorials not found", msg);
        callout((Rectangle){ x, y, w, ch }, TOAST_WARN, ICON_TRIANGLE_ALERT, "Tutorials not found", msg);
        y += ch + 20;
        ui_scroll_end(sc, y - top + 40);
        return;
    }

    /* starters */
    int idx[N_STARTERS], ns = 0, st[N_STARTERS];
    for (int i = 0; i < N_STARTERS; i++) {
        int f = -1;
        for (int k = 0; k < 3 && STARTERS[i].suffix[k] && f < 0; k++) f = tutorials_find(&A.tut, STARTERS[i].suffix[k]);
        if (f >= 0) { idx[ns] = f; st[ns] = i; ns++; }
    }
    y += blank_banner(x, y, w, PROG_OPENFOAM);
    if (ns) {
        y += section_head(x, y, w, "Good places to start", "One case for each kind of physics this app is set up for.");
        float gap = 16;
        int cols = w > 1100 ? 3 : 2;
        float cw = (w - gap * (cols - 1)) / cols, chh = 184;
        for (int i = 0; i < ns; i++) {
            // NOLINTNEXTLINE(bugprone-integer-division): row and column indices
            Rectangle cr = { x + (float)(i % cols) * (cw + gap), y + (float)(i / cols) * (chh + gap), cw, chh };   /* column, row */
            starter_card(cr, st[i], idx[i]);
        }
        /* 4.4: a case written from the nozzle exit state, not a tutorial */
        // NOLINTNEXTLINE(bugprone-integer-division): row and column indices
        Rectangle pr = { x + (float)(ns % cols) * (cw + gap), y + (float)(ns / cols) * (chh + gap), cw, chh };
        {
            UiId id = ui_id("starter-plume");
            bool hov = ui_hovered(pr);
            float h = ui_anim(id, hov ? 1.f : 0.f, 7.f);
            Color cc = TH.cat[1];
            Rectangle r = pr;
            if (TH.lcars) { lc_panel(r, cc, h * 0.6f, false); r.x += 16; r.width -= 16; }
            else { ui_rect(r, 12, TH.surface); ui_rect_lines(r, 12, 1, ui_mix(TH.lineSoft, TH.line, h)); }
            ui_icon(ICON_GAUGE, r.x + 26, r.y + 28, 18, cc);
            ui_text_clip(F_SEMI, 15, "Plume on a surface", r.x + 46, r.y + 18, r.width - 64, TH.text);
            ui_text_wrap(F_REG, 13, "An under-expanded jet hits a flat plate: set from nozzle exit Mach, p, T and stand-off height.",
                         (Rectangle){ r.x + 18, r.y + 50, r.width - 36, 60 }, 19, TH.text2, true);
            ui_badge(r.x + 18, r.y + r.height - 34, NULL, "rhoCentralFoam", TH.lcars ? cc : TH.text2, TH.lineSoft);
            ui_register(id, pr, "Plume on a surface");
            if (hov) ui_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (ui_clicked(pr)) { A.modal = MD_PLUME; }
        }
        ns++;
        /* a coupled case from two of the user's cases (preCICE CHT) */
        // NOLINTNEXTLINE(bugprone-integer-division): row and column indices
        Rectangle qr = { x + (float)(ns % cols) * (cw + gap), y + (float)(ns / cols) * (chh + gap), cw, chh };
        {
            UiId id = ui_id("starter-couple");
            bool hov = ui_hovered(qr);
            float h = ui_anim(id, hov ? 1.f : 0.f, 7.f);
            Color cc = TH.cat[3];
            Rectangle r = qr;
            if (TH.lcars) { lc_panel(r, cc, h * 0.6f, false); r.x += 16; r.width -= 16; }
            else { ui_rect(r, 12, TH.surface); ui_rect_lines(r, 12, 1, ui_mix(TH.lineSoft, TH.line, h)); }
            ui_icon(ICON_GIT_FORK, r.x + 26, r.y + 28, 18, cc);
            ui_text_clip(F_SEMI, 15, "Couple two cases", r.x + 46, r.y + 18, r.width - 64, TH.text);
            ui_text_wrap(F_REG, 13, "A fluid case and a solid case made into one conjugate-heat-transfer run through preCICE.",
                         (Rectangle){ r.x + 18, r.y + 50, r.width - 36, 60 }, 19, TH.text2, true);
            ui_badge(r.x + 18, r.y + r.height - 34, NULL, "preCICE", TH.lcars ? cc : TH.text2, TH.lineSoft);
            ui_register(id, qr, "Couple two cases");
            if (hov) ui_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (ui_clicked(qr)) A.modal = MD_CPL_BUILD;
        }
        ns++;
        /* plan A2: starters written from scratch whose answer is exact (teachcases.c) */
        for (int k = 0; k < 2; k++) {
            // NOLINTNEXTLINE(bugprone-integer-division): row and column indices
            Rectangle tr = { x + (float)(ns % cols) * (cw + gap), y + (float)(ns / cols) * (chh + gap), cw, chh };
            UiId id = ui_id(k ? "starter-flow" : "starter-bar");
            bool hov = ui_hovered(tr);
            float h = ui_anim(id, hov ? 1.f : 0.f, 7.f);
            Color cc = TH.cat[k ? 0 : 2];
            Rectangle r = tr;
            if (TH.lcars) { lc_panel(r, cc, h * 0.6f, false); r.x += 16; r.width -= 16; }
            else { ui_rect(r, 12, TH.surface); ui_rect_lines(r, 12, 1, ui_mix(TH.lineSoft, TH.line, h)); }
            const char *title = k ? TC_FLOW_TITLE : TC_BAR_TITLE;
            ui_icon(k ? ICON_WAVES : ICON_THERMOMETER, r.x + 26, r.y + 28, 18, cc);
            ui_text_clip(F_SEMI, 15, title, r.x + 46, r.y + 18, r.width - 64, TH.text);
            float ty = r.y + 50 + ui_text_wrap(F_REG, 13, k ? TC_FLOW_DESC : TC_BAR_DESC, (Rectangle){ r.x + 18, r.y + 50, r.width - 36, 60 }, 19, TH.text2, true);
            ui_text_wrap(F_REG, 12.5f, k ? "You'll learn: the Peclet number, where diffusion wins" : "You'll learn: the heat equation and the Fourier number",
                         (Rectangle){ r.x + 18, ty + 4, r.width - 36, 40 }, 17, TH.text3, true);
            ui_badge(r.x + 18, r.y + r.height - 34, NULL, k ? "scalarTransportFoam · exact answer" : "laplacianFoam · exact answer", TH.lcars ? cc : TH.text2, TH.lineSoft);
            ui_register(id, tr, title);
            if (hov) ui_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (ui_clicked(tr)) {
                char ws[PL_PATH], dst[PL_PATH], err[300], name[64];
                pl_expand_home(ws, sizeof ws, A.set.workspace);
                const char *base = k ? "carried-by-flow" : "bar-conduction";
                pl_strlcpy(name, base, sizeof name);
                for (int n = 2; n < 100; n++) { pl_join(dst, sizeof dst, ws, name); if (!pl_exists(dst)) break; snprintf(name, sizeof name, "%s-%d", base, n); }
                pl_join(dst, sizeof dst, ws, name);
                if (!pl_mkdirs(dst) || !(k ? tc_flow_write(dst, err, sizeof err) : tc_bar_write(dst, err, sizeof err))) ui_toast(TOAST_ERR, "Not made: %s", err);
                else { ui_toast(TOAST_OK, "Made %s: Run makes the mesh and solves it", name); app_rescan_cases(true); app_open_case(dst, PG_OVERVIEW); }
            }
            ns++;
        }
        /* the engine cylinder (docs/ENGINE_PLAN.md E1) */
        // NOLINTNEXTLINE(bugprone-integer-division): row and column indices
        engine_new_case_card((Rectangle){ x + (float)(ns % cols) * (cw + gap), y + (float)(ns / cols) * (chh + gap), cw, chh });
        ns++;
        // NOLINTNEXTLINE(bugprone-integer-division): whole rows
        y += (float)((ns + cols - 1) / cols) * (chh + gap) + 18;
    }

    /* browser + detail */
    char head[96]; snprintf(head, sizeof head, "All tutorials");
    char desc[PL_PATH + 64]; snprintf(desc, sizeof desc, "%d cases in %s", A.tut.n, A.tut.root);
    y += section_head(x, y, w, head, desc);
    float lw = w * 0.58f, dx = x + lw + 24, dw = w - lw - 24;
    ui_input(ui_id("tut-search"), (Rectangle){ x, y, lw * 0.6f, 36 }, A.tutSearch, sizeof A.tutSearch, "Search by name, solver or path", INPUT_LIVE | INPUT_SEARCH);
    /* group filter */
    static const char *groupsBuf[64];
    static char groupNames[64][64];
    int ng = 0;
    groupsBuf[ng++] = "All groups";
    for (int i = 0; i < A.tut.n && ng < 64; i++) {
        bool seen = false;
        for (int k = 1; k < ng; k++) if (!strcmp(groupNames[k], A.tut.t[i].group)) seen = true;
        if (!seen) { snprintf(groupNames[ng], 64, "%s", A.tut.t[i].group); groupsBuf[ng] = groupNames[ng]; ng++; }
    }
    if (A.tutGroup >= ng) A.tutGroup = 0;
    ui_select(ui_id("tut-group"), (Rectangle){ x + lw * 0.6f + 10, y, lw * 0.4f - 10, 36 }, groupsBuf, ng, &A.tutGroup);
    float listTop = y + 48, listH = 460;
    Rectangle lr = { x, listTop, lw, listH };
    ui_rect(lr, 12, TH.surface);
    ui_rect_lines(lr, 12, 1, TH.lineSoft);
    UiScroll *ls = &A.scr[2];
    float ly = ui_scroll_begin(ls, ui_inset(lr, 4, 4)) + 4;
    int nShown = 0;
    float rowH = 50;
    for (int i = 0; i < A.tut.n; i++) {
        const Tutorial *t = &A.tut.t[i];
        if (A.tutGroup > 0 && strcmp(t->group, groupsBuf[A.tutGroup])) continue;
        if (A.tutSearch[0] && !pl_contains_ci(t->rel, A.tutSearch) && !pl_contains_ci(t->solver, A.tutSearch)) continue;
        Rectangle rr = { lr.x + 8, ly + nShown * rowH, lr.width - 24, rowH - 4 };
        nShown++;
        if (rr.y + rowH < lr.y || rr.y > lr.y + lr.height) continue;
        if (ui_row(ui_idn(ui_id("tut-row"), i), rr, A.tutSel == i)) select_tutorial(i);
        DrawCircleV((Vector2){ rr.x + 16, rr.y + rr.height / 2 }, 4, cat_color(t->cat));
        float sw = ui_text_w(F_MONO, 12, t->solver);
        ui_text_clip(F_MED, 13.5f, t->name, rr.x + 32, rr.y + 7, rr.width - sw - 60, TH.text);
        ui_text_clip(F_REG, 12, t->rel, rr.x + 32, rr.y + 26, rr.width - sw - 60, TH.text3);
        ui_text(F_MONO, 12, t->solver, rr.x + rr.width - sw - 12, rr.y + 15, TH.text2);
    }
    if (!nShown) ui_text(F_REG, 13.5f, "No tutorials match.", lr.x + 20, lr.y + 20, TH.text3);
    ui_scroll_end(ls, nShown * rowH + 8);

    /* detail */
    Rectangle dr = { dx, listTop, dw, listH };
    ui_rect(dr, 12, TH.surface);
    ui_rect_lines(dr, 12, 1, TH.lineSoft);
    if (A.tutSel < 0 || A.tutSel >= A.tut.n) {
        ui_icon(ICON_ARROW_LEFT, dr.x + 30, dr.y + 36, 18, TH.text3);
        ui_text_wrap(F_REG, 14, "Pick a tutorial from the list or a starter above. It is copied into your workspace, "
                     "so the original stays untouched.", (Rectangle){ dr.x + 24, dr.y + 60, dr.width - 48, 200 }, 21, TH.text2, true);
    } else {
        const Tutorial *t = &A.tut.t[A.tutSel];
        float yy = dr.y + 22, xx = dr.x + 24, ww = dr.width - 48;
        ui_text_clip(F_SEMI, 18, t->name, xx, yy, ww, TH.text); yy += 32;
        float bx = xx;
        bx += ui_badge(bx, yy, cat_icon(t->cat), category_name(t->cat), cat_color(t->cat), ui_alpha(cat_color(t->cat), 0.14f)) + 6;
        bx += ui_badge(bx, yy, NULL, t->solver, TH.text2, TH.lineSoft) + 6;
        if (t->hasAllrun) ui_badge(bx, yy, ICON_WORKFLOW, "Allrun script", TH.text2, TH.lineSoft);
        yy += 38;
        ui_text(F_MED, 12.5f, "Source", xx, yy, TH.text3); yy += 19;
        ui_text_wrap(F_MONO, 12.5f, t->rel, (Rectangle){ xx, yy, ww, 60 }, 18, TH.text2, true);
        yy += 44;
        ui_text(F_MED, 13.5f, "Case name", xx, yy, TH.text); yy += 24;
        ui_input(ui_id("clone-name"), (Rectangle){ xx, yy, ww, 36 }, A.cloneName, sizeof A.cloneName, "my-case", INPUT_LIVE);
        yy += 46;
        char ws[PL_PATH]; pl_expand_home(ws, sizeof ws, A.set.workspace);
        char dest[PL_PATH + 300]; pl_fmt_ui(dest, sizeof dest, "Copied to %s/%s", ws, A.cloneName);
        yy += ui_text_wrap(F_REG, 12.5f, dest, (Rectangle){ xx, yy, ww, 60 }, 18, TH.text3, true) + 10;
        if (A.cloneErr[0]) ui_text_wrap(F_REG, 13, A.cloneErr, (Rectangle){ xx, yy, ww, 60 }, 19, TH.err, true);
        if (ui_button(ui_id("clone-go"), (Rectangle){ xx, dr.y + dr.height - 60, ww, 38 }, ICON_GIT_FORK, "Create case", BTN_PRIMARY)) do_clone();
    }
    y = listTop + listH + 30;
    ui_scroll_end(sc, y - top + 20);
}

/* a case or project made from a starter: "<title>: what it teaches" with what to expect, until "Got it" (writes
   .qc-starter-seen); returns the height used (W8, C4) */
float app_starter_callout(const char *casePath, float x, float y, float w)
{
    char st[96], ln[400], ex[700];
    char hide[PL_PATH]; pl_join(hide, sizeof hide, casePath, ".qc-starter-seen");
    if (!app_starter_info(casePath, st, sizeof st, ln, sizeof ln, ex, sizeof ex) || pl_is_file(hide)) return 0;
    char t[160], d[1200]; pl_fmt_ui(t, sizeof t, "%s: what it teaches", st);
    pl_fmt_ui(d, sizeof d, "You'll learn %s. What to expect: %s", ln, ex);
    float bw = ui_button_width(NULL, "Got it"), cw = w - bw - 16;
    float ch = callout_height(cw, t, d);
    callout((Rectangle){ x, y, cw, ch }, TOAST_INFO, ICON_BOOK_OPEN, t, d);
    if (ui_button(ui_id("ov-starter-seen"), (Rectangle){ x + w - bw, y + (ch - 32) / 2, bw, 32 }, NULL, "Got it", BTN_GHOST)) pl_touch(hide);
    return ch + 20;
}
