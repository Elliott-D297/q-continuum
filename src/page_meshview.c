/* page_meshview.c -- Mesh > View: the mesh of any case in 3-D. Its boundary surface (xsection.c ms_load), a colour
 * per patch with flat shading, the face outlines when there are few enough to see, a legend to hide patches (the
 * outer walls hide what is inside), and the counts. Drag to turn it (freely, or about x, y or z alone: orbit.c), right-drag
 * (or Shift+drag) to move it, the wheel to zoom, double-click to fit. Drawn into a texture only when something changed, so it costs nothing idle. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "orbit.h"
#include "rlgl.h"
#include "xsection.h"
#include "layercheck.h"

#define MAX_EDGES 600000                           /* face outlines drawn up to this many segments */

static struct {
    MeshSurf  M;
    char      path[PL_PATH];                       /* the polyMesh folder loaded */
    time_t    mt;
    Model     model[MS_MAX_PATCHES]; bool hasModel[MS_MAX_PATCHES];
    bool      hidden[MS_MAX_PATCHES];
    RenderTexture2D rt; int rtW, rtH; bool rtOk;
    bool      dirty, edges, dragging, panning;
    Orbit     O;                                   /* the camera around the target */
    Vector2   last;
    double    lastClick;
    int       up;                                  /* the axis kept up, turned about (0 x, 1 y, 2 z; -1: the case's) */
    float     aspect, fitAspect;                   /* the view's width / height now, and when it was last fitted */
    bool      touched;                             /* turned or zoomed by hand since the fit: a resize leaves it alone */
    bool      layers;                              /* coloured by the prism layers standing on each face */
    const void *layersFor;                         /* the check the models are coloured by (NULL: patches) */
    double    themeSig;                            /* the theme colours the models were built in */
} V = { .edges = true, .up = -1, .O = { .upAxis = 1, .spin = -1, .back = { 0.583f, 0.434f, 0.687f }, .up = { -0.281f, 0.900f, -0.333f } } };

/* the camera looking along an axis: down onto it when it is up, else level (the up axis' frame: orbit.h) */
static void look_along(int k)
{
    int u = V.O.upAxis;
    if (k == u) orbit_set(&V.O, 0, 1.5607f);
    else if (k == (u + 2) % 3) orbit_set(&V.O, 1.5708f, 0);
    else orbit_set(&V.O, 0, 0);
    V.dirty = true;
}

static void set_up(int u) { V.up = u; V.O.upAxis = u; orbit_set(&V.O, 0.7f, 0.45f); }

static Color patch_color(int i, const char *type)
{
    if (!strcmp(type, "empty")) return ui_mix(TH.surface2, TH.text3, 0.35f);
    if (!strcmp(type, "symmetry") || !strcmp(type, "symmetryPlane") || !strcmp(type, "wedge")) return ui_mix(TH.text3, TH.info, 0.4f);
    return TH.series[i % 10];
}

static void unload_models(void)
{
    for (int i = 0; i < MS_MAX_PATCHES; i++) if (V.hasModel[i]) { UnloadModel(V.model[i]); V.hasModel[i] = false; }
}

/* one model per patch: three vertices per triangle, the colour shaded by a fixed light from above and the side */
static void build_models(const LayerCheck *lc)
{
    unload_models();
    const MeshSurf *m = &V.M;
    float L[3] = { 0.45f, 0.75f, 0.5f };
    float ll = sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    for (int k = 0; k < 3; k++) L[k] /= ll;
    for (int p = 0; p < m->nPatch; p++) {
        long n = 0;
        for (long t = 0; t < m->nTri; t++) if (m->triPatch[t] == p) n++;
        if (!n || n * 3 > 0x7fffffff / 4) continue;
        Mesh mesh = { 0 };
        mesh.vertexCount = (int)(n * 3);
        mesh.triangleCount = (int)n;
        mesh.vertices = MemAlloc((unsigned)(sizeof(float) * 3 * (size_t)mesh.vertexCount));
        mesh.colors = MemAlloc((unsigned)(4 * (size_t)mesh.vertexCount));
        if (!mesh.vertices || !mesh.colors) { MemFree(mesh.vertices); MemFree(mesh.colors); continue; }
        Color base = patch_color(p, m->ptype[p]);
        long v = 0;
        for (long t = 0; t < m->nTri; t++) {
            if (m->triPatch[t] != p) continue;
            const float *nr = &m->nrm[t * 3];
            float d = fabsf(nr[0] * L[0] + nr[1] * L[1] + nr[2] * L[2]);       /* two-sided: faces point either way */
            float k = 0.42f + 0.58f * d;
            Color fc = base;
            if (lc) {
                long f = m->triFace[t]; int n = f < lc->nBnd ? lc->layers[f] : LC_NOT_WALL, asked = lc->asked;
                for (int i = 0; i < lc->nPatch; i++) if (!strcmp(lc->p[i].name, m->patch[p])) asked = lc->p[i].asked;
                fc = n == LC_NOT_WALL ? ui_mix(TH.surface2, TH.text3, 0.45f) : layercheck_color(n, asked);
            }
            Color c = { (unsigned char)(fc.r * k), (unsigned char)(fc.g * k), (unsigned char)(fc.b * k), 255 };
            memcpy(&mesh.vertices[v * 3], &m->tri[t * 9], sizeof(float) * 9);
            for (int q = 0; q < 3; q++) memcpy(&mesh.colors[(v + q) * 4], &c, 4);
            v += 3;
        }
        UploadMesh(&mesh, false);
        V.model[p] = LoadModelFromMesh(mesh);
        V.hasModel[p] = true;
    }
}

