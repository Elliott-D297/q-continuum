/* page_meshimprove.c -- iterative meshing (2026-12-14, the user, after a y+ remesh gave a mesh failing 5 checks: "Allow
   for iterative meshing as well, trying to get the quality better and better").

   When "Keep improving the mesh after Generate" is on (off by itself since 2026-12-16: the user, "make it optional, and allow me to
   select the number of iterations, or what criteria the final mesh should have"), a Generate with snappyHexMesh in 3-D that isn't
   good enough (mi_good, by the case's own want_* settings) is followed by up to improve_passes more passes, each changing one thing chosen from where it went wrong (meshimprove.h): the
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
#include <dirent.h>
#include "page_stlmesh_int.h"
#include "meshimprove.h"
#include "meshagent.h"
#include "layercheck.h"
#include "yplus.h"
#include <unistd.h>

#define MI_MAX 40
#define MI_ROWS 12              /* the pass table shows the last ones */
#define BEST_DIR "mesher/improve/best"
#define STATE_FILE "mesher/improve/state"

enum { ST_IDLE = 0, ST_WATCH, ST_KEEP_NEXT, ST_KEEPING, ST_NEXT, ST_RESTORE_NEXT, ST_RESTORING, ST_CHECKING };
static struct {
    int      stage;
    char     path[PL_PATH];
    bool     loop;              /* a round under way (else: watching a Generate)                    */
    bool     applies;           /* the Generate watched is one the loop can improve                 */
    bool     pressed;           /* the round was asked for with a button (else a Generate's own)    */
    bool     quality;           /* this round started from a passing mesh: it aims at quality       */
    int      n, best;           /* passes recorded; the best (-1 none)                              */
    int      round, roundStart; /* the round number; its first pass                                 */
    bool     bestKept;          /* the best is copied to BEST_DIR                                   */
    MeshPass pass[MI_MAX];
    int      step[MI_MAX];      /* the change each pass made (-1: a Generate, the mesh on disk)     */
    int      inRound[MI_MAX];
    char     what[MI_MAX][300]; /* what each pass changed                                           */
    char     why[600];          /* how it ended                                                     */
    unsigned spent;             /* changes not to make again from this best                         */
    unsigned long sig;          /* the mesh signature the record was saved with                     */
    time_t   passStart;         /* logs older than this are another pass's                          */
    bool     tune;              /* this round is the layer tuner's: only the layer stage, for the layers and the y+ */
    double   checkAt;           /* ST_CHECKING: when the mesh job ended                             */
    bool     fromStart;         /* ... the mesh being counted is the one the round starts from      */
    bool     agentPending;      /* the next pass is Claude's changes (one pass, then the round ends) */
} MI;

#define MI_AGENT 30      /* the step id of a pass made of Claude's changes (not in the ladder) */

/* Ask Claude (meshagent.h): the job, and the answer while it is shown */
static struct {
    bool    running, have;
    char    path[PL_PATH];
    MaReply r;
} AG;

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

/* ---- the record, saved with the mesh it ended on (survives a restart; another Generate's mesh doesn't match it) */
static unsigned long sig_hash(const char *casePath)
{
    char p[PL_PATH]; pl_join(p, sizeof p, casePath, "mesher/mesh.sig");
    char *t = pl_read_file(p, NULL);
    if (!t) return 0;
    unsigned long h = 1469598103934665603UL;
    for (const unsigned char *q = (const unsigned char *)t; *q; q++) { h ^= *q; h *= 1099511628211UL; }
    free(t);
    return h;
}

static void save_state(void)
{
    if (!MI.path[0] || MI.n < 1) return;
    Str b; str_init(&b);
    MI.sig = sig_hash(MI.path);
    str_catf(&b, "qc-improve 1\nsig %lx\nspent %u\nbest %d\nround %d\n", MI.sig, MI.spent, MI.best, MI.round);
    {   char w[600]; pl_strlcpy(w, MI.why, sizeof w);
        for (char *x = w; *x; x++) if (*x == '\n') *x = ' ';
        str_catf(&b, "why %s\n", w); }
    for (int i = 0; i < MI.n; i++) {
        const MeshPass *q = &MI.pass[i];
        char w[300]; pl_strlcpy(w, MI.what[i], sizeof w);
        for (char *x = w; *x; x++) if (*x == '\n' || *x == '\t') *x = ' ';
        str_catf(&b, "pass %d %d %d %d %ld %d %ld %ld %ld %.6g %.6g %.6g %.6g %d %d\t%s\n", MI.inRound[i], MI.step[i], q->have, q->meshOk,
                 q->cells, q->failed, q->inside, q->snapIllegal, q->layerIllegal, q->layersAsked, q->layersGrown, q->nonOrtho, q->skew,
                 q->severe, q->strict, w);
        if (q->lay) str_catf(&b, "lay %.6g %.6g %.6g %.6g %d\n", q->full, q->bare, q->corner, q->grown, q->why);      /* of the pass above */
        if (q->yHave) str_catf(&b, "yplus %d %.6g %.6g %.6g\n", q->yRes, q->yGoal, q->yMed, q->yOn);
    }
    char d[PL_PATH], f[PL_PATH];
    pl_join(d, sizeof d, MI.path, "mesher/improve"); pl_mkdirs(d);
    pl_join(f, sizeof f, MI.path, STATE_FILE);
    pl_write_file(f, b.s, b.len);
    str_free(&b);
}

