# Calculators, pre-flight checks and the quality explainer

Mesh overhaul plan steps 2, 3 and 4 (gaps L2, L4, L5, L7, L9, L10, L11). Each calculator has a hand-worked example below
(Given / Find / Solution); `tests/test_calc.c` checks `src/calc.c` against these numbers, worked a second time in a
separate script. Open the dialog with **Calculators** in the palette (Ctrl+K, "calc"), from the STL mesher's prism layers
(**First layer from y+**), from Physics > Setup's walls (**Work it through**) or from Mesh > Generate (**Calculators**). It
fills itself in from the open case each time it opens: the fluid, the inflow speed, the part's size or the inlet's
diameter, the y+ the turbulence model wants, the mesher's surface cells, the cell count, the time step.

Code: `src/calc.c` (the numbers, no drawing), `src/page_calc.c` (the dialog), `src/quality.c` (checkMesh's measures and
its log), `src/page_meshquality.c` (Mesh > Quality), the sweep's `mesh_shape()` in `src/sweep.c` (pre-flight).

## 1. Wall spacing from y+

**Given.** Air at 20 °C (ρ = 1.204 kg/m³, μ = 1.825 × 10⁻⁵ Pa s) flowing at U = 10 m/s along a plate L = 1 m long. Target
y+ = 1 (the wall resolved, as k-omega SST wants for separation or heat transfer). Prism layers growing by r = 1.2.

**Find.** The first cell height, and how many layers cover the boundary layer.

**Solution.**

| Step | Working | Result |
|---|---|---|
| Kinematic viscosity | ν = μ / ρ = 1.825 × 10⁻⁵ / 1.204 | 1.516 × 10⁻⁵ m²/s |
| Reynolds number | Re = U L / ν = 10 × 1 / 1.516 × 10⁻⁵ | 6.597 × 10⁵ (turbulent) |
| Skin friction (White, turbulent plate, at x = L) | Cf = 0.026 Re^(-1/7) | 3.834 × 10⁻³ |
| Wall shear stress | τw = ½ ρ U² Cf = 0.5 × 1.204 × 100 × 3.834 × 10⁻³ | 0.2308 Pa |
| Friction velocity | u_τ = √(τw / ρ) = √(0.2308 / 1.204) | 0.4378 m/s |
| Distance of the first cell centre | y = y+ ν / u_τ = 1 × 1.516 × 10⁻⁵ / 0.4378 | 34.62 µm |
| First cell height (centre half way up) | h₁ = 2 y | **69.24 µm** |
| Boundary layer thickness | δ = 0.37 L Re^(-1/5) | 25.37 mm |
| Layers to cover it | N = ⌈ln(1 + δ (r − 1) / h₁) / ln r⌉ = ⌈ln(1 + 0.02537 × 0.2 / 6.924 × 10⁻⁵) / ln 1.2⌉ | **24** (27.18 mm in all) |

The same correlation is behind Physics > Setup's y+ helper (`sim_wall_spacing`); the test checks both give the same numbers.
To blend into 2 mm surface cells, the layers stop once the outer one reaches 0.3 of the cell (the STL mesher's
LAYER_OUTER_MIN): 69.24 µm × 1.2¹² = 0.617 mm, so 13 layers.

**A cryogen in a pipe.** Liquid nitrogen at its boiling point (NIST: ρ = 806.08 kg/m³, μ = 1.6067 × 10⁻⁴ Pa s) at 2 m/s in a
smooth 25 mm pipe, y+ = 1: Re = 2 × 0.025 / 1.993 × 10⁻⁷ = 2.508 × 10⁵; Haaland, 1/√f = −1.8 log₁₀(6.9 / Re), f = 0.01484
(within 2 % of Colebrook); τw = f ρ U² / 8 = 5.981 Pa; u_τ = 0.08614 m/s; y = 2.314 µm; **h₁ = 4.628 µm**. Liquid nitrogen
has about a fifth of water's kinematic viscosity (1.99 × 10⁻⁷ against 1.00 × 10⁻⁶ m²/s): the first cell is several times
thinner than for water at the same speed.

### y+ from the part's openings (2026-12-14)

Physics > Setup's y+ helper and the Calculators dialog (filled from the case) now work from the case itself
(`wallyplus.c`, `sim_wall_design`), not a flat plate as long as the part:

- **Internal flow.** Each inlet's speed (its own, or its flow rate over its STL area) through its hydraulic diameter
  D_h = 4 A / P, from the STL region's area and edge length (`stl_region_perimeters`: the edges whose other triangle is in
  another region). The outlets carry the inlets' volume flow at one speed, Q / their area. Each opening is a smooth pipe:
  Fanning C_f = 16 / Re laminar, Haaland turbulent (f / 4). The fluid's ρ and ν are the setup's, at the operating
  pressure and starting temperature for a gas.
- **Which opening sets the first cell.** Resolved walls: the most-sheared (largest u_τ), so y+ stays at or under the target
  everywhere. Wall functions: the most-sheared at the target, raised if needed so the least-sheared stays at 30.
- **External flow.** The plate above, as before.
- **A run's own y+ beats both.** When the last run on this very mesh wrote the walls' y+, the helper scales the mesh's
  first cell by target / measured (resolved: the mean to the target and the greatest to 5 × the target at most; wall
  functions: the mean to the target, kept under 300 at the greatest when it can) and Send uses that.

**Given.** A 50 mm round inlet at 20 m/s and four 40 mm round outlets, air (ν 1.5 × 10⁻⁵ m²/s), resolved walls, y+ 1.
**Solution.** Inlet: Re = 66 667, Haaland 1/√f = −1.8 log₁₀(6.9 / Re) = 7.173, f = 0.019435, C_f = 0.004859,
u_τ = 20 √(C_f / 2) = 0.9858 m/s, **h₁ = 2 ν / u_τ = 30.43 µm**. Outlets: Q = 20 × 1.9635 × 10⁻³ = 0.03927 m³/s over
5.0265 × 10⁻³ m² = 7.8125 m/s, Re 20 833, C_f 0.006372, u_τ 0.44098: y+ there 0.447. The inlet governs.
One 20 mm outlet instead (a nozzle) takes 125 m/s and governs; wall functions (y+ 50) on the first layout are raised so the
outlets keep 30: the inlet then gets 67. (`test_wallyplus`, all of these.)