/* the mesh's box as close as its corners allow from where the camera looks, each corner inside the vertical and the
   horizontal field of view of the view's real shape (it was 1.9 diagonals away: a part filled a fifth of the view) */
static void fit_distance(void)
{
    const MeshSurf *m = &V.M;
    float d[3] = { m->hi[0] - m->lo[0], m->hi[1] - m->lo[1], m->hi[2] - m->lo[2] };
    float tv = tanf(35.f / 2 * DEG2RAD), th = tv * fmaxf(V.aspect > 0 ? V.aspect : 1.6f, 0.1f);
    Vector3 back = V.O.back, right = orbit_right(&V.O), up = V.O.up;
    float need = 1e-9f;
    for (int c = 0; c < 8; c++) {
        float p[3] = { (c & 1 ? d[0] : -d[0]) / 2, (c & 2 ? d[1] : -d[1]) / 2, (c & 4 ? d[2] : -d[2]) / 2 };
        float x = p[0] * right.x + p[1] * right.y + p[2] * right.z, y = p[0] * up.x + p[1] * up.y + p[2] * up.z;
        float z = p[0] * back.x + p[1] * back.y + p[2] * back.z;
        need = fmaxf(need, fmaxf(z + fabsf(x) / th, z + fabsf(y) / tv));
    }
    V.O.dist = need * 1.12f;
}

static void fit(void)
{
    const MeshSurf *m = &V.M;
    V.O.target = (Vector3){ (m->lo[0] + m->hi[0]) / 2, (m->lo[1] + m->hi[1]) / 2, (m->lo[2] + m->hi[2]) / 2 };
    float dx = m->hi[0] - m->lo[0], dy = m->hi[1] - m->lo[1], dz = m->hi[2] - m->lo[2];
    /* a 2-D case (one thin direction): look straight at its plane */
    float mn = fminf(dx, fminf(dy, dz)), mx = fmaxf(dx, fmaxf(dy, dz));
    if (mx > 0 && mn < mx * 0.02f) look_along(dz == mn ? 2 : dy == mn ? 1 : 0);
    fit_distance();
    V.fitAspect = V.aspect;
    V.dirty = true;
}

static Camera3D camera(void) { return orbit_camera(&V.O); }