/* the record for this case, when it was saved with the mesh on disk now */
static bool load_state(const char *casePath)
{
    char f[PL_PATH]; pl_join(f, sizeof f, casePath, STATE_FILE);
    char *t = pl_read_file(f, NULL);
    if (!t) return false;
    unsigned long sig = 0; unsigned spent = 0; int best = -1, round = 0, n = 0;
    static char why[600]; why[0] = 0;
    static MeshPass pass[MI_MAX]; static int step[MI_MAX], inRound[MI_MAX]; static char what[MI_MAX][300];
    bool ok = !strncmp(t, "qc-improve 1\n", 13);
    for (char *line = t, *nl; ok && line && *line; line = nl ? nl + 1 : NULL) {
        nl = strchr(line, '\n'); if (nl) *nl = 0;
        if (sscanf(line, "sig %lx", &sig) == 1 || sscanf(line, "spent %u", &spent) == 1 || sscanf(line, "best %d", &best) == 1 ||
            sscanf(line, "round %d", &round) == 1) continue;
        if (!strncmp(line, "why ", 4)) { pl_strlcpy(why, line + 4, sizeof why); continue; }
        if (n > 0) {
            MeshPass *q = &pass[n - 1]; int res;
            if (sscanf(line, "lay %lf %lf %lf %lf %d", &q->full, &q->bare, &q->corner, &q->grown, &q->why) == 5) { q->lay = true; continue; }
            if (sscanf(line, "yplus %d %lf %lf %lf", &res, &q->yGoal, &q->yMed, &q->yOn) == 4) { q->yHave = true; q->yRes = res != 0; continue; }
        }
        if (strncmp(line, "pass ", 5) || n >= MI_MAX) continue;
        MeshPass *q = &pass[n]; memset(q, 0, sizeof *q);
        int hv, ok2, sv, st;
        if (sscanf(line + 5, "%d %d %d %d %ld %d %ld %ld %ld %lf %lf %lf %lf %d %d", &inRound[n], &step[n], &hv, &ok2, &q->cells, &q->failed,
                   &q->inside, &q->snapIllegal, &q->layerIllegal, &q->layersAsked, &q->layersGrown, &q->nonOrtho, &q->skew, &sv, &st) != 15) continue;
        q->have = hv; q->meshOk = ok2; q->severe = sv; q->strict = st;
        const char *tab = strchr(line, '\t');
        pl_strlcpy(what[n], tab ? tab + 1 : "", sizeof what[n]);
        n++;
    }
    free(t);
    if (!ok || n < 1 || best < 0 || best >= n || sig != sig_hash(casePath)) return false;
    memset(&MI, 0, sizeof MI);
    pl_strlcpy(MI.path, casePath, sizeof MI.path);
    memcpy(MI.pass, pass, sizeof pass); memcpy(MI.step, step, sizeof step); memcpy(MI.inRound, inRound, sizeof inRound);
    memcpy(MI.what, what, sizeof what);
    MI.n = n; MI.best = best; MI.round = round; MI.spent = spent; MI.applies = true; MI.sig = sig;
    pl_strlcpy(MI.why, why, sizeof MI.why);
    MI.roundStart = n - 1;
    return true;
}

/* the best pass's settings back (mesher.ini, advanced.ini from BEST_DIR): every change starts from the best */
static void restore_settings(Case *c)
{
    char a[PL_PATH], b[PL_PATH];
    static const char *const F[] = { "mesher.ini", "advanced.ini" };
    for (int i = 0; i < 2; i++) {
        char rel[64]; snprintf(rel, sizeof rel, BEST_DIR "/%s", F[i]);
        pl_join(a, sizeof a, c->s.path, rel);
        snprintf(rel, sizeof rel, "mesher/%s", F[i]);
        pl_join(b, sizeof b, c->s.path, rel);
        size_t len; char *t = pl_read_file(a, &len);
        if (t) { pl_write_file(b, t, len); free(t); }
        else if (i == 1) remove(b);
    }
    stlmesh_reload_cfg(c);
}

static void finish_as(const char *why, bool ended)
{
    MI.stage = ST_IDLE; MI.loop = false;
    pl_strlcpy(MI.why, why ? why : "", sizeof MI.why);
    save_state();
    if (!why || !*why) return;
    if (!ended || MI.best < 0 || MI.n < 1) { ui_toast(TOAST_WARN, "%s", why); return; }   /* a toast holds 240 characters: the panel has it all */
    char s[300]; mi_summary(&MI.pass[MI.best], s, sizeof s);
    bool sev = MI.pass[MI.best].severe;
    ui_toast(sev ? TOAST_WARN : TOAST_OK, "%s after round %d, pass %d kept: %s", sev ? "Mesh still fails checkMesh" : mi_clean(&MI.pass[MI.best]) ? "Mesh OK" : "Mesh runs",
             MI.round, MI.best + 1, s);
}
static void finish(const char *why) { finish_as(why, false); }      /* stopped, or could not go on: why */
static void finish_done(const char *why) { finish_as(why, true); }  /* the round's end: the best pass, in short */

/* the round ends: its closing words, and the best put back when the last pass isn't it */
static void end_round(bool outOfPasses)
{
    int k = MI.n - 1, made = k - MI.roundStart;
    char s[300]; mi_summary(&MI.pass[MI.best], s, sizeof s);
    const char *reason = MI.step[k] == MI_AGENT && made ? "Claude's changes tried" : outOfPasses ? "all the passes allowed"
                       : made ? (MI.tune ? "nothing more the layer stage can change" : "nothing more Improve knows to try from it") : "nothing Improve knows to try from it";
    char t[600];
    if (MI.quality || mi_clean(&MI.pass[MI.best]))
        pl_fmt_ui(t, sizeof t, "Round %d: %d pass%s (%s). The best, pass %d%s: %s. Improve it again goes on from it", MI.round, made,
                  made == 1 ? "" : "es", reason, MI.best + 1, MI.best == k ? "" : ", put back", s);
    else if (!MI.pass[MI.best].severe)
        pl_fmt_ui(t, sizeof t, "Round %d: %d pass%s (%s). The best, pass %d%s: %s. No cells inside out: it runs, and the faces checkMesh "
                  "flags are worth a look (Quality)", MI.round, made, made == 1 ? "" : "es", reason, MI.best + 1, MI.best == k ? "" : ", put back", s);
    else
        pl_fmt_ui(t, sizeof t, "The mesh still fails checkMesh after round %d, %d pass%s (%s): the best, pass %d%s: %s", MI.round, made,
                  made == 1 ? "" : "es", reason, MI.best + 1, MI.best == k ? "" : ", put back", s);
    pl_strlcpy(MI.why, t, sizeof MI.why);
    if (MI.best != k && MI.bestKept) MI.stage = ST_RESTORE_NEXT;
    else finish_done(t);
}

