# Mesh setup plan (2026-12-14)

The user, after iterative meshing landed (6d2bdbd): "improve the mesh refinement / allow me to do it again and again",
then "keep going with improving q-continuum, especially the mesh setup, Im going to be gone for a while", "make sure
to plan out your changes first then implement them" and "also make an option to send the mesh to a claude agent".

Rules for this plan:
- This plan first, then the steps in order. Each step: build with -Werror, fast ctest, the journeys it touches, the
  visual matrix with 1440x900 and 1920x1080@1.5 for UI, then a local commit on `engine-sims`. **Not pushed** (the user
  OKs pushes), and the progress log below kept current.
- The user's case (`~/OpenFOAM/elliott-v2606/run/case`) is only read; experiments run on copies in the scratchpad.

## What the measurements say (the user's intake, 0.625 mm wall cells, 16 processes)

The mesh iterative meshing kept (one layer from 362 µm, 2.00 M cells) failed checkMesh on 5 skewed faces only. The layer
stage alone on the kept snapped mesh, then `checkMesh -parallel`:

| Layer stage | Illegal faces | Worst non-orthogonality | Worst skewness | checkMesh | Layers grown |
|---|---|---|---|---|---|
| none (the snapped mesh) | | 56.4° | 3.62 | OK | |
| as written | 0 | 64.7° | 8.96 (5 faces) | 1 failed | 0.998 to 1 |
| `maxBoundarySkewness 4` | 0 | 64.7° | 3.69 | **OK** | 0.998 to 1 |
| `maxBoundarySkewness 4`, `maxInternalSkewness 2` | 0 | 64.7° | 3.69 | OK | the same |
| `maxNonOrtho 55` | 2 | **56.4°** | 8.96 | 1 failed | 0.997 to 1 |

The skewed faces are boundary faces the layer stage makes: snappy allows boundary faces skewness up to 20
(`maxBoundarySkewness` = 5 x `maxInternalSkewness`, OpenFOAM's default), and checkMesh flags anything over 4. Holding
snappy to checkMesh's limit costs nothing here. A tighter `maxNonOrtho` brings the worst face back to the snapped mesh's.
Both are layers-only passes (25 to 33 s): `meshQualityControls` isn't part of what the kept snapped mesh must match.

## Steps

**M1. Hold snappy to checkMesh's limits** (iterative meshing's first change when the snap stage was clean and nothing is
inside out). Skewness flagged: `meshQualityControls` `maxBoundarySkewness` and `maxInternalSkewness` 4. Non-orthogonality
flagged (over 70°) or, on a passing mesh, as a quality step: `maxNonOrtho` 5° lower each time, down to 45°. Written as
Advanced overrides in `system/snappyHexMeshDict` so they show and can be undone. Layers-only.

**M2. Again and again.** Improve the mesh is always there for a snappy 3-D mesh, labelled "Improve it again" after a
round. A round on a passing mesh aims at quality. Passing meshes are compared on:
1. losing layers: coverage down by more than 5 % of the layers asked for;
2. the worst non-orthogonality, at least 1° apart;
3. the worst skewness, at least 0.2 apart;
4. coverage.

Rounds go on from the last one: the pass table keeps growing (40 passes, the rounds marked), and the best is always the
mesh left on disk. Each change goes further every time it helps (non-orthogonality 60, 55, 50 ...). A change that didn't
help is not tried again from the same best. That record is saved in `mesher/improve/state` with the mesh's signature, so
it survives a restart and is dropped when the user Generates something else.

**M3. Refine where checkMesh flags faces.** checkMesh writes the faces it flags as face sets
(`constant/polyMesh/sets/skewFaces`, `nonOrthoFaces`, ...). Their centres come from `foamToVTK -faceSet` (or another
v2606 tool, whichever works headless), grouped into clusters. Each cluster gets a sphere refinement zone one level finer
than the cells there, and the whole mesh is meshed again. Done again, the zone goes one level finer, at most 2 levels. The
zones are marked as Improve's, so the user sees them and can remove them, and there are at most 8 zones in all. Measured
on the intake before it goes in the ladder.

**M4. Smoother refinement transitions.** `nCellsBetweenLevels` 3 to 5 to 7 (whole mesh), against non-orthogonality and
skewness at level changes on passing meshes. Measured on the intake: cells, time, quality.

**M8 (done after M2, before M5). Ask Claude about this mesh.** The Claude Code CLI is on this machine
(`~/.local/bin/claude`, 2.1.346: `-p`, `--output-format json`, `--json-schema`, `--allowedTools`). Improve's panel gets
**Ask Claude**, shown when `claude` is on PATH (`QC_CLAUDE` overrides, for tests):
- **The brief:** QC writes `mesher/improve/claude/brief.md` with the settings (mesher.ini, advanced.ini), checkMesh's
  result, snappy's final checks and layer table, the pass table so far, and the surface's size and wall cell.
