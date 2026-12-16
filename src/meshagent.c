/* meshagent.c -- Ask Claude about this mesh: the brief, the schema, the answer read and checked (see meshagent.h) */
#define _GNU_SOURCE
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "meshagent.h"
#include "qjson.h"

/* the STL mesher settings Claude may change: mesher.ini's key, the field, its kind and range */
enum { T_D = 0, T_I, T_B, T_EVEN };
typedef struct { const char *key; size_t off; int type; double lo, hi; const char *words; } MaSetting;
static const MaSetting MA_SETTINGS[] = {
    { "base_size",            offsetof(MeshCfg, base),         T_D, 1e-6, 10,   "the background (blockMesh) cell size, m" },
    { "target_size_pct",      offsetof(MeshCfg, targetPct),    T_D, 1,    400,  "the surface's target cell size, % of the base" },
    { "min_size_pct",         offsetof(MeshCfg, minPct),       T_D, 0.5,  100,  "the surface's smallest cells, % of the base (where it bends)" },
    { "curvature_points",     offsetof(MeshCfg, curvature),    T_D, 4,    720,  "cells per circle on curved surfaces" },
    { "surface_growth",       offsetof(MeshCfg, surfGrowth),   T_D, 1.05, 2,    "growth of surface cells away from the small ones" },
    { "volume_growth",        offsetof(MeshCfg, volGrowth),    T_D, 1.05, 2,    "growth of volume cells (sets nCellsBetweenLevels)" },
    { "feature_angle",        offsetof(MeshCfg, featureAngle), T_D, 5,    90,   "edges sharper than this are kept (degrees)" },
    { "prism_layers_on",      offsetof(MeshCfg, prism),        T_B, 0,    1,    "prism layers on the walls (0 or 1)" },
    { "prism_layers",         offsetof(MeshCfg, layers),       T_I, 1,    60,   "how many prism layers" },
    { "prism_thickness_pct",  offsetof(MeshCfg, prismPct),     T_D, 0.1,  1000, "the layer stack's total thickness, % of the base" },
    { "prism_stretching",     offsetof(MeshCfg, stretch),      T_D, 1,    2,    "each layer this times the one below" },
    { "prism_even_surface",   offsetof(MeshCfg, evenLayers),   T_EVEN, -1, 1,   "layered walls' surface cells one size: -1 automatic, 0 no, 1 yes" },
    { "prism_layer_by_layer", offsetof(MeshCfg, layerWrap),    T_B, 0,    1,    "the layers grown one at a time and wrapped round sharp edges, so they run on round corners (0 or 1)" },
    { "max_non_ortho",        offsetof(MeshCfg, maxNonOrtho),  T_D, 30,   85,   "meshQualityDict maxNonOrtho" },
    { "max_skewness",         offsetof(MeshCfg, maxSkew),      T_D, 0.5,  20,   "meshQualityDict maxInternalSkewness (boundary: 5 times)" },
};
#define NSET ((int)(sizeof MA_SETTINGS / sizeof MA_SETTINGS[0]))

static const MaSetting *setting(const char *key)
{
    for (int i = 0; i < NSET; i++) if (!strcmp(MA_SETTINGS[i].key, key)) return &MA_SETTINGS[i];
    return NULL;
}

const char *ma_schema(void)
{
    return "{\"type\":\"object\",\"additionalProperties\":false,"
           "\"properties\":{"
           "\"summary\":{\"type\":\"string\",\"description\":\"What is wrong with the mesh and why, and what the changes should do, in plain words for an engineer (under 150 words)\"},"
           "\"layersOnly\":{\"type\":\"boolean\",\"description\":\"true only if every change leaves the castellated and snapped mesh as it is (prism layer settings, addLayersControls, meshQualityDict), so only the layer stage reruns\"},"
           "\"changes\":{\"type\":\"array\",\"maxItems\":8,\"items\":{\"type\":\"object\",\"additionalProperties\":false,"
           "\"properties\":{"
           "\"kind\":{\"type\":\"string\",\"enum\":[\"override\",\"setting\",\"zone\"]},"
           "\"file\":{\"type\":\"string\",\"description\":\"override: system/snappyHexMeshDict or system/meshQualityDict\"},"
           "\"path\":{\"type\":\"string\",\"description\":\"override: the keyword path with / between levels, e.g. addLayersControls/featureAngle; setting: the mesher.ini key\"},"
           "\"value\":{\"type\":\"string\",\"description\":\"override or setting: the new value as written in the file\"},"
           "\"centre\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3,\"description\":\"zone: the sphere's centre in the mesh's coordinates, m\"},"
           "\"radius\":{\"type\":\"number\",\"description\":\"zone: radius, m\"},"
           "\"sizePct\":{\"type\":\"number\",\"description\":\"zone: the cell size inside, % of base_size\"},"
           "\"why\":{\"type\":\"string\"}},"
           "\"required\":[\"kind\",\"why\"]}}},"
           "\"required\":[\"summary\",\"changes\",\"layersOnly\"]}";
}

