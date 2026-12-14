/* page_meshimprove.c -- iterative meshing (2026-12-14, the user, after a y+ remesh gave a mesh failing 5 checks: "Allow
   for iterative meshing as well, trying to get the quality better and better").

   After a Generate with snappyHexMesh in 3-D that fails checkMesh (or leaves snappy's illegal faces), up to the STL
   mesher's improve_passes more passes run, each changing one thing chosen from where it went wrong (meshimprove.h): the
   layer stage again on the kept snapped mesh with a thinner stack, fewer layers, none; or the whole mesh with more
   snapping, then finer surface cells. The best pass so far is copied to mesher/improve/best (its polyMesh, settings,
   dictionaries and logs) and put back at the end when a later pass came out worse. Improve the mesh starts the same
   loop from the mesh on disk. Each job starts from meshimp_tick, never from inside the end of another. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "page_stlmesh_int.h"
#include "meshimprove.h"

#define MI_MAX 13
#define BEST_DIR "mesher/improve/best"

enum { ST_IDLE = 0, ST_WATCH, ST_KEEP_NEXT, ST_KEEPING, ST_NEXT, ST_RESTORE_NEXT, ST_RESTORING };
static struct {
    int      stage;
    char     path[PL_PATH];
    bool     loop;              /* passes after the first under way (else: watching a Generate)     */
    bool     applies;           /* the Generate watched is one the loop can improve                 */
    int      n, best;           /* passes recorded; the best (-1 none)                              */
    bool     bestKept;          /* the best is copied to BEST_DIR                                   */
    MeshPass pass[MI_MAX];
    char     what[MI_MAX][300]; /* what each pass changed                                           */
    char     why[600];          /* how it ended                                                     */
    unsigned tried;
    time_t   passStart;         /* logs older than this are another pass's                          */
    char     pending[300];      /* the change the next pass makes                                   */
} MI;

static char *read_if_new(const char *dir, const char *name, time_t since)
{
    char p[PL_PATH]; pl_join(p, sizeof p, dir, name);
    struct stat st;
    if (stat(p, &st) != 0 || (since && st.st_mtime < since)) return NULL;
    return pl_read_file(p, NULL);
}

/* the pass that just ended, from its logs: the layer stage's only when it ran in this pass (a pass without layers meshes
   in one stage and leaves an older log.snappyLayers); the snap stage's always (a layers-only pass starts from it) */
static void read_pass(MeshPass *p, time_t since)
{
    char *sn = read_if_new(MI.path, "log.snappyHexMesh", 0), *ly = read_if_new(MI.path, "log.snappyLayers", since),
         *ck = read_if_new(MI.path, "log.checkMesh", since);
    mi_read(sn, ly, ck, p);
    free(sn); free(ly); free(ck);
}

static bool same_case(const char *p) { return MI.path[0] && !strcmp(p, MI.path); }

bool meshimp_busy(const char *casePath) { return MI.stage != ST_IDLE && same_case(casePath); }

/* runnable: checkMesh passes (snappy's own illegal faces are against its stricter limits while meshing: worth improving,
   not a reason to hold a run back) */
bool meshimp_ok(const char *casePath)
{
    if (same_case(casePath) && MI.n > 0) {
        const MeshPass *p = &MI.pass[MI.best >= 0 && MI.stage == ST_IDLE ? MI.best : MI.n - 1];
        return !p->have || !p->severe;
    }
    char *ck = read_if_new(casePath, "log.checkMesh", 0);
    MeshPass p; mi_read(NULL, NULL, ck, &p); free(ck);
    return !p.have || !p.severe;                           /* no check on disk: nothing known against it */
}

static void finish_as(const char *why, bool ended)
{
    MI.stage = ST_IDLE; MI.loop = false;
    pl_strlcpy(MI.why, why ? why : "", sizeof MI.why);
    if (!why || !*why) return;
    if (!ended || MI.best < 0 || MI.n < 1) { ui_toast(TOAST_WARN, "%s", why); return; }   /* a toast holds 240 characters: the panel has it all */
    char s[200]; mi_summary(&MI.pass[MI.best], s, sizeof s);
    bool sev = MI.pass[MI.best].severe;
    ui_toast(sev ? TOAST_WARN : TOAST_OK, "%s after %d pass%s, pass %d kept: %s", sev ? "Mesh still fails checkMesh" : mi_clean(&MI.pass[MI.best]) ? "Mesh OK" : "Mesh runs",
             MI.n, MI.n == 1 ? "" : "es", MI.best + 1, s);
}
static void finish(const char *why) { finish_as(why, false); }      /* stopped, or could not go on: why */
static void finish_done(const char *why) { finish_as(why, true); }  /* the loop's end: the best pass, in short */

