/* page_yfix.c -- the mid-run y+ fix (2026-12-14, the user: "can you implement like a mid run-y+ adjustment? Like a,
   would you like to stop and remesh to fix y+? and then automatically calculate and remesh to get optimized y+?").

   While a run writes its walls' y+ (the setup's yPlus function object) and the mean has settled off target, a band over
   the run chart says so, with the first cell the measured y+ asks for (wallyplus.h wp_rescale: y+ scales with the
   first cell's height) and the STL mesher's prism layers that give it. "Stop, remesh and rerun" sets those layers,
   stops the run, moves its results to the case's trash, generates the mesh, writes the case files for it and starts
   the run over. Each stage waits for the job before it to end: yfix_on_job_finished notes it, yfix_tick (each frame)
   starts the next, so nothing starts from inside the end of another job. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "simsetup.h"
#include "wallyplus.h"
#include "yplus.h"
#include "page_run_int.h"

enum { YF_IDLE = 0, YF_STOPPING, YF_REMESH, YF_MESHING, YF_RUN };
static struct {
    int    stage;
    char   path[PL_PATH];
    double h;                 /* the first cell asked for                  */
    int    layers, refined;
    bool   remesh;            /* false: the walls resolved on this mesh, no new one */
    double at;                /* when the stage began                       */
    char   notNow[PL_PATH];   /* "Not now" for this case, until it reopens  */
} YF;

typedef struct { double avg, max, target, hOld, hNew; WallLayerPlan lp; bool resolved, switchWalls; } YfPlan;

/* the fix for the open case, if one applies: an STL mesh of these settings, a target, a measured y+. Wall functions
   with a y+ that already suits resolved walls (2 or less on average, 5 at most): resolve them, no new mesh (k-omega
   SST's automatic walls are wall functions, and its y+ on a mesh with layers is often there). Otherwise a first cell
   the layers can give: no thicker than half the surface cells they sit on (a first cell of 80 mm on 2 mm layers is
   not a mesh). */
static bool yf_plan(Case *c, YfPlan *p)
{
    memset(p, 0, sizeof *p);
    if (!chart_yplus_now(&p->avg, &p->max) || !setup_wall_target(c, &p->target, &p->resolved)) return false;
    double first = 0, cell = 0; int n = 0;
    bool lay = stlmesh_wall_layers(c, &first, &n, &cell);
    if (!(cell > 0) || stlmesh_mesh_current(c) != 1) return false;
    p->hOld = lay && first > 0 ? first : cell;
    if (!p->resolved && p->avg < 30 && p->avg <= 2 && p->max <= 5 && setup_can_resolve_walls(c)) { p->switchWalls = true; return true; }
    p->hNew = wp_rescale(p->hOld, p->avg, p->max, p->target, p->resolved);
    /* better: each wall's friction velocity from its y+ and the cells the mesh really has there (page_yplus.c), not the height the
       settings ask for: bare walls' thick cells raised the mean y+ and asked for ever thinner layers */
    const YplusNow *o = yplus_now(c);
    if (o && o->measured && o->lc && !o->g.noLog && o->want > 0) { p->hOld = o->lc->firstMed; p->hNew = o->want; }
    return p->hNew > 0 && stlmesh_plan_wall_layers(c, p->hNew, &p->lp);   /* (refines the walls' cells when the layers need it) */
}

static const char *len_s(double m)
{
    static char b[2][32]; static int k;
    char *o = b[k++ & 1];
    if (m < 1e-3) snprintf(o, 32, "%.3g µm", m * 1e6); else snprintf(o, 32, "%.3g mm", m * 1e3);
    return o;
}

static void yf_cancel(const char *why)
{
    if (why) ui_toast(TOAST_WARN, "y+ fix: %s", why);
    YF.stage = YF_IDLE;
}