const char *ma_prompt(void)
{
    return "You are helping an engineer get a better snappyHexMesh mesh (OpenFOAM v2606) for a CFD run. Q-Continuum, the GUI "
           "they use, wrote mesher/improve/claude/brief.md in this case folder: read it first, then the files it names (logs, "
           "dictionaries, settings) as you need. You can only read files; you cannot run or change anything. "
           "Work out what limits this mesh (checkMesh's failed checks, its worst non-orthogonality and skewness, snappy's "
           "illegal faces, prism layers not grown) and propose at most 8 changes that Q-Continuum will try as one meshing pass "
           "and keep only if the mesh comes out better. Prefer few, targeted changes with a clear reason. Keep the prism layers "
           "the engineer asked for where you can (they set the wall's first cell for y+), keep the cell count in reach of the "
           "machine (the brief says), and say in the summary what the changes trade. Changes: 'override' sets a keyword in "
           "system/snappyHexMeshDict or system/meshQualityDict (Q-Continuum's Advanced panel; it writes the dictionaries from "
           "its settings and then applies these); 'setting' changes one of the STL mesher settings the brief lists; 'zone' adds "
           "a sphere refinement zone. If nothing would help, return no changes and say why.";
}

void ma_brief(Str *o, const MeshCfg *m, double h, const char *passTable)
{
    str_cat(o, "# The mesh, for Claude (written by Q-Continuum)\n\n");
    str_catf(o, "- Mesher: snappyHexMesh in 3-D (castellate and snap, then the prism layers in a second run on the kept snapped "
                "mesh: mesher/snapped/). Background cell (base_size) %.4g m; surface cells %g %% to %g %% of it.\n",
             m->base, m->minPct, m->targetPct);
    if (m->prism)
        str_catf(o, "- Prism layers: %d, stack %g %% of the base, stretching %g, relative sizes; the layered walls' surface cell as "
                    "written: %.4g m.\n", m->layers, m->prismPct, m->stretch, h);
    else str_cat(o, "- No prism layers.\n");
    str_catf(o, "- Quality limits written (system/meshQualityDict): maxNonOrtho %g, maxInternalSkewness %g, maxBoundarySkewness %g "
                "(mesher/advanced.ini may override). checkMesh flags non-orthogonality over 70 and skewness over 4.\n",
             m->maxNonOrtho, m->maxSkew, m->maxSkew * 5);
    str_catf(o, "- Refinement zones: %d of %d used.\n", m->nZones, STL_MAX_ZONES);
    str_cat(o, "\n## Files\n\n"
               "- mesher/mesher.ini: the STL mesher's settings (the ones you may change are listed below)\n"
               "- mesher/advanced.ini: Advanced panel values, one a line: `<file> <keyword/path> = <value>`\n"
               "- system/snappyHexMeshDict, system/meshQualityDict, system/blockMeshDict: as written for the last pass\n"
               "- log.snappyHexMesh (castellate and snap), log.snappyLayers (the layer stage: its table at the end says how many "
               "layers grew on each patch), log.checkMesh\n"
               "- mesher/improve/flagged/: the faces checkMesh flagged, as legacy VTK (when there are any)\n"
               "- mesher/improve/state: the passes so far (Q-Continuum's record)\n");
    str_cat(o, "\n## Settings you may change (kind 'setting', path = the key)\n\n");
    for (int i = 0; i < NSET; i++) {
        const MaSetting *s = &MA_SETTINGS[i];
        str_catf(o, "- %s: %s (%g to %g)\n", s->key, s->words, s->lo, s->hi);
    }
    str_cat(o, "\nOverrides (kind 'override'): any keyword of system/snappyHexMeshDict or system/meshQualityDict, the path with '/' "
               "between levels (castellatedMeshControls/..., snapControls/..., addLayersControls/..., meshQualityControls/..., or "
               "a meshQualityDict keyword). Zones (kind 'zone'): spheres, cell size as % of base_size, in the free zone slots.\n");
    if (passTable && *passTable) { str_cat(o, "\n## The passes so far (Improve the mesh)\n\n"); str_cat(o, passTable); str_cat(o, "\n"); }
}