/* what comes after pass n-1: done, another pass (keeping this one first if it is the best), or the best put back */
static void after_pass(void)
{
    int k = MI.n - 1;
    const MeshPass *p = &MI.pass[k];
    bool better = MI.best < 0 || mi_cmp(p, &MI.pass[MI.best]) < 0;
    if (better) { MI.best = k; MI.bestKept = false; }
    char s[200]; mi_summary(&MI.pass[MI.best], s, sizeof s);
    if (mi_clean(p)) {
        char t[300]; pl_fmt_ui(t, sizeof t, "The mesh passes checkMesh after %d passes: %s", k + 1, s);
        finish_done(k ? t : NULL);
        return;
    }
    if (!A.cs || !same_case(A.cs->s.path)) { finish(NULL); return; }
    int limit = stlmesh_improve_passes(A.cs);
    if (!MI.loop && (!MI.applies || limit <= 0)) { finish(NULL); return; }   /* not improving: the Quality tab says what failed */
    MI.loop = true;
    /* is there a change left to try? (worked out again on the settings when the pass starts) */
    MeshCfg m; double h; bool even; MiChange ch; MeshOverrides ov; mo_init(&ov);
    bool more = k < limit && stlmesh_improve_cfg(A.cs, &m, &h, &even) && mi_next(p, MI.tried, &m, h, even, &ov, &ch);
    mo_free(&ov);
    if (more) { MI.stage = MI.bestKept ? ST_NEXT : ST_KEEP_NEXT; return; }
    char t[600];
    if (!MI.pass[MI.best].severe)
        pl_fmt_ui(t, sizeof t, "After %d passes (%s) the best, pass %d, is %s: %s. No cells inside out: it runs, and the faces checkMesh "
                  "flags are worth a look (Quality)", MI.n, k >= limit ? "all the passes allowed" : "nothing left to change but losing the layers",
                  MI.best + 1, MI.best == k ? "this one" : "put back", s);
    else
        pl_fmt_ui(t, sizeof t, "The mesh still fails checkMesh after %d pass%s (%s): the best, pass %d, is %s: %s", MI.n, MI.n == 1 ? "" : "es",
                  k >= limit ? "all the passes allowed" : "nothing left to change", MI.best + 1, MI.best == k ? "this one" : "put back", s);
    pl_strlcpy(MI.why, t, sizeof MI.why);
    if (MI.best != k && MI.bestKept) MI.stage = ST_RESTORE_NEXT;
    else finish_done(t);
}

void meshimp_note_generate(Case *c, bool applies)
{
    if (MI.stage != ST_IDLE && MI.stage != ST_WATCH) return;
    memset(&MI, 0, sizeof MI);
    pl_strlcpy(MI.path, c->s.path, sizeof MI.path);
    MI.applies = applies; MI.best = -1;
    MI.stage = ST_WATCH;
    MI.passStart = time(NULL) - 1;
    pl_strlcpy(MI.what[0], "Generate", sizeof MI.what[0]);
}

void meshimp_on_job_finished(const Job *j)
{
    if (MI.stage == ST_IDLE || !same_case(j->casePath)) return;
    if (MI.stage == ST_WATCH && !strcmp(j->title, "Mesh")) {
        if (j->failed || j->stopped) {
            if (MI.loop && MI.bestKept) { pl_strlcpy(MI.why, j->stopped ? "Improving stopped: the best mesh so far put back" : "A pass failed: the best mesh so far put back", sizeof MI.why); MI.stage = ST_RESTORE_NEXT; }
            else finish(MI.loop ? (j->stopped ? "Improving stopped" : "A pass failed (its log on the Run page says why)") : NULL);
            return;
        }
        if (MI.n >= MI_MAX) { finish(NULL); return; }
        read_pass(&MI.pass[MI.n], MI.passStart);
        MI.n++;
        after_pass();
    } else if (MI.stage == ST_KEEPING) {
        if (j->failed || j->stopped) { finish("Could not keep a copy of the best mesh (disk full?): improving stopped"); return; }
        MI.bestKept = true;
        MI.stage = ST_NEXT;
    } else if (MI.stage == ST_RESTORING) {
        stlmesh_reload_cfg(A.cs);
        case_rescan(A.cs);
        if (j->failed) finish("Could not put the best mesh back: mesher/improve/best has it");
        else if (!strncmp(MI.why, "After ", 6) || !strncmp(MI.why, "The mesh still", 14)) finish_done(MI.why);
        else finish(MI.why);
    }
}