/* the faces the mesh on disk's checkMesh flagged: every .vtk under MI_FLAGGED_DIR */
static void flagged_walk(const char *dir, MiFlagged *f, int depth)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[PL_PATH]; pl_join(p, sizeof p, dir, e->d_name);
        size_t L = strlen(e->d_name);
        if (L > 4 && !strcmp(e->d_name + L - 4, ".vtk")) { char *t = pl_read_file(p, NULL); mi_flagged_add(f, t); free(t); }
        else if (depth < 3 && pl_is_dir(p)) flagged_walk(p, f, depth + 1);
    }
    closedir(d);
}
static void load_flagged(const char *casePath, MiFlagged *f)
{
    memset(f, 0, sizeof *f);
    char d[PL_PATH]; pl_join(d, sizeof d, casePath, MI_FLAGGED_DIR);
    flagged_walk(d, f, 0);
}

/* everything asked of it: checkMesh, the layers carried on round the part, the y+, the worst face, as the case's settings have them */
static const MiWant *want_now(void)
{
    static MiWant w;
    w = MI_WANT_DEFAULT;
    if (A.cs) stlmesh_improve_want(A.cs, &w);
    return &w;
}
static bool done_pass(const MeshPass *p) { return mi_good(p, want_now()); }

/* what this round may change. A Generate's own passes (not pressed for) stay on the cells it made; a round pressed for may
   refine them, as far as the machine's memory takes the mesh */
static void goal_now(Case *c, MiGoal *g)
{
    memset(g, 0, sizeof *g);
    g->want = want_now();
    g->layersOnly = MI.tune; g->quality = MI.pressed && !MI.tune;
    if (g->quality) { g->even = stlmesh_cells_fit(c, 0, true); while (g->finer < 2 && stlmesh_cells_fit(c, g->finer + 1, false)) g->finer++; }
}

/* is there a change left from the best? (worked out on its settings) */
static bool change_left(Case *c)
{
    MiGoal g; goal_now(c, &g);
    MeshCfg m; double h; bool even; MiChange ch; MeshOverrides ov; mo_init(&ov); mo_load(c->s.path, &ov);
    MiFlagged fl; load_flagged(c->s.path, &fl);           /* the disk's: the best's after a restore, else the last pass's (close) */
    bool more = stlmesh_improve_cfg(c, &m, &h, &even) && mi_next_goal(&MI.pass[MI.best], &g, MI.spent, &m, h, even, &ov, &fl, &ch);
    mi_flagged_free(&fl);
    mo_free(&ov);
    return more;
}

/* after pass n-1: the best updated, then another pass, or the round's end */
static void after_pass(void)
{
    int k = MI.n - 1;
    const MeshPass *p = &MI.pass[k];
    if (MI.best < 0 || mi_cmp(p, &MI.pass[MI.best]) < 0) {
        MI.best = k; MI.bestKept = false;
        MI.spent &= 1u << MI_SNAP_FINER;                   /* a new best: what didn't help from the old one may from it (finer
                                                              surface cells only once: they don't stop growing) */
    } else if (MI.step[k] >= 0 && MI.step[k] < MI__STEPS) MI.spent |= 1u << MI.step[k];   /* no better: not again from this best */
    if (MI.step[k] == MI_SNAP_FINER) MI.spent |= 1u << MI_SNAP_FINER;
    save_state();
    if (!A.cs || !same_case(A.cs->s.path)) { finish(NULL); return; }
    int limit = stlmesh_improve_passes(A.cs);
    if (!MI.loop) {                                        /* a Generate watched: a round only when asked to keep improving it */
        if (!stlmesh_improve_auto(A.cs) || done_pass(p) || !MI.applies) { finish(NULL); return; }
        MI.loop = true; MI.round++; MI.roundStart = k; MI.quality = MI.tune = MI.pressed = false;
    }
    int made = k - MI.roundStart;
    if (MI.step[k] == MI_AGENT) {                          /* Claude's changes: one pass, compared like any other */
        if (MI.best != k && MI.bestKept) restore_settings(A.cs);
        end_round(false);
        return;
    }
    if (!MI.quality && done_pass(p) && made > 0) {
        char s[300], t[600]; mi_summary(p, s, sizeof s);
        pl_fmt_ui(t, sizeof t, "The mesh passes checkMesh after %d pass%s, no faces over %g°, and is good enough as asked: %s. Improve it again works on its quality",
                  made, made == 1 ? "" : "es", want_now()->ortho, s);
        finish_done(t);
        return;
    }
    if (MI.best != k && MI.bestKept) restore_settings(A.cs);   /* the next change starts from the best */
    if (made >= limit || MI.n >= MI_MAX) { end_round(true); return; }
    if (!change_left(A.cs)) { end_round(false); return; }
    MI.stage = MI.bestKept ? ST_NEXT : ST_KEEP_NEXT;
}

void meshimp_note_generate(Case *c, bool applies)
{
    if (MI.stage != ST_IDLE && MI.stage != ST_WATCH) return;
    memset(&MI, 0, sizeof MI);                             /* a new mesh: a new record */
    pl_strlcpy(MI.path, c->s.path, sizeof MI.path);
    MI.applies = applies; MI.best = -1;
    MI.stage = ST_WATCH;
    MI.passStart = time(NULL) - 1;
    MI.step[0] = -1;
    pl_strlcpy(MI.what[0], "Generate", sizeof MI.what[0]);
}

/* the layers and the y+ of the mesh on disk, into a pass */
static void read_layers(MeshPass *p, const LayerCheck *r)
{
    if (!r || !r->ok || !r->askedKnown || r->asked < 1 || !(r->area > 0)) return;
    p->lay = true;
    p->full = r->full / r->area; p->bare = r->none / r->area; p->corner = lc_round_corners(r);
    double g = 0; for (int k = 0; k < LC__PLACES; k++) g += r->place[k].grown;
    p->grown = g / r->area;
    MeshCfg m; double h; bool even; LcStack s;
    bool have = stlmesh_improve_cfg(A.cs, &m, &h, &even) && m.prism && m.layers > 0;
    if (have) lc_stack(&m, &s);
    p->why = lc_why(r, have ? &s : NULL);
    const YplusNow *y = yplus_now(A.cs);
    if (y && y->onMesh && y->lc == r) {
        p->yHave = true; p->yRes = y->g.resolved; p->yMed = y->y.med; p->yOn = y->y.on;
        p->yGoal = y->measured ? y->g.target : 0.5 * y->g.h1 * y->g.utau / y->g.nu;   /* (wall functions: raised for the slowest opening) */
    }
}

