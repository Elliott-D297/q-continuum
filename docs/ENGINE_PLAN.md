# Engine simulations plan (Part A: OpenFOAM, Part B: CalculiX)

**Read this first if you are a Claude session picking this work up.** This is the one source of truth for the engine
work asked for on 2026-12-12: what was asked, the rules, the steps and their state, and a progress log at the end.
Keep the log current.

## What was asked (2026-12-12)

1. "I want to expand q-continuum, to be able to easily set up internal combustion engine simulations, such as the
   XiDyMFoam LES simulation, and other engine related simulations as well." → "create a plan ... dont make changes yet".
2. "I would keep this plan with the scope of doing this in openfoam, and branching out to calculix as well" → no Cantera
   or MATLAB. Flame speeds and ignition delays come from chemFoam. The checks come from hand calculations built into QC,
   the earlier OpenFOAM runs and mesh studies.
3. 2026-12-13: "continue with the IC engines checklist" → work started on the branch `engine-sims`.

Decisions (defaults taken 2026-12-13; the user may change them):

- **Order:** all of Part A, then Part B. F1/F2 can move up once E4 gives real pressures, if the user wants.
- **Parts for Part B:** both. QC makes simple parts from the engine sizes (a piston puck, an I-beam rod), and the user's
  own STEP/STL parts go through the existing part-study import.
- **Process:** one step at a time, with the user's OK before the next. After each step, commit it and offer the push
  (memory `qc-commit-means-github`: fetch first, merge, never force).

## The idea

One engine definition, `<case>/engine.ini`, is written by the app as `simulation.ini` is. You pick a study, and QC
writes the mesh, the moving piston, the thermo, the ignition and the monitors. It runs the case and shows the results
against crank angle. Part A's run writes pressure, heat flux and wall temperature against crank angle, and Part B uses
those as the loads on engine parts.