static void start_copy(const char *title, const char *label, const char *cmd)
{
    job_reset(A.cj, title);
    job_add(A.cj, "copy", label, cmd, "log.meshImprove", false);
    A.cj->procs = 1;
    if (!job_start(A.cj, MI.path, app_bashrc(), GetTime())) finish("Could not start copying the mesh: improving stopped");
}

void meshimp_tick(void)
{
    if (MI.stage != ST_KEEP_NEXT && MI.stage != ST_NEXT && MI.stage != ST_RESTORE_NEXT) return;
    if (!A.cs || strcmp(A.cs->s.path, MI.path)) { finish("Another case was opened: improving the mesh stopped"); return; }
    if (A.cj->active) return;
    Case *c = A.cs;
    if (MI.stage == ST_KEEP_NEXT) {                        /* the best so far, copied before it is meshed over */
        const MeshPass *b = &MI.pass[MI.best];
        char cmd[1600];
        snprintf(cmd, sizeof cmd,
                 "D=" BEST_DIR "; rm -rf $D && mkdir -p $D/system && cp -r constant/polyMesh $D/ && cp mesher/mesher.ini mesher/mesh.sig $D/ || exit 1\n"
                 "if [ -f mesher/advanced.ini ]; then cp mesher/advanced.ini $D/; fi\n"
                 "for f in system/snappyHexMeshDict* system/meshQualityDict system/blockMeshDict; do [ -f $f ] && cp $f $D/system/; done\n"
                 "for f in log.snappyHexMesh log.checkMesh %s; do [ -f $f ] && cp $f $D/; done\n"
                 "echo 'Q-Continuum: pass %d kept in " BEST_DIR " (the best so far)'", b->layerIllegal >= 0 ? "log.snappyLayers" : "", MI.best + 1);
        MI.stage = ST_KEEPING;
        start_copy("Keep the best mesh", "The best mesh so far, copied", cmd);
        return;
    }
    if (MI.stage == ST_RESTORE_NEXT) {
        char cmd[1600];
        snprintf(cmd, sizeof cmd,
                 "D=" BEST_DIR "; [ -d $D/polyMesh ] || exit 1\n"
                 "rm -rf constant/polyMesh processor* && cp -r $D/polyMesh constant/ && cp $D/mesher.ini $D/mesh.sig mesher/ || exit 1\n"
                 "if [ -f $D/advanced.ini ]; then cp $D/advanced.ini mesher/; else rm -f mesher/advanced.ini; fi\n"
                 "cp $D/system/* system/ 2>/dev/null\n"
                 "rm -f log.snappyLayers; for f in log.snappyHexMesh log.checkMesh log.snappyLayers; do [ -f $D/$f ] && cp $D/$f .; done\n"
                 "touch log.checkMesh; echo 'Q-Continuum: put back pass %d, the best'", MI.best + 1);
        MI.stage = ST_RESTORING;
        start_copy("Put back the best mesh", "The best mesh, put back", cmd);
        return;
    }
    /* the next pass: one change, from where the last one went wrong */
    MeshCfg m; double h; bool even; MiChange ch; MeshOverrides ov; mo_init(&ov); mo_load(c->s.path, &ov);
    const MeshPass *last = &MI.pass[MI.n - 1];
    if (!stlmesh_improve_cfg(c, &m, &h, &even) || !mi_next(last, MI.tried, &m, h, even, &ov, &ch)) {
        mo_free(&ov); finish("Nothing left to change: improving the mesh stopped"); return;
    }
    MI.tried |= 1u << ch.step;
    if (ch.step == MI_SNAP_ITERS && !mo_save(c->s.path, &ov)) { mo_free(&ov); finish("Could not write mesher/advanced.ini: improving stopped"); return; }
    mo_free(&ov);
    pl_strlcpy(MI.what[MI.n], ch.what, sizeof MI.what[MI.n]);
    MI.passStart = time(NULL) - 1;
    MI.stage = ST_WATCH;
    if (!stlmesh_improve_pass(c, &m, ch.layersOnly)) {
        if (MI.bestKept) { pl_strlcpy(MI.why, "A pass could not start: the best mesh put back", sizeof MI.why); MI.stage = ST_RESTORE_NEXT; }
        else finish("A pass could not start: improving the mesh stopped");
        return;
    }
    ui_toast(TOAST_INFO, "Improving the mesh, pass %d: %s", MI.n + 1, ch.what);
}

static void start_after_clean(void) { if (A.cs) meshimp_start(A.cs); }