float yfix_band(Case *c, Rectangle r)
{
    if (!c) return 0;
    bool mine = YF.stage != YF_IDLE && !strcmp(YF.path, c->s.path);
    char t[900];
    if (mine) {                                            /* under way: where it is */
        const char *what = YF.stage == YF_STOPPING ? "stopping the run" : YF.stage == YF_REMESH ? "cleaning the results" :
                           YF.stage == YF_MESHING ? "meshing again" : "starting the run over";
        if (YF.remesh)
            pl_fmt_ui(t, sizeof t, "Fixing the walls' y+: %s. The STL mesher now has %d prism layers from a first cell of %s%s; the run starts over on that mesh.",
                      what, YF.layers, len_s(YF.h), YF.refined ? YF.refined == 1 ? ", its walls' cells refined a level" : ", its walls' cells refined" : "");
        else pl_fmt_ui(t, sizeof t, "Fixing the walls' y+: %s. The walls are now resolved (Physics > Setup, Models: Walls); the run starts over on this mesh.", what);
        float h = callout_height(r.width, NULL, t);
        callout((Rectangle){ r.x, r.y, r.width, h }, TOAST_INFO, ICON_LAYERS, NULL, t);
        return h + 10;
    }
    if (YF.stage != YF_IDLE || !strcmp(YF.notNow, c->s.path)) return 0;
    bool running = A.cj->active && A.cj->isRun && !strcmp(A.cj->casePath, c->s.path);
    if (A.cj->active && !running) return 0;                /* a mesh or other job going: not now */
    YfPlan p;
    if (!chart_yplus_settled() || !yf_plan(c, &p)) return 0;   /* the cheap test first: this is every frame */
    char adv[600], lpt[300] = "";
    if (setup_yplus_advice(c, p.avg, p.max, adv, sizeof adv) != 1) return 0;   /* on target */
    if (!p.switchWalls) stlmesh_plan_text(&p.lp, lpt, sizeof lpt);
    if (p.switchWalls)
        pl_fmt_ui(t, sizeof t, "The walls' y+ has settled at %.3g on average (at most %.3g): too fine for wall functions, whose first cell must sit "
                  "in the log layer (y+ 30 to 300), and just right for resolved walls (about 1). Resolving them needs no new mesh. %s",
                  p.avg, p.max, running ? "Stop, resolve and rerun stops this run, moves its results to the case's trash, sets Walls: Resolved and starts the run over."
                                        : "Resolve and rerun moves the results to the case's trash, sets Walls: Resolved and starts the run over.");
    else pl_fmt_ui(t, sizeof t, "The walls' y+ has settled at %.3g on average (at most %.3g); %s want about %.3g. From these numbers the first cell "
              "should be %s, not %s: %s in the STL mesher. %s",
              p.avg, p.max, p.resolved ? "resolved walls" : "wall functions", p.target, len_s(p.hNew), len_s(p.hOld), lpt,
              running ? "Stop, remesh and rerun stops this run, moves its results to the case's trash, meshes again and starts the run over."
                      : "Remesh and rerun moves the results to the case's trash, meshes again and starts the run over.");
    const char *title = "Fix the y+ on the walls?";
    float h = callout_height(r.width, title, t) + 46;
    callout((Rectangle){ r.x, r.y, r.width, h }, TOAST_WARN, ICON_TRIANGLE_ALERT, title, t);
    const char *go = p.switchWalls ? (running ? "Stop, resolve and rerun" : "Resolve and rerun") : running ? "Stop, remesh and rerun" : "Remesh and rerun";
    float gw = ui_button_width(ICON_LAYERS, go), nw = ui_button_width(NULL, "Not now");
    if (ui_button(ui_id("yfix-go"), (Rectangle){ r.x + 42, r.y + h - 44, gw, 34 }, ICON_LAYERS, go, BTN_PRIMARY)) {
        WallLayerPlan lp; memset(&lp, 0, sizeof lp);
        if (!p.switchWalls && !stlmesh_set_wall_layers(c, p.hNew, &lp))
            ui_toast(TOAST_WARN, "y+ fix: a first cell of %s can't be grown on the STL mesher's surface cells, even 3 levels finer", len_s(p.hNew));
        else {
            pl_strlcpy(YF.path, c->s.path, sizeof YF.path);
            YF.h = lp.first; YF.layers = lp.layers; YF.refined = lp.refined; YF.remesh = !p.switchWalls;
            if (p.switchWalls) setup_resolve_walls(c);
            if (running) { YF.stage = YF_STOPPING; job_stop(A.cj, GetTime()); }
            else YF.stage = YF_REMESH;
            YF.at = GetTime();
            if (YF.remesh) ui_toast(TOAST_INFO, "y+ fix: %d prism layers from %s%s; %s", lp.layers, len_s(lp.first), lp.refined ? ", the walls' cells refined" : "",
                                    running ? "stopping the run, then meshing again" : "meshing again");
            else ui_toast(TOAST_INFO, "y+ fix: Walls: Resolved; %s", running ? "stopping the run, then starting it over" : "starting the run over");
        }
    }
    if (ui_button(ui_id("yfix-not-now"), (Rectangle){ r.x + 52 + gw, r.y + h - 44, nw, 34 }, NULL, "Not now", BTN_GHOST))
        pl_strlcpy(YF.notNow, c->s.path, sizeof YF.notNow);
    return h + 10;
}