Reference cases from the hand-built work (all in `~/OpenFOAM/elliott-v2606/run`):
`X15_H2_Engine` (XiDyMFoam 2-D section and 3-D LES, tools/*.py: engine_params, x15_cycle, make_case2d/3d_les),
`H2_flame` (XiDyMFoam TDC flames), `H2_knock` (chemFoam), `H2_crown` (laplacianFoam crown), and the trashed
`IC_Engine_IntakeValve` flow bench (memory `ic-engine-intake-valve`).

Conventions: crank angle in degrees, **0 = firing TDC**, negative before it (−10 = 10° bTDC); the four-stroke cycle runs
−360 … +360. OpenFOAM time is seconds, **t = 0 at the start of the crank window**, so θ = θ_start + 6·rpm·t (as the X15
cases do).

## Rules for the work

The rules of `MESH_OVERHAUL_PLAN.md` and `IMPROVEMENT_PLAN.md` still apply: C + raylib in the existing style, no
blocking the UI thread, round-trip edits, small commits, and GUI checks. In addition:

- Every UI change: run `tests/run_visual_matrix.sh <journey> <out>` and look at the contact sheets (1440x900 at 1.0 and
  1.5, 1920x1080 at 1.25, 2560x1440 at 1.5, 1280x800 at 1.0).
- OpenFOAM v2606 (`/usr/lib/openfoam/openfoam2606`). **Check every keyword against the v2606 sources or tutorials
  before writing it.** The X15 tools hold the settings that worked: XiDyMFoam, the moving mesh and the laminar flame
  speed fits.
- Each step has a hand-worked check in `docs/ENGINE_GUIDE.md` and a ctest. A real OpenFOAM run is labelled `full`.
- Journeys run one at a time; never rebuild `build/q-continuum` while journeys are running.

## Part A: OpenFOAM

| Step | What it adds | How it's checked | State |
|---|---|---|---|
| E0 | Engine core: `src/engine.c` + `<case>/engine.ini`. Crank kinematics: volume, travel, piston speed and acceleration, clearance from compression ratio, mean piston speed, crank angle ↔ time. Mixture from fuel + φ + residuals. Ideal Otto cycle, motored polytropic curve, a single-zone Wiebe cycle (reference curves for E2/E6 and loads for F1 before any CFD), and the checks | Hand calculations (ctest `engine`), X15 `x15_cycle.py` numbers | **done 2026-12-13** |
| E1 | Cylinder mesher: 2-D axisymmetric wedge (axis-hole trick) and 3-D O-grid cylinder; flat or bowl crown; a cell budget with an estimated run time | checkMesh, close to the X15 meshes | **done 2026-12-22** |
| E2 | Piston motion + motored study: moving-mesh settings and a slider-crank piston table; time steps from the acoustic Courant number | Motored pressure within 1 % of the polytropic curve | **done 2026-12-22** |
| E3 | Fuels and flame speed: fuel presets (H2, CH4, propane, iso-octane), janaf thermo, the burned temperature matched; a flame-speed fit built from chemFoam runs | chemFoam against the tutorial mechanisms | |
| E4 | Ignition and combustion (XiDyMFoam): spark position, timing and strength; Xi model; mass-weighted burned fraction; stops when the flame is gone; 10/50/90 % burn | Reproduces H2_flame and FlameFront_2D | |
| E5 | Charge motion and turbulence: swirl, tumble, synthetic turbulence written by QC; RANS (k-ε) or LES (kEqn) | Swirl/tumble ratios read back | |
| E6 | Engine Run page: charts against crank angle (pressure, p-V, heat-release rate, IMEP, peak pressure, burn curve); ETA in crank degrees | Matches the hand-processed X15 traces | |
| E7 | Engine view and report: section + mirror preset, moving piston, a movie by crank angle, engine summary | Visual matrix | |
| E8 | Knock: chemFoam at the end-gas state, ignition-delay sweeps, a Livengood-Wu knock check along the CFD run | Matches H2_knock | |
| E9 | Wall heat: crown and head heat flux against crank angle and averaged over the cycle; laplacianFoam piston conduction | Matches H2_crown | |
| E10 | Port flow bench: port STL → existing mesher → rhoSimpleFoam; flow coefficient, swirl and tumble numbers | Matches IntakeValve | |

## Part B: CalculiX

These build on the existing part studies: STL/STEP import, faces picked for loads, CFD-to-FEA mapping (B9), sweeps
and reports.

| Step | What it adds | How it's checked | State |
|---|---|---|---|
| F1 | Engine loads in part studies: read a Part A run (gas pressure at any crank angle, peak by default; crown temperature field; inertia from rpm and part mass), applied to picked faces | Load totals against p × area | |
| F2 | Piston: gas pressure + crown temperature + inertia combined; thermal stress; pin-boss contact pressure | Roark clamped plate, pin bending | |
| F3 | Connecting rod: compression at peak firing, tension from inertia at exhaust TDC; buckling | Euler/Johnson, axial stress | |
| F4 | Through the cycle: quasi-static loads every N° as CalculiX steps; stress against crank angle; Goodman fatigue factor | Matches the single-angle runs | |
| F5 | Crankshaft and valve train: natural and torsional modes against firing orders; valve-spring surge | Frequency hand checks | |
| F6 | Head and liner: thermal + pressure stress from E9's heat flux; bolt preload as a simple load | Lamé thick cylinder | |
| F7 | Wizard and teaching: "New engine case" card for both parts; sweeps (spark timing, rpm, φ, rod length); glossary; `docs/ENGINE_GUIDE.md`; a full journey from the card to the CFD and FEA reports | Full journey | |

**Left out:** moving valves and full gas exchange, fuel sprays and direct injection, and detailed-chemistry LES.

## Progress log

- 2026-12-13: The earlier uncommitted work (mass flow rate report; residual chart initial/final/all) was committed on
  `setup-plan-and-bughunt` as e87ce2c, with the stale simsetup test fixed (a gas's volume flow rate stays in m³/s).
  It is not pushed. Branch `engine-sims` was made from it. This plan was saved.
- 2026-12-13 E0 done: `src/engine.h/.c` (EngineDef, engine.ini load/save, slider crank, mixture, Otto,
  motored, Wiebe single-zone cycle by Strang splitting, eng_check, eng_summary), `tests/test_engine.c` (ctest
  `engine`, fast), `docs/ENGINE_GUIDE.md` (hand checks). Found: the team MATLAB's q_in is per kg of air (labelled per kg
  of charge), 1.4 % high at phi 0.5 H2; QC uses per kg of charge. Constant-k adiabatic peaks read high (default
  gasoline 104 bar), so they are labelled as references. No UI yet (E0 is core only). Next: E1, the cylinder mesher.
- 2026-12-14 (side requests, not plan steps, on this branch): runs pinned to physical cores, one process each, two runs
  never sharing a core (`src/cpucores.c`; f189bfb). The cell estimate: the parallel snappy pipeline lost cellLevel
  between its stages, so layers collapsed (fixed: the layers run on the snap stage's processor meshes); the estimate
  shows core and layer cells and learns from the case's last mesh; snappy's memory per process. y+: the helper works
  from the case's openings (`src/wallyplus.c`), and a band over the run chart offers to stop, remesh and rerun when the
  walls' y+ settles off target (`src/page_yfix.c`), with layers snappy can grow (refining the walls' cells when the
  first layer would be thinner than 0.025 of its cell). All in docs/CALCULATORS.md section 1. E1 still needs the OK.
- 2026-12-14 (side request): the y+ fix's remesh broke the user's intake (the layer plan ignored the automatic even
  surface cells: layers 3.1 cells thick, 1213 illegal faces); fixed. Iterative meshing added (`src/meshimprove.c`,
  `src/page_meshimprove.c`): after a failing Generate, passes that each change one thing, the best kept. docs/CALCULATORS.md.
- 2026-12-22 E1 done: `src/engmesh.h/.c` (wedge and O-grid, flat or bowl crown, as a block builder model; the cell budget;
  the run-time estimate; a new case), `src/page_engine.c` (the form on Mesh > Block builder > Engine cylinder, the New case
  card), `cell_size` in engine.ini. Tests: ctest `engmesh` (fast), `engmesh_openfoam` (full: six cylinders through blockMesh
  and checkMesh, volumes by hand), journey `t_engine_mesh` at five window sizes. Found: a cell size worked out from a budget
  sits on a rounding edge, so engine.ini's 8 figures could give another mesh; it is now rounded up to 4 figures. The case
  made is mesh only: XiDyMFoam's controlDict, no fields, no piston motion. Next: E2, the moving piston and the motored run
  (the mesh is made at the window's start, where `pointDisplacementy` is 0).
- 2026-12-22 E2 done: `src/engcase.h/.c` (the motored case in rhoPimpleFoam, its files kept in step with engine.ini, the
  comparison with p V^k), "The gas" and the run's result on the engine form, a topoSet step after blockMesh. Tests: ctest
  `engcase` (fast), `engcase_openfoam` (full: five engines BDC to BDC, all within 0.27 %), journey `t_engine_run`. Choices:
  the mesh moves by displacementInterpolation on faceZones (bowl floor, crown, deck), not the X15's
  displacementComponentLaplacian, because a Laplacian would let a bowl's cells lag behind the piston on a long stroke. The
  time step is 0.25 deg or flow Courant 0.5, **not** the acoustic Courant number the plan named: runs at 0.06 to 1 deg were
  all stable, the error growing in step with it (0.06 % to 1.07 %). The acoustic limit stays in the flame estimate (E4), where
  the X15 runs needed it. Found: the yellow alert went off on good runs (p and h residuals near 1 in a nearly uniform gas), so
  redalert.c leaves those two out for engine cases. In v2606's displacementInterpolation the tables must be listed in the
  faceZones' own order (it indexes one by the other). Laminar, adiabatic walls: heat loss needs E5's turbulence. Next: E3.