static void put(char *d, size_t cap, const char *s) { snprintf(d, cap, "%s", s ? s : ""); }

static void check_change(MaChange *c, const MeshCfg *m, int *zonesFree)
{
    c->ok = false;
    if (c->kind == MA_OVERRIDE) {
        if (strcmp(c->file, "system/snappyHexMeshDict") && strcmp(c->file, "system/meshQualityDict")) {
            snprintf(c->err, sizeof c->err, "Only system/snappyHexMeshDict and system/meshQualityDict"); return;
        }
        if (!c->path[0] || strstr(c->path, "..") || strchr(c->path, ' ')) { snprintf(c->err, sizeof c->err, "Not a keyword path"); return; }
        if (!strncmp(c->path, "geometry", 8)) { snprintf(c->err, sizeof c->err, "The geometry is Q-Continuum's"); return; }
        const MeshOpt *op = mo_find(c->file, c->path);
        char err[160];
        if (!mo_check(op, c->value, err, sizeof err)) { snprintf(c->err, sizeof c->err, "%s", err); return; }
        if (!op && !strncmp(c->value, "#", 1)) { snprintf(c->err, sizeof c->err, "No directives"); return; }
    } else if (c->kind == MA_SETTING) {
        const MaSetting *s = setting(c->path);
        if (!s) { snprintf(c->err, sizeof c->err, "Not a setting Claude may change"); return; }
        char *e; double v = strtod(c->value, &e);
        if (e == c->value || *e) { snprintf(c->err, sizeof c->err, "Not a number"); return; }
        if (v < s->lo || v > s->hi) { snprintf(c->err, sizeof c->err, "Out of range (%g to %g)", s->lo, s->hi); return; }
        if ((s->type == T_I || s->type == T_B || s->type == T_EVEN) && v != floor(v)) { snprintf(c->err, sizeof c->err, "A whole number"); return; }
    } else {
        if (!(c->r > 0) || !(c->sizePct > 0) || c->sizePct > 100 || !isfinite(c->c[0] + c->c[1] + c->c[2])) {
            snprintf(c->err, sizeof c->err, "A zone needs a centre, a radius and a size of 100 %% or less"); return;
        }
        if (m->base > 0 && c->r > 200 * m->base) { snprintf(c->err, sizeof c->err, "Too big a zone (over 200 background cells across)"); return; }
        if (c->sizePct < 100.0 / 64) { snprintf(c->err, sizeof c->err, "Finer than 6 levels under the base"); return; }
        if (*zonesFree <= 0) { snprintf(c->err, sizeof c->err, "No free refinement zone (%d in use)", STL_MAX_ZONES); return; }
        (*zonesFree)--;
    }
    c->ok = true;
}