bool meshimp_start(Case *c)
{
    if (A.cj->active) return false;
    case_rescan(c);
    if (case_has_results(&c->s)) {                        /* each pass meshes again: the results on this mesh go first */
        app_clean_then("Improving the mesh meshes it again, pass after pass: the results computed on this one go first.", start_after_clean);
        return false;
    }
    MeshCfg m; double h; bool even;
    if (!stlmesh_improve_cfg(c, &m, &h, &even)) { ui_toast(TOAST_WARN, "Improving works on snappyHexMesh meshes in 3-D made by the STL mesher"); return false; }
    memset(&MI, 0, sizeof MI);
    pl_strlcpy(MI.path, c->s.path, sizeof MI.path);
    MI.applies = true; MI.best = -1; MI.loop = true;
    pl_strlcpy(MI.what[0], "The mesh on disk", sizeof MI.what[0]);
    read_pass(&MI.pass[0], 0);
    if (!MI.pass[0].have) { MI.path[0] = 0; ui_toast(TOAST_WARN, "There is no checkMesh result to improve on: Generate the mesh first"); return false; }
    MI.n = 1;
    if (stlmesh_improve_passes(c) <= 0) stlmesh_set_improve_passes(c, 4);
    after_pass();
    return MI.stage != ST_IDLE;
}

float meshimp_panel(Case *c, float x, float y, float w)
{
    float y0 = y;
    bool mine = same_case(c->s.path) && MI.n > 0 && (MI.loop || MI.n > 1 || MI.why[0]);
    if (mine) {
        char t[200];
        bool busy = MI.stage != ST_IDLE;
        if (busy) pl_fmt_ui(t, sizeof t, "Improving the mesh: pass %d of up to %d", MI.n + (MI.stage == ST_WATCH ? 1 : 0), stlmesh_improve_passes(c) + 1);
        else pl_strlcpy(t, "Improving the mesh", sizeof t);
        y += section_head(x, y + 6, w, t, busy ? "Each pass changes one thing, from where the last one went wrong; the best is kept."
                                              : MI.why) + 6;
        for (int i = 0; i < MI.n + (MI.stage == ST_WATCH && MI.loop ? 1 : 0) && i < MI_MAX; i++) {
            char s[200], row[600];
            if (i < MI.n) mi_summary(&MI.pass[i], s, sizeof s); else pl_strlcpy(s, "meshing ...", sizeof s);
            pl_fmt_ui(row, sizeof row, "%d. %s", i + 1, MI.what[i]);
            bool best = i == MI.best && i < MI.n;
            Color col = i < MI.n && mi_clean(&MI.pass[i]) ? TH.ok : best ? TH.text : TH.text2;
            float th = ui_text_wrap(F_SEMI, 13.5f, row, (Rectangle){ x, y, w * 0.55f, 60 }, 19, col, true);
            char s2[240]; pl_fmt_ui(s2, sizeof s2, "%s%s", s, best ? "  (best)" : "");
            float th2 = ui_text_wrap(F_REG, 13, s2, (Rectangle){ x + w * 0.57f, y, w * 0.43f, 60 }, 19, best ? TH.text : TH.text3, true);
            y += fmaxf(th, th2) + 8;
        }
        if (busy && MI.loop) {
            float bw = ui_button_width(ICON_SQUARE, "Stop improving");
            if (ui_button(ui_id("mi-stop"), (Rectangle){ x, y, bw, 34 }, ICON_SQUARE, "Stop improving", BTN_GHOST) && A.cj->active) job_stop(A.cj, GetTime());
            y += 46;
        }
    }
    if (!A.cj->active && MI.stage == ST_IDLE && c->s.meshed && !(same_case(c->s.path) && MI.n > 0 ? mi_clean(&MI.pass[MI.best >= 0 ? MI.best : MI.n - 1]) : meshimp_ok(c->s.path))) {
        MeshCfg m; double h; bool even;
        if (stlmesh_improve_cfg(c, &m, &h, &even)) {
            float bw = ui_button_width(ICON_SPARKLES, "Improve the mesh");
            if (ui_button(ui_id("mi-start"), (Rectangle){ x, y, bw, 36 }, ICON_SPARKLES, "Improve the mesh", BTN_PRIMARY)) meshimp_start(c);
            ui_tooltip((Rectangle){ x, y, bw, 36 }, "checkMesh fails on this mesh: pass after pass, change one thing (a thinner layer stack, fewer layers, "
                                                   "more snapping, finer surface cells) and keep the best");
            y += 50;
        }
    }
    return y - y0;
}