void yfix_on_job_finished(const Job *j)
{
    if (YF.stage == YF_IDLE || strcmp(j->casePath, YF.path)) return;
    if (YF.stage == YF_STOPPING && j->isRun) { YF.stage = YF_REMESH; YF.at = GetTime(); }
    else if (YF.stage == YF_MESHING && !strcmp(j->title, "Mesh")) {
        if (j->failed || j->stopped) yf_cancel(j->failed ? "the mesh failed (its log on the Run page says why), so the run was not started again"
                                                         : "the mesh was stopped, so the run was not started again");
        else YF.stage = YF_RUN;
    }
}

void yfix_tick(void)
{
    if (YF.stage != YF_REMESH && YF.stage != YF_RUN) return;
    if (!A.cs || strcmp(A.cs->s.path, YF.path)) { yf_cancel("another case was opened, so it stopped there"); return; }
    if (A.cj->active) return;                              /* the job before is still ending */
    if (YF.stage == YF_RUN && meshimp_busy(YF.path)) return;   /* the new mesh failed checkMesh: being improved */
    Case *c = A.cs;
    if (YF.stage == YF_REMESH) {
        char msg[160];
        case_rescan(c);
        if (c->s.runningLog[0]) {                          /* the stopped run's ranks still ending on mpirun's SIGTERM */
            if (GetTime() - YF.at > 30) yf_cancel("the stopped run's solver is still writing the case after 30 s (Stop it, then try again)");
            return;
        }
        if (case_has_results(&c->s)) {
            case_trash_results(c, TR_LOGS | TR_POST | TR_ZERO | TR_KEEP_MESH_LOGS, false, "y+ fix: remeshed", msg, sizeof msg);
            logset_open(&A.logs, c->s.path);
            app_rescan_cases(true);
            case_rescan(c);
        }
        if (!YF.remesh) { YF.stage = YF_RUN; return; }   /* the walls resolved: no new mesh, the run next frame */
        stlmesh_generate(c);
        if (A.cj->active && !strcmp(A.cj->title, "Mesh") && !strcmp(A.cj->casePath, c->s.path)) YF.stage = YF_MESHING;
        else yf_cancel("the mesh did not start (the message above says why)");
        return;
    }
    /* the new mesh is made: its case files, then the run from the start; never on a mesh that fails its checks (the user's
       intake, 2026-12-14: 4 layers 3 cells thick, 40 cells inside out, and simpleFoam stopped on a floating point exception) */
    YF.stage = YF_IDLE;
    if (YF.remesh && !meshimp_ok(c->s.path)) {
        ui_toast(TOAST_WARN, "y+ fix: the new mesh has cells inside out even after improving it (Mesh > Generate has the passes), so the run was not started");
        return;
    }
    if (!setup_write_case(c)) { ui_toast(TOAST_WARN, "y+ fix: the case files were not written for the new mesh, so the run was not started"); return; }
    A.continueRun = false;
    case_rescan(c);
    if (c->s.meshed && !c->s.meshStale) run_mesh_steps_off();
    start_run();
}