bool ma_parse(const char *json, const MeshCfg *m, MaReply *r)
{
    memset(r, 0, sizeof *r);
    r->cost = -1;
    char err[120];
    QJ *j = json ? qj_parse(json, err, sizeof err) : NULL;
    if (!j) { snprintf(r->err, sizeof r->err, "Claude's answer could not be read%s%s", json ? ": " : "", json ? err : ""); return false; }
    const QJ *a = qj_get(j, "structured_output");
    if (qj_get(j, "cost") || qj_get(j, "total_cost_usd")) r->cost = qj_num(qj_get(j, "total_cost_usd"), -1);
    if (!a && qj_get(j, "summary")) a = j;                 /* the answer object itself */
    if (!a) {
        const char *res = qj_str(qj_get(j, "result"), NULL);
        snprintf(r->err, sizeof r->err, "%s%.240s", qj_true(qj_get(j, "is_error")) ? "Claude stopped: " : "No structured answer: ", res ? res : "(nothing)");
        qj_free(j);
        return false;
    }
    put(r->summary, sizeof r->summary, qj_str(qj_get(a, "summary"), ""));
    r->layersOnly = qj_true(qj_get(a, "layersOnly"));
    int zonesFree = STL_MAX_ZONES - m->nZones;
    const QJ *cs = qj_get(a, "changes");
    for (int i = 0; i < qj_len(cs) && r->n < MA_MAX; i++) {
        const QJ *e = qj_at(cs, i);
        MaChange *c = &r->ch[r->n];
        memset(c, 0, sizeof *c);
        const char *k = qj_str(qj_get(e, "kind"), "");
        c->kind = !strcmp(k, "override") ? MA_OVERRIDE : !strcmp(k, "setting") ? MA_SETTING : !strcmp(k, "zone") ? MA_ZONE : -1;
        put(c->file, sizeof c->file, qj_str(qj_get(e, "file"), ""));
        put(c->path, sizeof c->path, qj_str(qj_get(e, "path"), ""));
        const QJ *v = qj_get(e, "value");
        if (v && v->type == QJ_NUM) snprintf(c->value, sizeof c->value, "%.10g", v->num);
        else put(c->value, sizeof c->value, qj_str(v, ""));
        put(c->why, sizeof c->why, qj_str(qj_get(e, "why"), ""));
        const QJ *ce = qj_get(e, "centre");
        for (int d = 0; d < 3; d++) c->c[d] = qj_num(qj_at(ce, d), NAN);
        c->r = qj_num(qj_get(e, "radius"), 0);
        c->sizePct = qj_num(qj_get(e, "sizePct"), 0);
        if (c->kind < 0) { snprintf(c->err, sizeof c->err, "Unknown kind '%.40s'", k); c->kind = MA_OVERRIDE; }
        else check_change(c, m, &zonesFree);
        if (c->ok) r->nOk++;
        r->n++;
    }
    /* layers only only when every change can't touch the snapped mesh */
    for (int i = 0; i < r->n && r->layersOnly; i++) {
        const MaChange *c = &r->ch[i];
        if (!c->ok) continue;
        if (c->kind == MA_ZONE) r->layersOnly = false;
        else if (c->kind == MA_SETTING && strncmp(c->path, "prism_", 6) && strcmp(c->path, "max_non_ortho") && strcmp(c->path, "max_skewness")) r->layersOnly = false;
        else if (c->kind == MA_SETTING && !strcmp(c->path, "prism_even_surface")) r->layersOnly = false;
        else if (c->kind == MA_OVERRIDE && !strcmp(c->file, "system/snappyHexMeshDict") && strncmp(c->path, "addLayersControls/", 18) &&
                 strncmp(c->path, "meshQualityControls/", 20)) r->layersOnly = false;
    }
    qj_free(j);
    return true;
}

int ma_apply(const MaReply *r, MeshCfg *m, MeshOverrides *ov, char *what, int cap)
{
    int n = 0, k = snprintf(what, (size_t)cap, "Claude's changes:");
    for (int i = 0; i < r->n; i++) {
        const MaChange *c = &r->ch[i];
        if (!c->ok) continue;
        char one[200];
        if (c->kind == MA_OVERRIDE) {
            mo_set(ov, c->file, c->path, c->value);
            snprintf(one, sizeof one, " %s %s", c->path, c->value);
        } else if (c->kind == MA_SETTING) {
            const MaSetting *s = setting(c->path);
            double v = strtod(c->value, NULL);
            char *f = (char *)m + s->off;
            if (s->type == T_D) *(double *)f = v; else if (s->type == T_B) *(bool *)f = v != 0; else *(int *)f = (int)v;
            snprintf(one, sizeof one, " %s %s", c->path, c->value);
        } else {
            if (m->nZones >= STL_MAX_ZONES) continue;
            MeshZone *z = &m->zone[m->nZones++];
            memset(z, 0, sizeof *z);
            z->kind = ZONE_SPHERE; z->improve = true;
            memcpy(z->a, c->c, sizeof z->a); z->r = c->r; z->sizePct = c->sizePct;
            snprintf(one, sizeof one, " a zone r %.3g m at %.3g %% of the base", c->r, c->sizePct);
        }
        if (k < cap) k += snprintf(what + k, (size_t)(cap - k), "%s%s", n ? ";" : "", one);
        n++;
    }
    if (!n) snprintf(what, (size_t)cap, "Claude's changes: none");
    return n;
}