- **The job:** `claude -p` runs in the case with read-only tools (Read, Grep, Glob: it can read the logs and
  dictionaries, it can't change or run anything), no saved session, and answers to a JSON schema:
  - a summary;
  - changes: Advanced overrides (file, keyword path, value) and STL mesher settings (a fixed list of mesher.ini keys), each
    with why;
  - whether the kept snapped mesh still fits.
- **The answer:** QC checks every change (known files and keys only, values fit for the keyword: `mo_check`) and shows
  the summary and the changes. **Try it as a pass** runs them as an improve pass, compared and kept or put back like any
  other. Nothing is applied without that click.
- **Tests:** the reply parser in `test_meshimprove`; a journey with a stand-in `claude` script; one real run on the intake
  copy.

**M5. Defaults from the data.** A whole Generate of the intake with the layer stage's `maxBoundarySkewness` 4, and one
with it in the snap stage too. If the snap stage's fit to the surface holds, so the first Generate passes checkMesh:
- write it so by default, in the layer stage only if the snap stage suffers;
- keep the user's own override above it.

**M6. Mesh setup review.** Walk Mesh > STL mesher's steps (surface, tunnel, boundaries, settings, generate, quality) in
the app on a copy of the intake and on a fresh STL, at 1440x900 and 1920x1080@1.5, with the eyes of someone meshing an
intake for the first time. Fix what is small and clear; list the rest here for the user.

**M7. Docs and wrap-up:**
- `docs/CALCULATORS.md` (iterative meshing section);
- memory;
- install to `~/.local/bin`;
- report.

## Progress log

- 2026-12-14: plan written; round-3 measurements above (`lx/run_v2.sh` in the scratchpad).
- 2026-12-14: M1 (quality-limit steps), M2 (rounds, the record, every change from the best), M3 (refinement at flagged
  faces), M4 (smoother transitions: volume growth 1.1, 1.07) and M8 (Ask Claude) implemented. On a copy of the user's
  intake: round 1 Mesh OK in one 40 s pass (skewness held), rounds 2 and 3 took the worst non-orthogonality from 64.6°
  to 55.0° with the layers kept (table in docs/CALCULATORS.md). Fixed on the way:
  - a put-back left `mesher/written` (the record of what Generate wrote) behind, so the next Generate took the put-back
    dictionaries for hand edits ("Kept 1 hand edit ... maxNonOrtho"): it is now kept and put back with the best;
  - the closing words are now saved with the record.
- 2026-12-14: the "strict" rule (snappy's illegal faces not counted on passes with tightened limits) was wrong: on the
  mini intake it called a pass clean that was the same mesh as the failing Generate. Replaced by counting snappy's
  defects only (its non-orthogonality and skewness counts follow its own limits; checkMesh's numbers judge those) and
  clean = checkMesh OK, no defects, nothing over 70°. Committed ee1d1e9 (M1-M4, M8).
- 2026-12-14: Ask Claude for real on the intake copy (24 s, $0.44, 10 turns): it read the brief, the logs and the record;
  its one Bash call was denied (read-only holds). It advised no changes: Mesh OK, 55.0°, the layer grown on 99.8 % of the
  walls, and the 50° limit already tried twice for almost nothing.
- 2026-12-14 M5: the layer stage now holds boundary faces to skewness 4 by default (`snappyHexMeshDict.qc-layers`; not
  over the user's own value, not the snap stage, whose fit to the surface it could cost). A plain Generate of the user's
  intake (16 processes, Improve off): before, 5 skewed faces (8.96) and 1 failed check; now **Mesh OK**, skewness 3.69,
  the same layers (99.3 to 100 % per wall) and cells (2.00 M), 116 s either way. (`foamDictionary -add` won't replace
  a key an earlier call expanded from `#include`: `-set`, else `-add`.)
- 2026-12-14 M6, the setup review (every STL mesher step on the mini intake at 1440x900, the new parts at 1920x1080@1.5
  too). Fixed:
  1. the layers switch read "Prism layer mesher": now "Prism layers on the walls";
  2. Mesh settings warn when the layer stack is thicker than its wall cells, with the measured numbers, and **Hold it to
     one wall cell** (the first layer kept, `mi_hold_stack`). Mini intake, 10 layers at 300 %: 5 layers, 98.6 %;
     Generate then Mesh OK at 47.8°, where the thick stack gave 72.4°;
  3. the Quality tab says how many of the layers asked for grew (log.snappyLayers) and has Improve the mesh / Improve the
     quality.

  Journey `t_mesh_stack_hold`. Seen and left for the user to decide:
  - after the STL loads, the page's step bar says "Set the boundaries" while the mesher's own next step is Flow (two step
    lists);
  - the slice view's patch legend is cut at one line (the mini intake's outlets don't show);
  - Ask Claude's "no changes" answer leaves only Dismiss: a "Run the case" next to it may be clearer.