static void redraw(Rectangle r)
{
    float s = ui_scale();
    int w = (int)(r.width * s), h = (int)(r.height * s);
    if (w < 8 || h < 8) return;
    if (!V.rtOk || w != V.rtW || h != V.rtH) {
        if (V.rtOk) UnloadRenderTexture(V.rt);
        V.rt = LoadRenderTexture(w, h);
        V.rtOk = V.rt.id != 0; V.rtW = w; V.rtH = h;
    }
    if (!V.rtOk) return;
    EndScissorMode();
    BeginTextureMode(V.rt);
    ClearBackground(TH.dark ? (Color){ 10, 14, 22, 255 } : (Color){ 236, 240, 247, 255 });
    rlDrawRenderBatchActive();
    Camera3D cam = camera();
    BeginMode3D(cam);
    rlSetClipPlanes(V.O.dist * 0.01, V.O.dist * 20.0);
    rlDisableBackfaceCulling();
    for (int p = 0; p < V.M.nPatch; p++) if (V.hasModel[p] && !V.hidden[p]) DrawModel(V.model[p], (Vector3){ 0, 0, 0 }, 1, WHITE);
    if (V.edges && V.M.edge) {
        /* outlines a hair in front of the faces: drawn after them with a little depth offset toward the camera */
        Color ec = TH.dark ? (Color){ 0, 0, 0, 120 } : (Color){ 20, 30, 50, 90 };
        Vector3 to = { cam.position.x - cam.target.x, cam.position.y - cam.target.y, cam.position.z - cam.target.z };
        float tl = sqrtf(to.x * to.x + to.y * to.y + to.z * to.z); float k = V.O.dist * 0.0015f / fmaxf(tl, 1e-12f);
        to.x *= k; to.y *= k; to.z *= k;
        rlBegin(RL_LINES);
        rlColor4ub(ec.r, ec.g, ec.b, ec.a);
        for (long e = 0; e < V.M.nEdge; e++) {
            if (V.hidden[V.M.edgePatch[e]]) continue;
            const float *g = &V.M.edge[e * 6];
            rlVertex3f(g[0] + to.x, g[1] + to.y, g[2] + to.z);
            rlVertex3f(g[3] + to.x, g[4] + to.y, g[5] + to.z);
        }
        rlEnd();
    }
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    EndMode3D();
    rlSetClipPlanes(RL_CULL_DISTANCE_NEAR, RL_CULL_DISTANCE_FAR);
    /* the axes, bottom left */
    float ax = 46 * s, ay = h - 46 * s, al = 28 * s;
    orbit_draw_axes(&V.O, ax, ay, al, s);
    EndTextureMode();
    ui_restore_2d();
    V.dirty = false;
}

void meshview_layers(bool on) { V.layers = on; }

void meshview_release(void)
{
    unload_models();
    if (V.rtOk) { UnloadRenderTexture(V.rt); V.rtOk = false; }
    V.layersFor = NULL;
    V.path[0] = 0;                                         /* switched on again: read the mesh afresh */
}