### The mid-run y+ fix (2026-12-14)

While a run writes its walls' y+ and the mean has settled (20 writes, within 20 % of 10 writes before) off target on an
STL mesh made from the current settings, a band over the run chart offers the fix (`page_yfix.c`):

- **Wall functions with a y+ that suits resolved walls** (2 or less on average, 5 at most; k-omega SST's automatic walls on
  a mesh with layers often are): *Stop, resolve and rerun* sets Walls: Resolved and starts over on the same mesh.
- **Otherwise** *Stop, remesh and rerun*: the first cell from the measured y+ (above), the STL mesher's layers for it, the
  run stopped, its results to the case's trash, the mesh generated, the case files written for it and the run started over.
  Each stage waits for the job before it to end.

**What snappyHexMesh will grow.** Measured on the test box (10 mm surface cells, the layers added on their own to the
snapped mesh), the first layer as a share of the surface cell under it:

| Layers | Growth | First / cell | Stack (cells) | Grown |
|---|---|---|---|---|
| 8 | 1.2 | 0.084 | 1.5 | all |
| 10 | 1.3 | 0.024 | 1.2 | all |
| 11 | 1.3 | 0.022 | 1.23 | all |
| 12 | 1.3 | 0.017 | 1.24 | 4.5 to 8.6 of 12 |
| 14 | 1.3 | 0.010 | 1.27 | 0.1 to 1.7 |
| 20 | 1.2 | 0.011 | 2.0 | 0.1 to 3.6 |
| 22 | 1.2 | 0.011 | 3.0 | 0.1 to 3.6 |

The flat first cells fail snappy's quality checks. So the layers (`plan_wall_layers`, for the fix and for every Send to the
STL mesher) keep the first layer at **0.025 of its surface cell or more**, refining the walls' surface cells a level (half the
size, the target and minimum size halved) at a time, up to three, until it is; the outer layer at 0.3 of the cell or more
and the stack at 1.5 cells or less, growing by 1.2, 1.25 or 1.3. The old rule (as many layers as reach half the cell at 1.2)
asked the box for 22 layers 3 cells thick from 109 µm: they collapsed and the walls' y+ went from 19 to 90. With the new
one (two levels finer, 2.5 mm cells, 10 layers growing by 1.25) it went from 17 to 20 down to 3 to 3.9, about 0.7 where the
layers grew; the box's sharp corners keep a few cells without, and a second fix takes it nearer 1. (Journey `t_yfix`.)

