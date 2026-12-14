/* meshagent.h -- Ask Claude about this mesh (user request, 2026-12-14: "also make an option to send the mesh to a claude
 * agent"; docs/MESH_SETUP_PLAN.md M8). QC writes a brief (what the mesh is, what checkMesh and snappy said, the passes so far,
 * which files to read), runs the Claude Code CLI on it in the case (`claude -p`, read-only tools: Read, Grep, Glob; no saved
 * session; answer to a JSON schema), and reads the answer: a summary and changes of three kinds, each checked here before
 * the user sees it and can try it as an Improve pass. Plain C, no drawing: page_meshimprove.c runs it, test_meshimprove
 * checks the reading. */
#ifndef MESHAGENT_H
#define MESHAGENT_H

#include <stdbool.h>
#include "pl_util.h"
#include "stlmesh.h"
#include "meshopts.h"

#define MA_DIR "mesher/improve/claude"
#define MA_MAX 12

enum { MA_OVERRIDE = 0,     /* an Advanced panel value: system/snappyHexMeshDict or system/meshQualityDict, a keyword path */
       MA_SETTING,          /* an STL mesher setting (mesher.ini key, from MA_SETTINGS)                                    */
       MA_ZONE };           /* a sphere refinement zone (centre, radius, cell size as % of the base)                        */

typedef struct {
    int    kind;
    char   file[64], path[256], value[128];   /* MA_OVERRIDE: file, path, value; MA_SETTING: path = the key, value */
    double c[3], r, sizePct;                  /* MA_ZONE */
    char   why[400];
    bool   ok;                                /* passed the checks: it will be applied */
    char   err[200];                          /* else why not */
} MaChange;

typedef struct {
    char     summary[3000];
    MaChange ch[MA_MAX];
    int      n, nOk;
    bool     layersOnly;    /* Claude says the snapped mesh still fits (only addLayersControls / layer settings change)  */
    double   cost;          /* total_cost_usd, when the CLI said (-1 not)                                                */
    char     err[300];      /* the answer could not be read                                                              */
} MaReply;

/* the answer's JSON schema (for --json-schema) */
const char *ma_schema(void);
/* the instructions to Claude (the -p prompt): read the brief, then the files it names */
const char *ma_prompt(void);
/* the brief: the surface and its cells, the settings, the passes so far (passTable: one line each, may be NULL), and the
   files to read */
void ma_brief(Str *out, const MeshCfg *m, double wallCell, const char *passTable);
/* the CLI's --output-format json text (or the answer object itself): r filled, each change checked against m's limits.
   false: nothing usable (r->err says why) */
bool ma_parse(const char *json, const MeshCfg *m, MaReply *r);
/* the checked changes onto m and ov; what: one line for the pass table. Returns how many applied */
int  ma_apply(const MaReply *r, MeshCfg *m, MeshOverrides *ov, char *what, int cap);

#endif