float meshview_panel(Rectangle r, Case *c)
{
    char dir[PL_PATH]; pl_join(dir, sizeof dir, c->s.path, case_rpath(c, "constant/polyMesh"));
    char own[PL_PATH]; pl_join(own, sizeof own, dir, "owner");
    time_t mt = pl_mtime(own);
    if (strcmp(V.path, dir) || mt != V.mt) {               /* another case or region, or a new mesh */
        if (strcmp(V.path, dir)) V.up = -1;                /* another case: its own up */
        pl_strlcpy(V.path, dir, sizeof V.path); V.mt = mt;
        ms_load(&V.M, dir, MAX_EDGES);
        memset(V.hidden, 0, sizeof V.hidden);
        if (V.M.ok) { if (V.up < 0) { int su = stlmesh_up_axis(c); set_up(su >= 0 ? su : 1); } build_models(NULL); V.layersFor = NULL; V.touched = false; fit(); }
        else unload_models();
        V.dirty = true;
    }
    {   /* the patch colours are baked into the models: a theme change builds them again */
        double th = TH.dark ? 0.5 : 0;
        for (int i = 0; i < 10; i++) th += (TH.series[i].r * 3.0 + TH.series[i].g * 5.0 + TH.series[i].b * 7.0) * (i + 1);
        /* by layers: the check of this same mesh (a region's isn't made) */
        const char *why = NULL;
        const LayerCheck *lc = V.layers && V.M.ok && !c->region[0] ? layercheck_get(c, &why) : NULL;
        if (lc && lc->nBnd != V.M.nFaces - V.M.nInternal) lc = NULL;
        if (V.M.ok && (th != V.themeSig || V.layersFor != (const void *)lc)) { build_models(lc); V.dirty = true; }
        V.layersFor = lc;
        V.themeSig = th;
    }
    float y = r.y;
    if (!V.M.ok) {
        const char *t = mt ? "The mesh could not be read" : "No mesh to show yet";
        const char *d = V.M.err[0] ? V.M.err : "Generate the mesh first.";
        float ch = callout_height(r.width, t, d);
        callout((Rectangle){ r.x, y, r.width, ch }, mt ? TOAST_WARN : TOAST_INFO, ICON_GRID_3X3, t, d);
        y += ch + 12;
        if (!mt) {
            ui_disable(A.cj->active);
            if (ui_button(ui_id("mv-gen"), (Rectangle){ r.x, y, 160, 36 }, ICON_PLAY, "Generate mesh", BTN_PRIMARY)) app_generate_mesh();
            ui_disable(false);
            y += 48;
        }
        return y - r.y;
    }
    const MeshSurf *m = &V.M;
    /* counts */
    char t[300], cells[32], faces[32], pts[32];
    /* compact (2.22M): the full digits pushed the size off the end at a 1.5 scale */
    long cnt[3] = { m->nCells, m->nFaces, m->nPoints }; char *out[3] = { cells, faces, pts };
    for (int k = 0; k < 3; k++) {
        if (cnt[k] >= 1000000) snprintf(out[k], 32, "%.2fM", cnt[k] / 1e6);
        else if (cnt[k] >= 10000) snprintf(out[k], 32, "%.1fk", cnt[k] / 1e3);
        else snprintf(out[k], 32, "%ld", cnt[k]);
    }
    pl_fmt_ui(t, sizeof t, "%s cells  ·  %s faces  ·  %s points  ·  %d patches  ·  %.4g x %.4g x %.4g m", cells, faces, pts, m->nPatch,
              m->hi[0] - m->lo[0], m->hi[1] - m->lo[1], m->hi[2] - m->lo[2]);
    ui_text_clip(F_MED, 13, t, r.x, y + 9, r.width - 540, TH.text2);   /* clear of the tools at the right */
    /* tools */
    float bx = r.x + r.width;
    float fw = ui_button_width(ICON_REFRESH_CW, "Fit");
    bx -= fw;
    if (ui_button(ui_id("mv-fit"), (Rectangle){ bx, y, fw, 32 }, ICON_REFRESH_CW, "Fit", BTN_GHOST)) { V.touched = false; fit(); }
    static const char *views[] = { "x", "y", "z" };
    for (int k = 2; k >= 0; k--) {
        bx -= 38;
        char lab[8]; snprintf(lab, sizeof lab, "%s", views[k]);
        if (ui_button(ui_idn(ui_id("mv-axis"), k), (Rectangle){ bx, y, 34, 32 }, NULL, lab, BTN_SECONDARY)) {
            look_along(k); fit_distance();
        }
        ui_tooltip((Rectangle){ bx, y, 34, 32 }, k == 0 ? "Look along x" : k == 1 ? "Look along y" : "Look along z");
    }
    ui_text(F_MED, 12, ui_cap("Look"), bx - 34, y + 9, TH.text2);    /* the buttons above: look along an axis */
    bx -= 34;
    {   /* which axis is up, turned about */
        static const char *ax[] = { "X", "Y", "Z" };
        bx -= 136;
        int uu = V.up < 0 ? 1 : V.up;
        ui_text(F_MED, 12, ui_cap("Up"), bx - 26, y + 9, TH.text2);
        if (ui_segmented(ui_id("mv-up"), (Rectangle){ bx, y, 120, 32 }, ax, 3, &uu) && uu != V.up) { set_up(uu); fit(); }
        ui_tooltip((Rectangle){ bx, y, 120, 32 }, "The axis that points up in the view");
        bx -= 30;
    }
    bx -= 120;
    bool ed = V.edges;
    ui_disable(!m->edge);
    ui_checkbox(ui_id("mv-edges"), (Rectangle){ bx, y + 6, 110, 20 }, &ed, "Edges");
    ui_disable(false);
    if (!m->edge) ui_tooltip((Rectangle){ bx, y, 110, 32 }, "Too many faces to outline");
    if (ed != V.edges) { V.edges = ed; V.dirty = true; }
    y += 44;
    /* the view and the legend beside it */
    float lw = fminf(260, r.width * 0.28f);
    Rectangle view = { r.x, y, r.width - lw - 14, fmaxf(360, r.height - (y - r.y)) };
    ui_rect(view, 12, TH.dark ? (Color){ 10, 14, 22, 255 } : (Color){ 236, 240, 247, 255 });
    V.aspect = view.height > 0 ? view.width / view.height : 1.6f;
    if (!V.touched && fabsf(V.aspect - V.fitAspect) > 0.01f) fit();   /* the first frame knows the view's shape; a resize too */
    Rectangle turnR = { view.x + 12, view.y + 10, orbit_tools_w(false) + 16, 40 };   /* drawn over the view, top left */
    bool hov = ui_hovered(view) && !ui_hovered(turnR) && A.modal == MD_NONE;
    Vector2 mp = ui_mouse();
    if (hov && ui_pressed(view)) {
        if (ui_time() - V.lastClick < 0.35) { V.touched = false; fit(); V.lastClick = 0; }
        else V.lastClick = ui_time();
        bool shift = inp_key_down(KEY_LEFT_SHIFT) || inp_key_down(KEY_RIGHT_SHIFT);
        V.dragging = !shift; V.panning = shift; V.last = mp;
    }
    if (hov && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) { V.panning = true; V.dragging = false; V.last = mp; }
    if (V.dragging || V.panning) {
        bool down = V.dragging ? ui_mouse_down() : (IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || ui_mouse_down());
        if (!down) V.dragging = V.panning = false;
        else {
            float dx = mp.x - V.last.x, dy = mp.y - V.last.y;
            if (dx != 0 || dy != 0) {
                if (V.dragging) orbit_drag(&V.O, V.last, mp, (Vector2){ view.x + view.width / 2, view.y + view.height / 2 });
                else orbit_pan(&V.O, dx, dy);
                V.dirty = true; V.touched = true;
            }
            V.last = mp;
            ui_request_frames(2);
        }
    }
    if (hov) {
        if (orbit_keys(&V.O)) V.dirty = true;
        float wh = ui_take_wheel();
        if (wh != 0) { V.O.dist *= powf(0.88f, wh); V.dirty = true; V.touched = true; }
        ui_cursor(V.panning ? MOUSE_CURSOR_RESIZE_ALL : MOUSE_CURSOR_POINTING_HAND);
    }
    if (V.dirty) redraw(view);
    if (V.rtOk) {
        DrawTexturePro(V.rt.texture, (Rectangle){ 0, 0, (float)V.rtW, -(float)V.rtH }, view, (Vector2){ 0, 0 }, 0, WHITE);
    }
    ui_rect_lines(view, 12, 1, TH.lineSoft);
    ui_register(ui_id("mv-view"), view, "Mesh view");
    ui_rect(turnR, 9, ui_alpha(TH.surface, 0.82f));
    if (orbit_tools(&V.O, "mv", turnR.x + 8, turnR.y + 5, false)) V.dirty = true;
    char how[200]; snprintf(how, sizeof how, "%s  ·  right-drag or Shift+drag to move  ·  wheel to zoom  ·  double-click to fit", orbit_hint(&V.O));
    how[0] = (char)(how[0] - 'a' + 'A');
    ui_text_clip(F_REG, 12, how, view.x + 96, view.y + view.height - 22, view.width - 110,            /* right of the axes */
            TH.dark ? (Color){ 200, 210, 230, 160 } : (Color){ 60, 70, 90, 170 });
    /* legend: click a patch to hide or show it */
    float lx = view.x + view.width + 14, ly = y;
    if (!c->region[0]) {
        static const char *by[] = { "Patches", "Prism layers" };
        int k = V.layers;
        if (ui_segmented(ui_id("mv-by"), (Rectangle){ lx, ly, lw, 32 }, by, 2, &k)) V.layers = k;
        ui_tooltip((Rectangle){ lx, ly, lw, 32 }, "Colour the walls by patch, or by how many prism layers stand on each face");
        ly += 42;
        if (V.layers) {
            const char *why = NULL; const LayerCheck *lc = layercheck_get(c, &why);
            if (lc && lc->asked > 0) layercheck_scale(lx, ly, lw, lc->asked);
            else ui_text_clip(F_REG, 12.5f, lc ? "No prism layers on the walls" : why ? why : "Counting the layers ...", lx, ly + 4, lw, TH.text3);
            ly += 44;
        }
    }
    ui_text(F_SEMI, 13, ui_cap("Patches"), lx, ly, head_color());
    ly += 24;
    Rectangle lr = { lx, ly, lw, view.y + view.height - ly };
    static UiScroll ls;
    float top = ui_scroll_begin(&ls, lr), yy = top;
    for (int p = 0; p < m->nPatch; p++) {
        Rectangle row = { lx, yy, lw - 10, 40 };
        if (ui_row(ui_idn(ui_id("mv-patch"), p), row, false)) { V.hidden[p] = !V.hidden[p]; V.dirty = true; }
        ui_register(ui_idn(ui_id("mv-patch"), p), row, m->patch[p]);
        Color pc = V.layersFor ? TH.text3 : patch_color(p, m->ptype[p]);   /* by layers: the patches have no colour of their own */
        ui_rect((Rectangle){ row.x + 8, row.y + 12, 14, 14 }, 4, V.hidden[p] ? ui_alpha(pc, 0.25f) : pc);
        ui_text_clip(F_MONO_MED, 12.5f, m->patch[p], row.x + 30, row.y + 4, row.width - 36, V.hidden[p] ? TH.text3 : TH.text);
        char sub[96]; pl_fmt_ui(sub, sizeof sub, "%s  ·  %ld faces%s", m->ptype[p], m->patchFaces[p], V.hidden[p] ? "  ·  hidden" : "");
        ui_text_clip(F_REG, 11.5f, sub, row.x + 30, row.y + 22, row.width - 36, TH.text3);
        yy += 42;
    }
    ui_scroll_end(&ls, yy - top);
    return view.y + view.height - r.y;
}