**The fix's first remesh of the user's intake failed checkMesh** (5 failed checks, 40 cells inside out; simpleFoam then
stopped on a floating point exception). The layer plan had sized the layers for the settings as they stood, where the
walls' surface cells were 2.5 mm, but Generate works out "even surface cells under the layers" from the layers (automatic:
`mesher_resolve_even`) and refined those walls to 0.625 mm: 4 layers planned at 0.99 of a cell came out 3.1 cells thick
(the writer holds the outer layer to one cell), and the layer stage left 1213 illegal faces. The plan now works the cell
out as Generate writes it, for each layer count it tries (`as_written`), and keeps a single layer under one cell (the
writer's limit). The layer stage alone on the intake's kept snapped mesh (16 processes, 0.625 mm wall cells):

| Layers | Stack (wall cells) | Illegal faces | Grown |
|---|---|---|---|
| 4 at 1.2 (the fix's) | 3.1 | 1213 | 3.6 to 3.8 of 4 |
| the same, no relaxed iterations, 50 iterations | 3.1 | 921 | |
| the same, featureAngle 60 | 3.1 | 1270 | |
| the same, maxThicknessToMedialRatio 0.15, minMedialAxisAngle 130 | 3.1 | 1399 | |
| the same, normals and thickness smoothed more (3, 6, 20) | 3.1 | 566 | |
| 4 at 1.2 | 1.25 | 11 | 3.9 to 4.0 |
| 4 at 1.2 | 1.0 | 1 | |
| 4 at 1.2 | 0.8 | **0** | 3.8 to 3.9 |
| 1 (what the plan writes now) | 0.74 | **0** | 1 of 1 |
| 1 (iterative meshing's first change) | 0.58 | **0** | 1 of 1 |

The stack's thickness against its cells is what breaks the layers; snappy's own layer controls hardly help.

### Iterative meshing (2026-12-14)

The user: "Allow for iterative meshing as well, trying to get the quality better and better". Mesh > Generate has
**Keep improving the mesh after Generate** (off by itself since 2026-12-16; `keep_improving`, `improve_passes` in mesher.ini, not part
of the mesh's signature) and, while the mesh on disk fails, **Improve the mesh**. Each pass changes one thing, chosen from
where the last one went wrong (`meshimprove.c`), and the passes are listed with what each changed and what came out:

- **The layer stage left the faces** (snappy's check after snapping clean): the layer stage again on the kept snapped mesh
  (seconds to a minute), the walls' surface cells pinned as they were so it still fits: the stack held to one wall cell
  keeping the first layer (fewer layers, growing faster if the outer one would be under 0.3 of the cell), then 0.75 of a
  cell, then one layer 0.5 to 0.75 of the cell (on the intake one layer 0.58 or 0.74 of the cell grew clean and 0.3 left
  40 illegal faces: a single layer thin against its cell fails too), then no layers.
- **The snap stage did, or there are no layers**: the whole mesh again with more snapping (`snapControls` nSolveIter 100,
  nRelaxIter 8, nFeatureSnapIter 15, as Advanced panel values), then the minimum surface cells half the size.

A pass is **severe** when cells are inside out (negative volumes, wrong-way face pyramids), cells are open or a face is 89°
or more non-orthogonal: it can't be run as it is. Anything else checkMesh flags (a few skewed faces) is worth improving
but not worth losing the layers over, so "no layers" is only tried against a severe pass. Passes are compared on severe,
then cells inside out, checkMesh's failed checks, snappy's illegal faces, the layers grown and the worst
non-orthogonality.

**On the user's intake** (a copy, 2026-12-14; the y+ fix's mesh: 5 failed checks, 321 faces and cells inside out, 1207
illegal faces): Improve the mesh ran one pass, 34 s on 16 processes: one layer from the same 362 µm first layer, 0.58 of
the 0.625 mm wall cell; snappy's checks clean, the layer grown everywhere, 2.00 M cells, and checkMesh flagging only 5
skewed faces (8.96 against its 4), nothing inside out. The first version of the loop had measured the stack against the
settings before the automatic even cells were worked out (the same slip as the y+ plan's) and ended by dropping the
layers for a "Mesh OK". The best so far is copied to `mesher/improve/best` before the next pass meshes over it and put
back (mesh, settings, dictionaries, logs) when the loop ends on a worse one. It stops at the first pass with checkMesh
passing and no illegal faces, when the passes run out, or when nothing is left to change. The y+ fix waits for it and
never starts its rerun on a severe mesh. (`test_meshimprove` reads the intake's logs; journey
`t_mesh_improve`: a small intake, `tests/tools/gen_mini_intake.py`, with 10 layers 3 cells thick and snappy's
medial-axis guards off left illegal faces; one pass, 5 layers in one cell from the same first layer, passes.)

### Iterative meshing again and again, refinement, Ask Claude (2026-12-14, docs/MESH_SETUP_PLAN.md)

The user: "improve the mesh refinement / allow me to do it again and again", then "also make an option to send the mesh
to a claude agent". What changed in the loop above:

- **Rounds.** Improve the mesh is there for any snappy 3-D mesh: **Improve the mesh** while checkMesh fails, **Improve
  the quality** / **Improve it again** once it passes. Each press is a round of up to the passes allowed; rounds go on
  from the last one. The pass table keeps growing (40 passes; the last 12 shown, the rounds marked). The record is
  `mesher/improve/state`, saved with the mesh's signature, so it is back after a restart and dropped when Generate makes
  another mesh.
- **Every change starts from the best pass's settings.** Before this, a pass that came out worse left its settings for
  the next. A change that didn't beat the best isn't tried again from it (**Forget what was tried** clears that). The
  limits go further each time they help (non-orthogonality 60, 55, 50 ... to 45).
- **A passing mesh's round aims at quality.** It is compared on, in order:
  1. layers lost (coverage down by more than 5 % of those asked for);
  2. the worst non-orthogonality, 1° apart;
  3. the worst skewness, 0.2 apart;
  4. coverage.
- **snappy held to checkMesh's limits** (meshQualityDict overrides):
  - `maxBoundarySkewness` 4 where checkMesh flags skewness. OpenFOAM's default lets boundary faces reach 20, and checkMesh
    flags over 4.
  - `maxNonOrtho` lower, first in the layer stage only, then the whole mesh.

- **What counts as illegal: snappy's defects only.** snappy's "illegal faces" mostly count faces over its own
  non-orthogonality and skewness limits, which Improve tightens: on the intake's broken mesh 1055 of the 1207. The real
  defects were 152: pyramid volume 42, tet quality 104, concavity 1, interpolation weights 3, volume ratio 1, twist 1. QC
  counts only those (`mi_defects`, from the last "Checking faces in error" block). Non-orthogonality and skewness are
  judged by checkMesh's numbers, alike for every pass.

  A mesh is **clean** when checkMesh passes, snappy left no defects and no face is over 70° non-orthogonal (checkMesh's
  severe faces). The mini intake of `t_mesh_improve` had only faces over 70° (72.4°): its loop goes:
  1. maxNonOrtho 60: no change;
  2. the stack held to one cell: 52.8°, clean.
- **Refined where checkMesh flags faces.** After checkMesh, Generate converts its face sets to text
  (`foamToVTK -faceSet ... -legacy -ascii`, about half a second, into `mesher/improve/flagged`). The faces are grouped
  (closer than 4 wall cells). Each group gets a sphere zone with cells half the wall cell, at least 3 cells across, tagged
  `improve` in mesher.ini. Again: a level finer, at most 2. Used when snapping is at fault or a few faces fail.
- **Smoother refinement transitions:** volume growth 1.2, then 1.1, then 1.07 (`nCellsBetweenLevels` 3, 5, 7), the whole mesh.
- **Ask Claude.** Runs the Claude Code CLI (`claude -p`, the user's own login) in the case:
  - it reads `mesher/improve/claude/brief.md`, then the logs and dictionaries it names;
  - read-only tools (Read, Grep, Glob), `--permission-mode dontAsk`, no saved session, none of a Claude Code session's
    variables passed on;
  - it answers to a JSON schema, with a summary and up to 8 changes.

  Each change is checked before it is shown (`meshagent.c`):
  - Overrides only in snappyHexMeshDict and meshQualityDict, with values fit for the keyword (no `;`, no directives,
    not `geometry`).
  - Settings from a fixed list of 14 mesher.ini keys, each with a range.
  - Sphere zones, in the free slots.

  **Try it as a pass** runs the checked changes as one Improve pass, kept only if better. One test call cost $0.20, as the
  CLI reported. `QC_CLAUDE` points at another binary (journey `t_mesh_agent` uses `tests/tools/fake_claude.sh`, which
  also checks it is called read-only).

**The layer stage's boundary skewness by default (M5).** Generate's layer stage holds boundary faces to skewness 4
(OpenFOAM lets them reach 20; checkMesh flags over 4), unless the user set it. A plain Generate of the user's intake:
before, 1 failed check (5 skewed faces, 8.96); now Mesh OK, 3.69, the same layers and cells.

**On the user's intake** (a copy), improve_passes 3, 2026-12-14:

| Round | Pass | Change | Result |
|---|---|---|---|
| | 1 | the mesh on disk (one layer, after the earlier Improve) | 1 failed check (5 skewed faces, 8.96), 64.6° |
| 1 | 2 | maxBoundarySkewness 4, layer stage only (40 s) | **Mesh OK**, 2.00 M cells, 1 of 1 layers, 64.6°, skewness 3.69 |
| 2 | 3 | maxNonOrtho 60, layer stage (40 s) | 60.0° |
| 2 | 4 | maxNonOrtho 55, layer stage (51 s) | **56.4°** (best) |
| 2 | 5 | maxNonOrtho 50, layer stage (46 s) | 56.4° (the snapped mesh's own worst): no better, pass 4 put back |
| 3 (after a restart) | 6 | maxNonOrtho 50, the whole mesh (140 s) | 55.7° (under 1° better: a tie) |
| 3 | 7 | more snapping (184 s) | **55.0°, skewness 3.35** (best) |
| 3 | 8 | maxNonOrtho 50, layer stage (47 s) | 54.8°: a tie, pass 7 put back |

The layers stayed grown (0.997 to 0.999 of 1) throughout.

### The cell estimate learns from the last mesh (2026-12-14)

Generate records the estimate it was made from (`mesher/estimate.txt`: the cells before the layers and in them); the logs
then say what snappyHexMesh made (`Snapped mesh`, `Layer mesh`), and the Generate step shows the estimate scaled by those
ratios for later settings of the same STL, split into the cells before the layers and in them. A part's shape (its
curvature, its narrow gaps, where layers can't grow) is what the general estimate misses, and it stays from one mesh to the
next. (`stlmesh_calib` test.)

**The layers had been collapsing.** On 2 or more mesh processes the layers ran on a mesh put back together and split
again (reconstructParMesh, decomposePar), which drops cellLevel and pointLevel: snappy then took every cell for level 0 and
its relative layer sizes came out 4 or 16 times too thick, so they collapsed (the user's intake: 0.2 to 0.5 of 17 layers,
1.73 M cells against the 8.2 M estimated). The layers now run on the snap stage's own processor meshes; the kept mesh for
Redo the layers only is kept split, with them (`mesher/snapped/processor*`). The same intake: 13 of 17 layers on five of its
six walls and 6.17 M cells. It also fails checkMesh with 29 to 44 cells of zero volume in three spots of the plenum's top
and bottom: so does one snappyHexMesh pass with castellation, snapping and layers together on the same dictionaries, and 50
layer iterations or 3 outer passes don't clear them. These settings (17 layers, 98 % of the base size) are hard on that
geometry; the old "Mesh OK" was a mesh with no layers.

### Fluid properties

| Fluid | State | ρ kg/m³ | μ Pa s | cp J/(kg K) | k W/(m K) | σ N/m | c m/s |
|---|---|---|---|---|---|---|---|
| Air | 20 °C, 1 atm | 1.204 | 1.825e-5 | 1007 | 0.02514 | – | 343.2 |
| Water | 20 °C, 1 atm | 998.0 | 1.002e-3 | 4182 | 0.598 | 0.0728 | 1482 |
| Liquid nitrogen | boiling, 1 atm, 77.36 K | 806.08 | 1.6067e-4 | 2041.5 | 0.14485 | 8.880e-3 | 851.4 |
| Liquid oxygen | boiling, 1 atm, 90.19 K | 1141.16 | 1.9467e-4 | 1699.3 | 0.15085 | 1.3145e-2 | 904.4 |
| Liquid hydrogen (normal) | boiling, 1 atm, 20.37 K | 70.848 | 1.3490e-5 | 9772 | 0.10372 | 1.9117e-3 | 1118.9 |

Air and water: Cengel & Cimbala, *Fluid Mechanics*, tables A-9 and A-15. Cryogens: NIST Chemistry WebBook, saturated
liquid, linear between the two printed rows on either side of 101.325 kPa (fetched 2026-11-21). The liquids' thermal
expansion (5.7e-3, 4.4e-3, 1.6e-2 1/K) is not in NIST's table: approximate, used only for the Rayleigh number.

## 2. Grading

blockMesh's grading is **R = last cell / first cell** over an edge; snappyHexMesh's layer `expansionRatio` is **r**, one
cell to the next. R = r^(N−1).

**Given.** An edge L = 0.1 m with N = 20 cells and simpleGrading R = 10.
**Find.** The first and last cells.
**Solution.** r = 10^(1/19) = 1.1288; Δ₁ = L (r − 1) / (r^N − 1) = 0.1 × 0.1288 / (1.1288²⁰ − 1) = **1.252 mm**;
Δ_N = R Δ₁ = **12.52 mm**. (The 20 cells add up to 0.1 m: the test sums them.)

**Given.** The same edge, the first cell 1 mm and the last 10 mm. **Find.** N and R.
**Solution.** L = (r Δ_N − Δ₁) / (r − 1), so r = (L − Δ₁) / (L − Δ_N) = 0.099 / 0.09 = 1.1;
N = 1 + ln(Δ_N / Δ₁) / ln r = 1 + ln 10 / ln 1.1 = 25.16 → **25**; keeping R = 10: r = 1.1007, Δ₁ = 1.006 mm.

**Given.** 0.05 m from a wall, the first cell 0.1 mm (from y+), growing by 1.2. **Find.** N.
**Solution.** N = ln(1 + L (r − 1) / Δ₁) / ln r = ln(1 + 0.05 × 0.2 / 10⁻⁴) / ln 1.2 = 25.31 → **25**; the first cell kept,
r becomes 1.2025 (found by bisection) so the 25 cells still fill 0.05 m.

## 3. Cells, memory and run time

    memory to mesh  M_mesh  = 180 MB + N × 2.0 kB + 60 MB × (P − 1)     (snappyHexMesh's peak, all P processes)
    memory to solve M_solve = 150 MB × P + N × m_cell                   (m_cell 1.3 kB simpleFoam ... 2.5 kB interFoam)
    time a step     t_step  = N × c × k_solver × nOuter / S(P)
                    c       = 2.25 µs × (N / 10⁶)^0.2,   S(P) = P × e^(log₂ P)

**Given.** 1 million cells, steady (simpleFoam), 1000 iterations, 8 processes, on a machine with 29 GB free.
**Solution.** M_mesh = 180 + 10⁶ × 2.0 / 1024 = 2133 MB = **2.1 GB**; M_solve = 150 × 8 + 10⁶ × 1.3 / 1024 = 2470 MB =
**2.4 GB**; c = 2.25 µs × 1^0.2 = 2.25 µs; S(8) = 8 × 0.64³ = 2.10; t_step = 10⁶ × 2.25 µs / 2.10 = 1.07 s; 1000
iterations: **18 minutes**.

The Generate step shows the same estimate, and holds Generate back behind **Generate anyway** when meshing would need more
than 90 % of the free memory, from its own button and from the step bar's (journey `t_mesh_memstop`, with
`QC_TEST_HOST=250,0` pretending 250 MB are free). Ctrl+M is not the STL mesher: it runs whatever blockMesh /
snappyHexMesh dictionaries are in system/, as before.

### Where the numbers come from

snappyHexMesh on 16 processes (the user's intake, 2026-12-14): castellate and snap to 1.63 M cells peaked at 4.06 GB in
all, the layers to 6.27 M at 11.3 GB; 60 MB a process past the first puts both a little under the formula (4.2 and
13.3 GB). (`test_calc`.)

Measured on this machine (32 threads, 31 GB, WSL2) with OpenFOAM v2606, 2026-11-21:

| Run | Cells | Time an iteration | Peak memory |
|---|---|---|---|
| simpleFoam k-epsilon, 3-D pitzDaily, serial | 391 200 | 0.730 s | 644 MB |
| simpleFoam k-epsilon, 3-D pitzDaily, serial | 4 694 400 | 14.44 s | 6.24 GB |
| snappyHexMesh, motorBike tutorial | 353 578 | 1 min 42 s in all | 869 MB |
| snappyHexMesh, motorBike, background doubled | 1 892 342 | 14 min 44 s in all | 3.86 GB |
| simpleFoam, the 4.69 M case on 8 processes (scotch) | 4 694 400 | 6.97 s | 1.06 GB the largest process |

Per cell and iteration that is 1.87 µs and 3.07 µs: the linear solvers need more sweeps on a bigger mesh, fitted as
(N / 10⁶)^0.2. Eight processes ran 2.07 times as fast as one: this machine runs out of memory bandwidth long before cores,
as desktop CFD usually does, so e = 0.64 per doubling (8 × 0.64³ = 2.1). The solve memory is the Run page's own figure (precheck.c, 1.3 kB a cell for simpleFoam; the 4.7 M run used
1.33). The other solvers' costs relative to simpleFoam (1.25 pimpleFoam a corrector, 1.8 rhoSimpleFoam, 2.2 interFoam,
1.5 buoyantSimpleFoam) are typical ratios, not measured here. The test holds the model to the measurements within 10 %.
A 1.54 M-cell run that overlapped the large snappyHexMesh run was left out.

## 4. Dimensionless numbers

**Given.** Water at 20 °C at U = 2 m/s in a D = 50 mm pipe, heated 10 K above the fluid, a time step of 0.1 ms on 1 mm cells.

| Number | Working | Value | Verdict |
|---|---|---|---|
| Re = ρ U D / μ | 998 × 2 × 0.05 / 1.002 × 10⁻³ | 9.96 × 10⁴ | turbulent (pipe: over 4000) |
| Ma = U / c | 2 / 1482 | 1.35 × 10⁻³ | incompressible (under 0.3) |
| Pr = μ cp / k | 1.002 × 10⁻³ × 4182 / 0.598 | 7.01 | liquid: thermal layer 0.52 × the velocity layer |
| Ra = g β ΔT D³ / (ν α) | 9.81 × 2.07 × 10⁻⁴ × 10 × 0.05³ / (1.004 × 10⁻⁶ × 1.433 × 10⁻⁷) | 1.76 × 10⁷ | laminar convection |
| Ri = (Ra / Pr) / Re² | (1.76 × 10⁷ / 7.01) / (9.96 × 10⁴)² | 2.5 × 10⁻⁴ | forced convection: leave gravity out |
| Fr = U / √(g D) | 2 / √(9.81 × 0.05) | 2.86 | supercritical (free surface only) |
| We = ρ U² D / σ | 998 × 4 × 0.05 / 0.0728 | 2742 | inertia wins (free surface only) |
| Co = U Δt / Δx | 2 × 10⁻⁴ / 10⁻³ | 0.20 | stable |

Thresholds: Re 2300 / 4000 in a pipe, 5 × 10⁵ / 3 × 10⁶ on a plate; Ma 0.3, 0.8, 1.2; Ra 10⁹; Ri 0.1 and 10; Fr 1;
We 1 and 1000; Co 1 and 5.

## 5. Pre-flight checks (step 3)

In the sweep (`sensor_sweep`, the Run page's "Before you run" list and the check before each run):

- **A 2-D or axisymmetric mesh thicker than one cell.** OpenFOAM v2606 runs a 2-D cavity two cells thick without a word
  (checkMesh: "Mesh OK"; icoFoam runs) at twice the cost. A one-cell mesh has exactly two faces a cell on the empty (or
  wedge) patches, so the boundary file and the cell count tell: `2 × cells / faces` is the thickness.
- **A wedge over 5 degrees.** checkMesh prints each wedge patch's angle to the centre plane ("Wedge front with angle 5
  degrees"); the two add up to the wedge.
- **checkMesh's 2-D and wedge errors** ("Number of edges not aligned with or perpendicular to non-empty directions",
  a wedge patch not planar, no opposite wedge, different axes): problems, with what to do.
- **A case on a Windows drive** (/mnt/c ...): a warning, as file I/O through WSL is 5 to 20 times slower.

Test: `ctest -R preflight_shape` (real blockMesh meshes: a cavity 1 and 2 cells thick, wedges of 5 and 10 degrees).

**Layers that didn't happen.** After a SALOME mesh with prism layers on, Mesh > Generate says when the mesh has none and
why: SALOME's own words from log.salome (it grows viscous layers on CAD faces, so on an STL's bare triangles only for an
all-wall body off the ground), or checkMesh counting no prisms. Journey `t_layers_notice`.

## 6. The quality explainer (step 4)

Mesh > Quality, **What the numbers mean**: a row per checkMesh measure (non-orthogonality, skewness, aspect ratio, cell
volumes, face pyramids, concave faces, face flatness, cell determinant, face weight, volume ratio, closed cells) with its
value, its limit and how many faces or cells are past it; it opens at the worst. Each opens to a picture, what it is in
fluid-mechanics words, what it does to the solution, the limits and the fix.

Limits are checkMesh's own (v2606 source: primitiveMeshCheck.C nonOrthThreshold_ 70, skewThreshold_ 4, aspectThreshold_
1000, closedThreshold_ 1e-6; polyMeshCheck.C / checkGeometry.C determinant 0.001, face weight 0.05, volume ratio 0.01) and
snappyHexMesh's meshQualityDict defaults ($FOAM_ETC/caseDicts/meshQualityDict: maxNonOrtho 65, maxInternalSkewness 4,
maxBoundarySkewness 20, maxConcave 80, minVol 1e-13, minDeterminant 0.001, minFaceWeight 0.05, minVolRatio 0.01);
`test_quality` checks the table against both files.

**Show the flagged cells in ParaView** runs `checkMesh -allGeometry -allTopology -writeSets vtk` (its sets cleared first,
so a fixed mesh shows none), gathers every flagged face and cell into one cellSet, `qualityCells` (`topoSet -dict
system/topoSetDict.quality`; only checkMesh's own sets, never the case's zone sets), writes it with `foamToVTK -cellSet
qualityCells -name postProcessing/quality`, and opens ParaView with `paraview/quality.py`: the flagged cells red inside the
faint mesh, the flagged faces orange. The cellSet stays for `refineMesh -cellSet qualityCells` or `subsetMesh`.

## 7. What mesh do I need? (step 7)

`src/meshadvice.c`, the dialog `src/page_meshadvice.c` (Mesh > **Which mesh?**, palette `help.meshq`). Questions: what is
being meshed (a box, pipe, channel, step, plate, cylinder, airfoil, any CAD part, a mesh made elsewhere), 3-D / 2-D /
axisymmetric, internal or external, what the walls must give, how good an answer, and the speed, size and fluid. The answer
names one path and says why, step by step:

| Geometry | Path | Why |
|---|---|---|
| A shape made of blocks (box, channel, step, plate, cylinder, airfoil) | Block builder, its template | perfect hexahedra lined up with the flow, fewest cells, no size jumps |
| A pipe, axisymmetric (or asked for in 2-D) | Block builder, wedge template | one 5° slice gives the whole flow |
| A pipe in 3-D | Block builder, O-grid | no cell squeezed at the centre |
| A CAD part | STL mesher, snappyHexMesh | passed every check on curved parts (tests/compare_meshers.sh, 2026-11-10) |
| A 2-D profile with SALOME installed | STL mesher, SALOME triangles | fewest cells for the same wall resolution on the NACA profile |
| Gmsh, SALOME (UNV, MED) | Mesh > SALOME script (Import a mesh) | gmshToFoam, ideasUnvToFoam |
| Fluent, STAR-CD | the command (fluent3DMeshToFoam, star4ToFoam) | this OpenFOAM has no ccmToFoam |

Walls: nothing asked of them, no layers; pressure drop and forces, wall functions at y+ 50 (30 to 300), 3 to 5 layers; heat
transfer, separation or exact drag, y+ 1 with 10 to 20 layers. The first cell comes from section 1's formulas (the
Calculators' own `calc_wall`, pipe for internal ducts, plate otherwise). Cells for the goal: 2-D 5 k / 40 k / 150 k, 3-D
100 k / 1 M / 3 M (first look / engineering answer / the finest of three for a study), twice that round an external part in
3-D, 1.5 times with resolved walls, 0.6 times for block meshes in 3-D. These are starting points, not answers: the grid study
(section 8) is the answer.

## 8. Mesh independence: the Grid Convergence Index (step 8)

`src/gci.c`, shown on Studies for any mesh study ("Is the mesh fine enough?" under the table, the estimate dashed on the
chart). The procedure is Celik, Ghia, Roache, Freitas, Coleman and Raad (2008), *Procedure for estimation and reporting of
uncertainty due to discretization in CFD applications*, J. Fluids Eng. 130, 078001.

**Given** (their Table 1, first column): three 2-D meshes of N₁ = 18 000, N₂ = 8 000, N₃ = 4 500 cells; the quantity on
each φ₁ = 6.063, φ₂ = 5.972, φ₃ = 5.863.
**Find** the apparent order, the extrapolated value and the fine mesh's GCI.

**Solution.**
1. Cell sizes h = (1/N)^(1/2): r₂₁ = h₂/h₁ = √(18000/8000) = 1.5, r₃₂ = √(8000/4500) = 1.333.
2. ε₂₁ = φ₂ - φ₁ = -0.091, ε₃₂ = φ₃ - φ₂ = -0.109; s = sign(ε₃₂/ε₂₁) = +1; R = ε₂₁/ε₃₂ = 0.835: between 0 and 1, monotonic.
3. Apparent order by fixed point, p = |ln|ε₃₂/ε₂₁| + q(p)| / ln r₂₁ with q(p) = ln((r₂₁ᵖ - s)/(r₃₂ᵖ - s)):
   ln(0.109/0.091) = 0.1805; at p = 1.53, 1.5¹·⁵³ = 1.860 and 1.333¹·⁵³ = 1.553, q = ln(0.860/0.553) = 0.441,
   p = (0.1805 + 0.441)/0.4055 = 1.53 (it is settled).
4. Richardson: φ_ext = (r₂₁ᵖ φ₁ - φ₂)/(r₂₁ᵖ - 1) = (1.860 × 6.063 - 5.972)/0.860 = **6.1685**.
5. e_a = |φ₁ - φ₂|/φ₁ = 1.50 %, e_ext = |φ_ext - φ₁|/φ_ext = 1.71 %.
6. GCI_fine = 1.25 e_a/(r₂₁ᵖ - 1) = 1.25 × 0.0150/0.860 = **2.2 %**: the mesh-independent value is 6.063 ± 2.2 %.

The paper prints p = 1.53, φ_ext = 6.1685, e_a 1.5 %, e_ext 1.7 %, GCI 2.2 %; `test_gci` checks these, and journey `t_gci`
builds the three meshes with blockMesh and reads the same numbers off the page (2.17 %, 6.168, order 1.534).

Two meshes only: p is taken as the schemes' formal order (2) and the safety factor is 3 instead of 1.25 (Roache). With
three, GCI₃₂/(r₂₁ᵖ GCI₂₁) near 1 says the meshes are in the asymptotic range. Verdict: GCI ≤ 3 % (and in the asymptotic
range) fine enough; ≤ 10 % close; above, or diverging (R > 1), refine. Oscillating convergence (R < 0) uses |ε₃₂/ε₂₁|
and says to watch more meshes. The sizes come from each variant's own cell count (2-D when the mesh has an empty or wedge
patch), else from the refinement factors.

## Prism layer check (2026-12-15)

`layercheck.c` (core, `test_layercheck`), `page_layercheck.c` (Mesh > Quality), colours in Mesh > View (`mv-by`, `xs-layers`).
Journey `t_layer_check`.

It walks from every wall face through the layer cells, opposite face to opposite face, and counts them. Which cells are
layers: the cellSet `addedCells` the layer stage now writes (`writeFlags (layerSets)`; on several processes
`reconstructPar -constant -no-fields` brings it over, `reconstructParMesh` leaves it behind); for a serial mesh from before
that, the cells past the kept snapped mesh's count (snappy adds them at the end); else their shape (flat, growing away from
the wall). On the manifold below it counts 263136 cells, the number snappy says it added, and each patch's mean agrees with
its log.

Measured on a manifold (163741 wall faces, cells 2.5 to 0.625 mm, the layer stage alone on one snapped mesh; first layer and
stack over the wall cell; all passed checkMesh):

| Layers x growth | First | Stack | Wall with every layer | Wall with none |
|---|---|---|---|---|
| 10 x 1.5 | 0.008 | 0.88 | 0.3 % | 43 % |
| 6 x 1.5 | 0.040 | 0.83 | 64 % | 1.8 % |
| 6 x 1.4 | 0.056 | 0.92 | 73 % | 1.3 % |
| 7 x 1.3 | 0.062 | 1.09 | 64 % | 1.3 % |
| 6 x 1.3 | 0.081 | 1.06 | 77 % | 0.9 % |
| 5 x 1.2 | 0.145 | 1.08 | 87 % | 0.5 % |
| 5 x 1.3 | 0.105 | 0.95 | 88 % | 0.5 % |
| 6 x 1.3, even surface cells (3.74 M cells, not 1.59 M) | 0.081 | 1.06 | 92 % | 0.3 % |

With 10 x 1.5, 112117 faces failed `minDeterminant` at snappy's first try. Loosening that alone (1e-9) only reached 8 % of
the wall with every layer. One refused face also thins the layers on the faces around it, one fewer per face nearer
(`nBufferCellsNoExtrude 0`); -1 turned the layers off altogether. So: under 0.025 of the cell Mesh settings warns before
Generate; the fix keeps the first layer at 0.05 or more and the stack within one cell.


### Layers that carry on round corners (2026-12-16)

`MeshCfg.layerWrap`, mesher.ini `prism_layer_by_layer`, the switch "Carry the layers round corners" (on in new cases; a case
from before keeps its old way, and its mesh stays up to date, until it is switched on or Tune the layers turns it on). The
snappyHexMeshDict then has `layerTerminationAngle -180` (snappy ends a layer where the mesh wraps round an edge sharper than
half the featureAngle), `featureAngle 180`, `mergePatchFacesAngle 45`, `nOuterIter` = the number of layers (grown one at a time:
a place keeps the layers that fit, not all or none), `minThickness 0.1` (it holds for each layer on its own) and
`nRelaxedIter 15` (the limits never relaxed, so no face ends over checkMesh's 70 degrees).

The same manifold, the layer stage alone on one snapped mesh, all serial, 8 to 12 at once:

| Layers x growth, outer layer | Grown | Wall with every layer | Corners with every layer | Bare | Worst non-ortho. |
|---|---|---|---|---|---|
| 5 x 1.3, 0.3 | together | 88.5 % | 13 % | 0.5 % | 64.5 |
| 5 x 1.3, 0.3 | one at a time | 92.7 to 97.0 % | 62 to 76 % | 0.1 % | 76 to 84 |
| 5 x 1.3, 0.4 | one at a time | 99.1 % | 87 % | 0.1 % | 72 |
| 5 x 1.3, 0.4, never relaxed (what is written) | one at a time | 97.0 % | (85 % of their layers, from 42 %) | 0.1 % | 69.7 |
| 4 x 1.3, 0.4 | one at a time | 99.2 % | 88 % | 0.1 % | 69.9 |
| 4 x 1.5, 0.4 | one at a time | 99.2 % | 87 % | 0.1 % | 75 |
| 6 x 1.3, 0.5 (stack 1.73 cells) | one at a time | 98.8 % | 84 % | 0.1 % | 177, fails 5 checks |

(The rows differ in `minThickness` and the relaxed limit too: 0.0002 to 0.1, 65 to 75 degrees.) So `lc_limits`: together, first
layer 0.05 of its cell or more, outer 0.3, stack up to 1; one at a time 0.12, 0.4 and 1.45. The layer stage takes about 2 to 6
times as long. `lc_plan` finds layers within them from a first cell; every "Send to the STL mesher" uses it, refining the
walls' cells up to 3 levels, one at a time when the machine takes those cells, else together.

### Improve the mesh and Tune the layers, with the layers and the y+ (2026-12-16)

After each pass the layer check counts the mesh (`ST_CHECKING`) and the pass keeps: the share of the wall with every layer, the
bare share, the corners' layers over those asked, the y+ median and the share of the wall it suits. A mesh passing checkMesh
beats one that fails; then `mi_layer_score` (continuity 0.65: 0.35 full + 0.25 layers grown of 5 + 0.4 corners - 2 bare; y+
0.35), then the quality as before. Reached: every layer on 90 % of the wall, 1 % bare at most, corners 70 %; y+ suits 80 %.
Steps: one at a time round the corners; a stack these cells take, as near the y+ as they allow; one layer fewer; and, only in a
round the user starts, even surface cells and finer wall cells (the whole mesh again, when the memory takes it).
Round the corners isn't tried where the thicker first layer it needs takes a resolved wall's y+ out of its band (`t_yfix`: 2.1 to
5.9); finer wall cells give both, in a round the user starts. The y+ part of the score is half the share it suits, half how near
the median is.
**Tune the layers** (`mi-tune`, `lc-tune`) is the same loop with the layer stage only, on the kept snapped mesh.
On the manifold: one pass, 88.5 to 97.0 % with every layer, corners 42 to 85 %, bare 0.5 to 0.1 %. Journey `t_layer_tune`.

### What is optional, and why a Generate took forever (2026-12-16)

The user: "make the prism layer iterative mesher optional, and allow me to select the number of iterations, or what criteria the
final mesh should have. Right now, just generating the mesh is taking forever". On Mesh > Generate:

- **Keep improving the mesh after Generate** (`keep_improving`): off, Generate meshes once. An older file's `improve_passes` counts as
  on only when it isn't the 4 it was given.
- **Grow the layers one at a time** (`prism_layer_by_layer`): the layer stage's 2 to 6 times.
- **Passes and targets**: the most passes of a round (Generate's own, Improve the mesh, Tune the layers), and what is good enough
  (`want_layers_pct` 90, `want_corners_pct` 70, `want_yplus_pct` 80, 0: don't mind; `want_max_non_ortho` 70, 40 to 70). checkMesh has to
  pass always. At most 1 % of the wall bare, or a tenth of the share allowed to lack layers when that is more. `mi_good`.
  None of it is in the mesh's signature, and putting a best mesh back leaves it as the user has it now.

Where the time went on the manifold (0.625 mm wall cells, 2.7 M cells before the layers): 1842 s of refinement, some 1500 of them in 95
iterations that each split 34 of 3.9 M cells. snappy's buffer of `nCellsBetweenLevels` round the surface creeps ("this grows
indefinitely", `snappyRefineDriver.C`, `shellRefine`) until `minRefinementCells` or fewer are left, and 10 was always written. Now 0.02 %
of the estimated cells, 10 to 2000 (`min_refine_cells`); in 2-D still 10. At 2.5 mm: 14 iterations, not 44, 733 k cells, not 744 k.
The kept mesh still fits a layers-only pass whatever `minRefinementCells` says.

It also ran on one of 16 cores: from 300 k cells on, **Use all N cores** stands by Processes.

Tune and Improve now refuse when the settings aren't the mesh's. The cell size had been changed and Tune pressed: the first pass
remeshed the whole part at 4.8 M cells (108 minutes) and the best went back with the new size in its settings.

### The y+ helper, audited (2026-12-16)

The correlations were right. What was wrong, all in `page_yplus.c` / `wallyplus.c` now:

- It held a run's y+ against the first layer the *settings* ask for on the target cell. snappy sizes layers to each surface cell:
  on the manifold the real first cells were a quarter of it. Now: the real height on each wall, from the layer check.
- Bare walls' thick cells raised the mean y+, which asked for thinner layers, which grow worse. Now each wall's friction velocity
  is learnt from its y+ and its cells' mean height, `u_tau = 2 y+ nu / h`, and kept as a ratio to the openings' in
  `mesher/yplus.ini`, so it outlives the mesh and follows a change of speed or fluid.
- The layers it sent were thinner and thicker-stacked than what grows. Now `lc_plan`'s limits; for resolved walls a thinner
  first layer when that lets five stand (y+ 1 is the most, not the aim).
- Flow too slow for wall functions (the first cell for y+ 50 over half the boundary layer): the helper, the calculator and the
  mesh passes all aim at y+ 1, and say why.

Also: tables by opening and by wall (Setup, Calculators, Mesh > Quality) and, in Calculators, the y+ a first cell you have gives.
The estimate before a run still can't see a throat narrower than the openings: a run's y+ covers that.