static void record_pass(void)
{
    MeshPass *p = &MI.pass[MI.n];
    read_pass(p, MI.passStart);
    MeshOverrides ov; mo_init(&ov); mo_load(MI.path, &ov);
    p->strict = mi_strict(&ov);
    mo_free(&ov);
    MI.inRound[MI.n] = MI.round;
    MI.n++;
}

static void claude_done(const Job *j);
static void begin_round(Case *c);

void meshimp_on_job_finished(const Job *j)
{
    if (AG.running && !strcmp(j->title, "Ask Claude") && !strcmp(j->casePath, AG.path)) { claude_done(j); return; }
    if (MI.stage == ST_IDLE || !same_case(j->casePath)) return;
    if (MI.stage == ST_WATCH && !strcmp(j->title, "Mesh")) {
        if (j->failed || j->stopped) {
            if (MI.loop && MI.bestKept) { pl_strlcpy(MI.why, j->stopped ? "Improving stopped: the best mesh so far put back" : "A pass failed: the best mesh so far put back", sizeof MI.why); MI.stage = ST_RESTORE_NEXT; }
            else finish(MI.loop ? (j->stopped ? "Improving stopped" : "A pass failed (its log on the Run page says why)") : NULL);
            return;
        }
        if (MI.n >= MI_MAX) { finish(NULL); return; }
        record_pass();
        MI.stage = ST_CHECKING; MI.checkAt = GetTime(); MI.fromStart = false;      /* its layers are counted next (meshimp_tick) */
    } else if (MI.stage == ST_KEEPING) {
        if (j->failed || j->stopped) { finish("Could not keep a copy of the best mesh (disk full?): improving stopped"); return; }
        MI.bestKept = true;
        MI.stage = ST_NEXT;
    } else if (MI.stage == ST_RESTORING) {
        stlmesh_reload_cfg(A.cs);
        case_rescan(A.cs);
        if (j->failed) finish("Could not put the best mesh back: mesher/improve/best has it");
        else if (!strncmp(MI.why, "Round ", 6) || !strncmp(MI.why, "The mesh still", 14)) finish_done(MI.why);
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
    if (MI.stage != ST_KEEP_NEXT && MI.stage != ST_NEXT && MI.stage != ST_RESTORE_NEXT && MI.stage != ST_CHECKING) return;
    if (!A.cs || strcmp(A.cs->s.path, MI.path)) { finish(MI.stage == ST_CHECKING && !MI.loop ? NULL : "Another case was opened: improving the mesh stopped"); return; }
    if (A.cj->active) return;
    Case *c = A.cs;
    if (MI.stage == ST_CHECKING) {                         /* a worker reads the mesh; its files' times are looked at twice a second */
        double t = GetTime() - MI.checkAt;
        ui_request_frames(2);
        if (t < 0.7) return;
        const char *err = NULL;
        const LayerCheck *r = layercheck_get(c, &err);
        if (!r && !err && t < 180) return;
        MeshPass *p = &MI.pass[MI.fromStart ? MI.best : MI.n - 1];
        if (p->have) read_layers(p, r);
        if (MI.fromStart) begin_round(c); else after_pass();
        return;
    }
    if (MI.stage == ST_KEEP_NEXT) {                        /* the best so far, copied before it is meshed over */
        const MeshPass *b = &MI.pass[MI.best];
        char cmd[1600];
        snprintf(cmd, sizeof cmd,
                 "D=" BEST_DIR "; rm -rf $D && mkdir -p $D/system && cp -r constant/polyMesh $D/ && cp mesher/mesher.ini mesher/mesh.sig $D/ || exit 1\n"
                 "if [ -f mesher/advanced.ini ]; then cp mesher/advanced.ini $D/; fi\n"
                 "for f in system/snappyHexMeshDict* system/meshQualityDict system/blockMeshDict; do [ -f $f ] && cp $f $D/system/; done\n"
                 "for f in log.snappyHexMesh log.checkMesh %s; do [ -f $f ] && cp $f $D/; done\n"
                 "if [ -d " MI_FLAGGED_DIR " ]; then cp -r " MI_FLAGGED_DIR " $D/flagged; fi\n"
                 /* the record of what Generate wrote: put back with the dictionaries, or the next Generate takes them for hand edits */
                 "if [ -d mesher/written ]; then cp -r mesher/written $D/written; fi\n"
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
                 "rm -rf " MI_FLAGGED_DIR "; if [ -d $D/flagged ]; then cp -r $D/flagged " MI_FLAGGED_DIR "; fi\n"
                 "if [ -d $D/written ]; then rm -rf mesher/written && cp -r $D/written mesher/written; fi\n"
                 "touch log.checkMesh; echo 'Q-Continuum: put back pass %d, the best'", MI.best + 1);
        MI.stage = ST_RESTORING;
        start_copy("Put back the best mesh", "The best mesh, put back", cmd);
        return;
    }
    if (MI.agentPending) {                                 /* Claude's changes, onto the best's settings */
        MI.agentPending = false;
        MeshCfg m; double h; bool even; MeshOverrides ov; mo_init(&ov); mo_load(c->s.path, &ov);
        char what[300];
        if (!stlmesh_improve_cfg(c, &m, &h, &even) || ma_apply(&AG.r, &m, &ov, what, sizeof what) <= 0) { mo_free(&ov); end_round(false); return; }
        if (!mo_save(c->s.path, &ov)) { mo_free(&ov); finish("Could not write mesher/advanced.ini: improving stopped"); return; }
        mo_free(&ov);
        MI.step[MI.n] = MI_AGENT;
        pl_strlcpy(MI.what[MI.n], what, sizeof MI.what[MI.n]);
        MI.passStart = time(NULL) - 1;
        MI.stage = ST_WATCH;
        AG.have = false;
        if (!stlmesh_improve_pass(c, &m, AG.r.layersOnly)) {
            if (MI.bestKept) { pl_strlcpy(MI.why, "Claude's pass could not start: the best mesh put back", sizeof MI.why); MI.stage = ST_RESTORE_NEXT; }
            else finish("Claude's pass could not start");
            return;
        }
        ui_toast(TOAST_INFO, "Improving the mesh, pass %d: %s", MI.n + 1, what);
        return;
    }
    /* the next pass: one change from the best's settings, chosen from what is wrong with it */
    MeshCfg m; double h; bool even; MiChange ch; MeshOverrides ov; mo_init(&ov); mo_load(c->s.path, &ov);
    MiFlagged fl; memset(&fl, 0, sizeof fl);
    {   /* the best's flagged faces: kept with it, or on disk when the best is the mesh there */
        char d[PL_PATH]; pl_join(d, sizeof d, c->s.path, BEST_DIR "/flagged");
        if (MI.best != MI.n - 1 && MI.bestKept) flagged_walk(d, &fl, 0); else load_flagged(c->s.path, &fl);
    }
    MiGoal goal; goal_now(c, &goal);
    bool got = stlmesh_improve_cfg(c, &m, &h, &even) && mi_next_goal(&MI.pass[MI.best], &goal, MI.spent, &m, h, even, &ov, &fl, &ch);
    mi_flagged_free(&fl);
    if (!got) { mo_free(&ov); end_round(false); return; }
    if (ch.step >= MI_SNAP_ITERS && ch.step != MI_SNAP_FINER && !mo_save(c->s.path, &ov)) {
        mo_free(&ov); finish("Could not write mesher/advanced.ini: improving stopped"); return;
    }
    mo_free(&ov);
    MI.step[MI.n] = ch.step;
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
static void tune_after_clean(void) { if (A.cs) meshimp_tune(A.cs); }

/* rows past the first when the table is full: the best kept as row 1, the rest dropped */
static void compact(void)
{
    if (MI.n + 13 <= MI_MAX) return;
    MI.pass[0] = MI.pass[MI.best]; MI.step[0] = MI.step[MI.best]; MI.inRound[0] = MI.inRound[MI.best];
    pl_strlcpy(MI.what[0], MI.what[MI.best], sizeof MI.what[0]);
    MI.n = 1; MI.best = 0;
}

static bool g_startAgent;                                  /* meshimp_start for Claude's changes */

/* a round from the best so far, its layers known */
static void begin_round(Case *c)
{
    compact();
    MI.applies = true; MI.loop = true; MI.why[0] = 0; MI.bestKept = false;
    MI.round++; MI.roundStart = MI.n - 1;
    MI.quality = !MI.tune && done_pass(&MI.pass[MI.best]);
    MI.stage = ST_IDLE;
    if (MI.agentPending) { MI.stage = ST_KEEP_NEXT; return; }
    if (!change_left(c)) {
        if (!MI.tune) { end_round(false); return; }
        MI.loop = false;
        char s[300], t[700]; mi_summary(&MI.pass[MI.best], s, sizeof s);
        pl_fmt_ui(t, sizeof t, "%s: %s", done_pass(&MI.pass[MI.best]) ? "The mesh is already good enough (Passes and targets, above, says what that takes)"
                  : "Nothing more the layer stage can change on these cells (Improve the mesh may refine them)", s);
        finish_done(t);
        return;
    }
    MI.stage = ST_KEEP_NEXT;
}

static bool start_round(Case *c, bool tune);
bool meshimp_start(Case *c) { return start_round(c, false); }
bool meshimp_tune(Case *c) { return start_round(c, true); }

static bool start_round(Case *c, bool tune)
{
    if (A.cj->active || MI.stage != ST_IDLE) return false;
    case_rescan(c);
    if (case_has_results(&c->s)) {                        /* each pass meshes again: the results on this mesh go first */
        app_clean_then("Improving the mesh meshes it again, pass after pass: the results computed on this one go first.", tune ? tune_after_clean : start_after_clean);
        return false;
    }
    MeshCfg m; double h; bool even;
    if (!stlmesh_improve_cfg(c, &m, &h, &even)) { ui_toast(TOAST_WARN, "Improving works on snappyHexMesh meshes in 3-D made by the STL mesher"); return false; }
    /* every pass starts from the settings, so they must be this mesh's. The user's manifold (2026-12-16): the cell size taken from 100 %
       to 25 %, then Tune the layers: it remeshed the whole part at 4.8 M cells (108 minutes), and put back the old mesh with the new size
       in its settings */
    if (stlmesh_mesh_current(c) == 0) {
        ui_toast(TOAST_WARN, "The mesh settings changed since this mesh was made: Generate mesh first, then %s works on that one", tune ? "Tune the layers" : "Improve the mesh");
        return false;
    }
    char why[200];
    if (tune && !stlmesh_layers_alone(c, why, sizeof why)) { ui_toast(TOAST_WARN, "The layers can't be tuned alone. %s", why); return false; }
    /* go on from the record when the mesh on disk is the one it ended on (a round ends with the best on disk) */
    bool goOn = same_case(c->s.path) && MI.n > 0 && MI.best >= 0 && MI.sig && MI.sig == sig_hash(c->s.path) ? true : load_state(c->s.path);
    if (!goOn) {
        memset(&MI, 0, sizeof MI);
        pl_strlcpy(MI.path, c->s.path, sizeof MI.path);
        MI.step[0] = -1;
        pl_strlcpy(MI.what[0], "The mesh on disk", sizeof MI.what[0]);
        MI.passStart = 0;
        record_pass();
        if (!MI.pass[0].have) { MI.path[0] = 0; MI.n = 0; ui_toast(TOAST_WARN, "There is no checkMesh result to improve on: Generate the mesh first"); return false; }
        MI.best = 0;
    }
    MI.pressed = true; MI.tune = tune; MI.loop = true; MI.why[0] = 0;
    if (g_startAgent) { g_startAgent = false; MI.agentPending = true; }
    /* a round ends with the best on disk: its layers counted (again: the setup's y+ may be another now) */
    MI.stage = ST_CHECKING; MI.checkAt = GetTime() - 1; MI.fromStart = true;
    return true;
}

/* ---- Ask Claude */
static bool claude_bin(char *out, size_t cap)
{
    const char *e = getenv("QC_CLAUDE");
    if (e && *e) { pl_strlcpy(out, e, cap); return access(out, X_OK) == 0; }
    const char *path = getenv("PATH");
    char dirs[8192]; snprintf(dirs, sizeof dirs, "%s:%s/.local/bin", path ? path : "", getenv("HOME") ? getenv("HOME") : "");
    char *save = NULL;
    for (char *d = strtok_r(dirs, ":", &save); d; d = strtok_r(NULL, ":", &save)) {
        if (!*d) continue;
        snprintf(out, cap, "%s/claude", d);
        if (access(out, X_OK) == 0) return true;
    }
    return false;
}

static bool write_rel(const char *casePath, const char *rel, const char *text)
{
    char p[PL_PATH]; pl_join(p, sizeof p, casePath, rel);
    return pl_write_file(p, text, strlen(text));
}

static void ask_claude(Case *c)
{
    char bin[PL_PATH];
    if (A.cj->active || MI.stage != ST_IDLE || !claude_bin(bin, sizeof bin)) return;
    MeshCfg m; double h; bool even;
    if (!stlmesh_improve_cfg(c, &m, &h, &even)) return;
    Str table; str_init(&table);
    if (same_case(c->s.path) && MI.n > 0)
        for (int i = 0; i < MI.n; i++) {
            char sm[300]; mi_summary(&MI.pass[i], sm, sizeof sm);
            str_catf(&table, "%d. %s -> %s%s\n", i + 1, MI.what[i], sm, i == MI.best ? " (the best, on disk)" : "");
        }
    else {                                                 /* no record: the mesh on disk */
        char *ck = read_if_new(c->s.path, "log.checkMesh", 0), *sn = read_if_new(c->s.path, "log.snappyHexMesh", 0), *ly = read_if_new(c->s.path, "log.snappyLayers", 0);
        MeshPass p; mi_read(sn, ly, ck, &p); free(ck); free(sn); free(ly);
        char sm[300]; mi_summary(&p, sm, sizeof sm);
        str_catf(&table, "1. The mesh on disk -> %s\n", sm);
    }
    Str b; str_init(&b);
    ma_brief(&b, &m, h, table.s);
    char d[PL_PATH]; pl_join(d, sizeof d, c->s.path, MA_DIR); pl_mkdirs(d);
    bool ok = write_rel(c->s.path, MA_DIR "/brief.md", b.s) && write_rel(c->s.path, MA_DIR "/prompt.md", ma_prompt()) &&
              write_rel(c->s.path, MA_DIR "/schema.json", ma_schema());
    str_free(&b); str_free(&table);
    if (!ok) { ui_toast(TOAST_ERR, "Could not write " MA_DIR); return; }
    char cmd[PL_PATH + 900];
    /* its own session: none of a Claude Code session's variables (QC may be started from one); read-only tools */
    snprintf(cmd, sizeof cmd,
             "for v in $(env | grep -o '^CLAUDE[A-Z0-9_]*'); do unset \"$v\"; done\n"
             "rm -f " MA_DIR "/reply.json\n"
             "\"%s\" -p \"$(cat " MA_DIR "/prompt.md)\" --output-format json --json-schema \"$(cat " MA_DIR "/schema.json)\" "
             "--permission-mode dontAsk --allowedTools Read Grep Glob --no-session-persistence > " MA_DIR "/reply.json\n"
             "s=$?; echo \"Q-Continuum: Claude answered (exit $s): " MA_DIR "/reply.json\"; exit $s", bin);
    job_reset(A.cj, "Ask Claude");
    job_add(A.cj, "claude", "Claude reads the mesh's logs and settings", cmd, "log.askClaude", false);
    A.cj->procs = 1;
    if (!job_start(A.cj, c->s.path, app_bashrc(), GetTime())) { ui_toast(TOAST_ERR, "Could not start Claude"); return; }
    memset(&AG, 0, sizeof AG);
    AG.running = true;
    pl_strlcpy(AG.path, c->s.path, sizeof AG.path);
    ui_toast(TOAST_INFO, "Asking Claude about this mesh: it reads the logs and settings (a minute or two)");
}

/* the Ask Claude job's end (from meshimp_on_job_finished) */
static void claude_done(const Job *j)
{
    AG.running = false;
    char p[PL_PATH]; pl_join(p, sizeof p, AG.path, MA_DIR "/reply.json");
    char *t = pl_read_file(p, NULL);
    MeshCfg m; double h; bool even;
    if (!A.cs || strcmp(A.cs->s.path, AG.path) || !stlmesh_improve_cfg(A.cs, &m, &h, &even)) { free(t); return; }
    bool ok = ma_parse(t, &m, &AG.r);
    free(t);
    if (!ok) {
        ui_toast(TOAST_ERR, "%s%s", j->stopped ? "Stopped. " : "", AG.r.err[0] ? AG.r.err : "Claude gave no answer (log.askClaude says why)");
        return;
    }
    AG.have = true;
    if (AG.r.nOk) ui_toast(TOAST_OK, "Claude suggests %d change%s (Mesh > Generate)", AG.r.nOk, AG.r.nOk == 1 ? "" : "s");
    else ui_toast(TOAST_OK, "Claude suggests no changes: its summary under Mesh > Generate says why");
}

static void try_agent(Case *c)
{
    if (!AG.have || AG.r.nOk <= 0) return;
    g_startAgent = true;
    if (!meshimp_start(c)) g_startAgent = false;
}

static float agent_panel(Case *c, float x, float y, float w)
{
    float y0 = y;
    if (!(AG.have && !strcmp(AG.path, c->s.path))) return 0;
    char t[160];
    if (AG.r.cost >= 0) pl_fmt_ui(t, sizeof t, "Claude's suggestion (about $%.2f of Claude usage)", AG.r.cost);
    else pl_strlcpy(t, "Claude's suggestion", sizeof t);
    y += section_head(x, y + 6, w, t, AG.r.summary) + 6;
    for (int i = 0; i < AG.r.n; i++) {
        const MaChange *ch = &AG.r.ch[i];
        char row[800], what[300];
        if (ch->kind == MA_ZONE) pl_fmt_ui(what, sizeof what, "Zone: sphere r %.3g m at (%.4g %.4g %.4g), cells %.3g %% of the base", ch->r, ch->c[0], ch->c[1], ch->c[2], ch->sizePct);
        else if (ch->kind == MA_SETTING) pl_fmt_ui(what, sizeof what, "Setting %s = %s", ch->path, ch->value);
        else pl_fmt_ui(what, sizeof what, "%s %s = %s", ch->file, ch->path, ch->value);
        if (ch->ok) pl_fmt_ui(row, sizeof row, "%s: %s", what, ch->why);
        else pl_fmt_ui(row, sizeof row, "Not used: %s (%s)", what, ch->err);
        y += ui_text_wrap(F_REG, 13, row, (Rectangle){ x + 14, y, w - 14, 80 }, 19, ch->ok ? TH.text2 : TH.text3, true) + 6;
    }
    if (!AG.r.n) { ui_text(F_REG, 13, "No changes: the summary says why.", x + 14, y, TH.text3); y += 24; }
    y += 6;
    float bx = x;
    if (AG.r.nOk > 0 && !A.cj->active && MI.stage == ST_IDLE) {
        const char *lab = AG.r.nOk == 1 ? "Try it as a pass" : "Try them as a pass";
        float bw = ui_button_width(ICON_PLAY, lab);
        if (ui_button(ui_id("ag-try"), (Rectangle){ bx, y, bw, 36 }, ICON_PLAY, lab, BTN_PRIMARY)) try_agent(c);
        ui_tooltip((Rectangle){ bx, y, bw, 36 }, AG.r.layersOnly ? "One pass with these changes, only the layer stage again; kept if it comes out better, else the best put back"
                                                                 : "One pass with these changes, the whole mesh again; kept if it comes out better, else the best put back");
        bx += bw + 10;
    }
    float dw = ui_button_width(ICON_X, "Dismiss");
    if (ui_button(ui_id("ag-dismiss"), (Rectangle){ bx, y, dw, 36 }, ICON_X, "Dismiss", BTN_GHOST)) AG.have = false;
    y += 50;
    return y - y0;
}

/* what the passes aim at, with the y+ and where it comes from */
static float goal_line(Case *c, float x, float y, float w)
{
    char t[700], h[32], g[200];
    const MiWant *k = want_now();
    const YplusNow *o = yplus_now(c);
    int n = snprintf(g, sizeof g, "checkMesh passed, no face over %g°", k->ortho);
    if (k->full > 0) n += snprintf(g + n, sizeof g - (size_t)n, ", every layer on %g %% of the wall", 100 * k->full);
    if (k->corner > 0) snprintf(g + n, sizeof g - (size_t)n, ", %g %% of the layers at sharp corners", 100 * k->corner);
    if (k->y <= 0) pl_fmt_ui(t, sizeof t, "Good enough: %s.", g);
    else if (!o) pl_fmt_ui(t, sizeof t, "Good enough: %s. The y+ joins in once Physics > Setup has a turbulence model and an inlet speed.", g);
    else {
        if (o->want < 1e-3) pl_fmt_ui(h, sizeof h, "%.3g µm", o->want * 1e6); else pl_fmt_ui(h, sizeof h, "%.3g mm", o->want * 1e3);
        pl_fmt_ui(t, sizeof t, "Good enough: %s, y+ ≈ %.3g on %g %% (a first cell of %s, from %s%s).", g, o->g.target, 100 * k->y, h,
                  o->measured ? "the last run's y+" : TextFormat("%.3g m/s at %s", o->g.U, o->g.opening),
                  o->g.noLog ? "; this flow is too slow for wall functions, so the walls are resolved" : "");
    }
    return ui_text_wrap(F_REG, 13, t, (Rectangle){ x, y, w, 60 }, 19, TH.text3, true) + 10;
}

/* Tune the layers: the width used with its gap, 0 when there are none to tune */
float tune_button(Case *c, const char *id, float x, float y, const MeshCfg *m, float h, bool primary)
{
    if (!m->prism || m->layers < 1) return 0;
    float bw = ui_button_width(ICON_LAYERS, "Tune the layers");
    ui_disable(A.cj->active || MI.stage != ST_IDLE);
    if (ui_button(ui_id(id), (Rectangle){ x, y, bw, h }, ICON_LAYERS, "Tune the layers", primary ? BTN_PRIMARY : BTN_SECONDARY)) { A.meshTab = 3; meshimp_tune(c); }
    ui_disable(false);
    ui_tooltip((Rectangle){ x, y, bw, h }, "Only the prism layers, again and again on the mesh kept from before them: grown one at a time and carried round the corners, "
                                           "then as thin as the y+ wants and the cells allow. The rest of the mesh stays; the best is kept");
    return bw + 10;
}

static void forget_tried(void) { MI.spent = 0; MI.why[0] = 0; save_state(); }

float meshimp_panel(Case *c, float x, float y, float w)
{
    float y0 = y;
    static char looked[PL_PATH];                           /* the saved record, read once a case */
    if (MI.stage == ST_IDLE && !same_case(c->s.path) && strcmp(looked, c->s.path)) {
        pl_strlcpy(looked, c->s.path, sizeof looked);
        load_state(c->s.path);
    }
    bool mine = same_case(c->s.path) && MI.n > 0 && (MI.loop || MI.n > 1 || MI.why[0]);
    bool busy = MI.stage != ST_IDLE;
    if (mine) {
        char t[200];
        if (busy && MI.loop) pl_fmt_ui(t, sizeof t, "Improving the mesh: round %d, pass %d of up to %d", MI.round, MI.n - MI.roundStart + (MI.stage == ST_WATCH ? 0 : 1),
                                       stlmesh_improve_passes(c));
        else pl_strlcpy(t, "Improving the mesh", sizeof t);
        if (busy && MI.loop && MI.tune) pl_fmt_ui(t, sizeof t, "Tuning the layers: pass %d of up to %d", MI.n - MI.roundStart + (MI.stage == ST_WATCH ? 0 : 1), stlmesh_improve_passes(c));
        y += section_head(x, y + 6, w, t, busy ? (MI.tune ? "Each pass grows the layers again on the same mesh, toward layers that run on round the part and the y+; the best is kept."
                                                  : MI.quality ? "Each pass tightens one thing from the best mesh so far; the best is kept."
                                                             : "Each pass changes one thing, from where the best so far goes wrong; the best is kept.")
                                              : MI.why) + 6;
        int rows = MI.n + (MI.stage == ST_WATCH && MI.loop ? 1 : 0);
        int from = rows > MI_ROWS ? rows - MI_ROWS : 0;
        if (from > 0) {
            char e[120]; pl_fmt_ui(e, sizeof e, "%d earlier pass%s (pass %d is the best)", from, from == 1 ? "" : "es", MI.best + 1);
            ui_text(F_REG, 13, e, x, y, TH.text3); y += 22;
        }
        for (int i = from; i < rows && i < MI_MAX; i++) {
            int ri = i < MI.n ? MI.inRound[i] : MI.round;
            if (MI.round > 1 && ri > 0 && (i == from || ri != MI.inRound[i - 1])) {
                char r[40]; pl_fmt_ui(r, sizeof r, "Round %d", ri);
                ui_text(F_SEMI, 12.5f, r, x, y + 2, TH.text3); y += 22;
            }
            char s[300], row[600];
            if (i < MI.n) mi_summary(&MI.pass[i], s, sizeof s); else pl_strlcpy(s, "meshing ...", sizeof s);
            if (i == MI.n - 1 && MI.stage == ST_CHECKING && !MI.fromStart) pl_strlcpy(s, "counting its layers ...", sizeof s);
            pl_fmt_ui(row, sizeof row, "%d. %s", i + 1, MI.what[i]);
            bool best = i == MI.best && i < MI.n;
            Color col = i < MI.n && mi_clean(&MI.pass[i]) ? TH.ok : best ? TH.text : TH.text2;
            float th = ui_text_wrap(F_SEMI, 13.5f, row, (Rectangle){ x, y, w * 0.55f, 60 }, 19, col, true);
            char s2[340]; pl_fmt_ui(s2, sizeof s2, "%s%s", s, best ? "  (best)" : "");
            float th2 = ui_text_wrap(F_REG, 13, s2, (Rectangle){ x + w * 0.57f, y, w * 0.43f, 60 }, 19, best ? TH.text : TH.text3, true);
            y += fmaxf(th, th2) + 8;
        }
        if (busy && MI.loop) {
            float bw = ui_button_width(ICON_SQUARE, "Stop improving");
            if (ui_button(ui_id("mi-stop"), (Rectangle){ x, y, bw, 34 }, ICON_SQUARE, "Stop improving", BTN_GHOST) && A.cj->active) job_stop(A.cj, GetTime());
            y += 46;
        }
    }
    if (!A.cj->active && !busy && c->s.meshed) {
        MeshCfg m; double h; bool even;
        if (stlmesh_improve_cfg(c, &m, &h, &even)) {
            bool have = same_case(c->s.path) && MI.n > 0;
            bool fails = have ? !mi_clean(&MI.pass[MI.best]) : !meshimp_ok(c->s.path);
            y += goal_line(c, x, y, w);
            const char *lab = fails ? "Improve the mesh" : have && MI.round > 0 ? "Improve it again" : "Improve the quality";
            float bw = ui_button_width(ICON_SPARKLES, lab), bx = x;
            if (ui_button(ui_id("mi-start"), (Rectangle){ bx, y, bw, 36 }, ICON_SPARKLES, lab, fails ? BTN_PRIMARY : BTN_SECONDARY)) meshimp_start(c);
            ui_tooltip((Rectangle){ bx, y, bw, 36 }, fails
                ? "checkMesh fails on this mesh: pass after pass, change one thing (snappy held to checkMesh's limits, a thinner layer stack, "
                  "fewer layers, more snapping, finer surface cells) and keep the best"
                : "Another round: pass after pass, hold snappy to tighter quality limits (non-orthogonality lower each time), first in the "
                  "layer stage, then the whole mesh, then more snapping, and keep the best. Press it again for another round");
            bx += bw + 10;
            bx += tune_button(c, "mi-tune", bx, y, &m, 36, false);
            char bin[PL_PATH];
            static double lookedAt = -100; static bool found;   /* PATH looked at every few seconds, not each frame */
            if (GetTime() - lookedAt > 5) { found = claude_bin(bin, sizeof bin); lookedAt = GetTime(); }
            if (found) {
                float cw = ui_button_width(ICON_SPARKLES, "Ask Claude");
                if (ui_button(ui_id("ag-ask"), (Rectangle){ bx, y, cw, 36 }, ICON_SPARKLES, "Ask Claude", BTN_SECONDARY)) ask_claude(c);
                ui_tooltip((Rectangle){ bx, y, cw, 36 }, "Send this mesh to a Claude agent (Claude Code, your login): it reads the settings, the logs and "
                                                       "the passes so far, read-only, and suggests changes you can try as a pass. Uses some of your Claude usage");
                bx += cw + 10;
            }
            if (have && MI.spent) {
                float fw = ui_button_width(ICON_ROTATE_CCW, "Forget what was tried");
                if (ui_button(ui_id("mi-forget"), (Rectangle){ bx, y, fw, 36 }, ICON_ROTATE_CCW, "Forget what was tried", BTN_GHOST)) forget_tried();
                ui_tooltip((Rectangle){ bx, y, fw, 36 }, "Changes that didn't help from the best mesh aren't tried again; forget that, and the next round may try them");
            }
            y += 50;
        }
    }
    if (!busy && !A.cj->active) y += agent_panel(c, x, y, w);
    else if (AG.running && !strcmp(AG.path, c->s.path)) {
        ui_text(F_REG, 13, "Claude is reading the mesh's logs and settings ...", x, y + 4, TH.text3);
        y += 28;
    }
    return y - y0;
}
