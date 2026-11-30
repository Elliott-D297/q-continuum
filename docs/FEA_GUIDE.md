# CalculiX part studies: the guide

A **part study** takes a part (an STL, STEP, IGES or BREP file, or a SALOME mesh) to a structural or thermal answer
with CalculiX 2.21: the part is meshed in SALOME, its faces are clicked onto supports, loads and heat, the study runs,
and the results show in the app the way an OpenFOAM case's do. This page is the user's guide and the hand-worked checks
every analysis is tested against. The plan and its log are in `docs/IMPROVEMENT_PLAN.md` (Part B) and `docs/FEA_PLAN.md`.

## From a part to an answer

1. **New case > CalculiX > A part from a file** (or **Blank case > A block** to learn on). The part is copied into the
   project and meshed in SALOME in the background (quadratic tetrahedra, C3D10, a twentieth of the part by default).
2. **Setup**
   - **What do you want to find out?** Eight questions, each an analysis (below).
   - **Material:** ten library materials (steel, stainless, aluminium, titanium ...), or Edit values for your own.
   - **Supports, loads, heat:** Pick faces, then click them in the 3-D view, or click their names in the row of face chips
     under the item (the faces the view hides: a far end, an inside face). A face picked twice is taken off.
   - **Mesh:** element size and order, finer elements on picked faces (a fillet, a hole), the mesh's quality and the
     thinnest wall with the elements across it.
   - **Checks:** what would spoil the run, each with a fix: the part free to slide or turn (the run is stopped), the unit
     (a part under 2 mm or over 5 m), loads or supports on a point or an edge (a singularity), sharp inside corners,
     memory.
3. **Run:** the run controls (below), threads, and the live convergence chart.
4. **Results > Summary:** what the study found, the hand check when there is one, studies of the part, the deformed
   part. **Results > Visualization:** the part in the Visualization engine.

## The analyses

| Question on Setup | Analysis | CalculiX step |
|---|---|---|
| Will it break, and how far does it bend? | Static stress | `*STATIC` |
| Past yield, or bending a long way | Nonlinear: large deflection and bilinear plasticity | `*STEP, NLGEOM` + `*STATIC` in increments, `*PLASTIC` |
| How does it vibrate, and at what frequencies? | Natural frequencies | `*FREQUENCY` |
| At what load does it buckle? | Buckling load factors | `*BUCKLE` |
| How hot does it get, and where? | Heat conduction, steady or in time | `*HEAT TRANSFER` |
| How much stress does heating cause? | Thermal stress (coupled) | `*COUPLED TEMPERATURE-DISPLACEMENT` |
| A sudden load or a knock: how does it move? | Dynamic response by modes (step, ramp or pulse) | `*FREQUENCY` then `*MODAL DYNAMIC` |
| Shaken at a frequency: how much does it move? | Frequency response by modes | `*FREQUENCY` then `*STEADY STATE DYNAMICS` |

Supports: fixed, held in x, y or z, roller (held across a flat face only, a symmetry plane; any orientation, by
`*EQUATION`), pin (a cylindrical face held round and along its axis, free to turn), a prescribed displacement. Loads:
force, pressure, gravity, rotation (rpm about an axis), bearing load (a cosine-spread push on a hole), torque. Heat:
temperature, flux, convection, radiation, heat made inside.

Units: you type mm, N, MPa, N m, m/s², rpm, K, W, W/m², W/(m² K), Hz and s; the deck is written in mm, N, MPa,
tonnes/mm³, s, K, mJ and mW, which CalculiX takes as a consistent set.

## Run controls (Run page)

A one-line summary of how CalculiX will go through the step; **Change** opens:

- **Increments** (nonlinear, heat, thermal stress): automatic (CalculiX grows an increment that converges easily and
  cuts back one that doesn't) or fixed (`DIRECT`: every increment the same, none cut back); the first, smallest and
  largest increment and how many at most (`INC=`). A static step's increments are fractions of the load (0 to 1); in time
  they are seconds.
- **Large deflection (NLGEOM)** on or off (off: yielding only, the shape taken as unchanged).
- **Solver:** the ones this `ccx` has. Ubuntu's CalculiX 2.21 is built with SPOOLES and the two iterative solvers only;
  the app reads the `ccx` binary for CalculiX's own "the X library is not linked" text, so PARDISO and PaStiX appear when
  they are there. The eigensolvers (frequency, buckling) take a direct solver only.
- **Threads** (the Run page's count, kept with the study) speed up building the stiffness and computing the stresses.
  SPOOLES itself always runs on one thread (`CCX_NPROC_EQUATION_SOLVER=1`): **Ubuntu's ccx 2.21 with SPOOLES on 4 threads
  returns a wrong answer now and then**, found 2026-11-30 on the bar's static study: 2 runs in 40 gave 27.8 and 2070.7 MPa
  instead of 28.8, with the reactions still balancing the load, so no check could tell; with the solver on one thread
  (and the rest on 4) 0 in 40, as on 1 thread throughout. The spurious modes seen on 4 threads in 2026-11 were the same.
  Set `CCX_NPROC_EQUATION_SOLVER` yourself to risk it.
- **Results every N increments**, and the reactions per support (and heat per held temperature) in `study.dat`.
- **Export run.sh:** the study from a terminal (below).

While it runs: the **Convergence** chart (each Newton iteration's residual and correction from `study.cvg`, against
CalculiX's 0.5 % and 1 % acceptance, increments as bands, cutbacks in red), the **Increments** chart (each increment's
size from `study.sta`) and the log. The **cutback watch** warns when increments keep being cut back or shrink towards the
smallest allowed, with **Stop, and start smaller**. When CalculiX stops on one of its convergence errors (below the
smallest increment, too many cutbacks, out of increments, too many iterations) the page says why in words and offers the
fixes: start smaller, allow smaller, allow more increments, larger increments, let CalculiX choose, run again.

## Results

**Summary: what the study found.** The part's mass; the largest displacement and von Mises stress and the face each is
on; the least safety factor against yielding; each support's reaction against the loads (equilibrium); temperatures and
the heat through each held face; the natural frequencies with the share of the mass each mode moves (effective modal
mass); the buckling factors; a dynamic run's peak and when. **Write a report** puts it in `report/report.md` with the hand
check, every study's table and an SVG chart, and the Visualization page's pictures (`report.html` too when pandoc is
installed).

**Visualization.** The part's elements are the engine's cells and its nodes the points, so a nodal result is drawn exactly
(no averaging takes the peak off a stress). The result list holds every frame CalculiX wrote: each increment, each mode
(a frequency study opens on mode 1), each buckling shape, each time or frequency point. Colour by displacement, von Mises,
principal and Tresca stress, the six stress components, safety factor, equivalent and principal strain, plastic strain
(PEEQ), temperature, heat flux and reactions; every displayer works (sections, iso-surfaces, thresholds, probes ...).
**Deformed shape:** automatic scale, a scale of your own or true scale; **Animate** swings a mode or ramps the load.

**Studies of the part.** The same study with one thing changed, each variant a folder (`studies/<name>/v<k>`) run on
its own: a **load** sweep (every load times each factor), a **material** sweep, or an **element size** sweep (each size
meshed again in SALOME). The table and chart compare them; a size sweep gives the Grid Convergence Index (Celik et al.
2008) on the answer chosen. A peak stress that keeps rising as the elements shrink is a singularity, and the page says so.

## From a CFD case (one-way CFD to FEA)

**Loads > Pressure from CFD** and **Heat > Temperature from CFD** bring an OpenFOAM case's wall pressure or temperature onto
the part. Pick the case (the workspace's cases with a mesh are listed, or give its folder), the walls (patch names; empty
for every wall patch) and the time (empty for the latest), the fluid's density for an incompressible solver's kinematic
`p` (0 takes the case's Physics > Setup density, else 1.204 kg/m³) and the case's length unit, then **Bring them in**. The
patch faces' values are sampled once into the study (`cfd/pressure-1.csv`: x y z in mm and the gauge pressure in MPa, or
the temperature in K), so the study runs again, and from the command line, without the CFD case. Pick the faces they land
on: each takes the value of the nearest sample, a pressure as a traction on the face and a temperature as each node's own
held temperature. Setup shows the force the pressure comes to on the picked faces (the case's own sum of p n A over the
walls is shown beside it to compare) and how far the samples lie off the faces' surface; more than 2 % of the part's size
means the geometry or the unit doesn't match. The multiplier scales the pressure (a load factor).

Checked by `test_fea_an` on a one-cell case the size of the bar: 1000 m²/s² kinematic at 1000 kg/m³ = 1 MPa on the top
wall becomes 1000 N on the bar's top face (the case's own force 1000 N), and the cantilever's tip moves 0.7119 mm against
q L⁴ / (8 E I) = 0.7143 mm (q = 10 N/mm); its ends' 400 and 300 K give 350.000 K on average.

## The command line

```
q-continuum fea <project> [--mesh] [--no-run] [--threads N]
```

Meshes the part in SALOME when there is no mesh, the part is newer than it, or the mesh settings changed since
(`.qc-mesh/mesh.key`) or `--mesh` asks; writes `study.inp` from `study.ini`; runs CalculiX; writes `report.md` and prints
it. `run.sh` (Run > Export run.sh) calls it, or plain `ccx -i study` on a machine without Q-Continuum. The studies of a
part run each variant this way.

## Checked by hand

Each analysis is run by `ctest -R fea_analyses` (`tests/test_fea_an.c`) on a 100 x 10 x 10 mm steel bar of quadratic
tetrahedra (E = 210 GPa, ν = 0.3, ρ = 7850 kg/m³, k = 50 W/(m K), α = 12e-6 /K, yield 250 MPa, UTS 400 MPa at 21 %
elongation) and set against its hand answer. When a study's part is such a bar, held at one end face, **Results >
Summary > Checked by hand** works the same answer out with the working shown.

### Static: a cantilever's tip deflection

*Given:* F = 100 N across the free end, L = 100 mm, b = h = 10 mm, E = 210 000 MPa.
*Find:* the tip deflection δ.
*Solution:* I = b h³ / 12 = 833.3 mm⁴; δ = F L³ / (3 E I) = 100 × 100³ / (3 × 210 000 × 833.3) = **0.1905 mm**.
CalculiX: 0.1904 mm (−0.06 %). The root's bending stress F L (h/2) / I = 60 MPa; CalculiX's largest, at the root,
59.8 MPa before the corner's peak.

### Nonlinear: a bar pulled past yield

*Given:* nominal stress 280 MPa (force over the first area), rollers on three symmetry planes, NLGEOM, bilinear plasticity
(yield 250 MPa, 400 MPa at a plastic strain of 0.21 − 400/E).
*Find:* the true stress and the plastic strain.
*Solution:* the true stress is the force over the area now, 280 × λ with λ the stretch; on the plastic curve
σ = 250 + H εp with H = (400 − 250) / (0.21 − 400/E). CalculiX: 299.89 MPa against 280 λ = 300.06 MPa, and its plastic
strain on the curve gives 299.89 MPa exactly. With NLGEOM off the stress is F / A₀ = **280.00 MPa**.

### Static: a cantilever under a load spread along it

*Given:* F = 100 N pushing evenly on the top face, L = 100 mm, b = h = 10 mm.
*Find:* the tip deflection.
*Solution:* q = F / L = 1 N/mm; δ = q L⁴ / (8 E I) = 1 × 100⁴ / (8 × 210 000 × 833.3) = **0.07143 mm**. CalculiX: 0.07135 mm
(−0.11 %); on the bar uploaded as an STL and meshed in SALOME (journey t_fea_all), 0.07163 mm.

### Natural frequencies: a cantilever

*Given:* the bar fixed at one end.
*Find:* the first bending frequency.
*Solution:* f₁ = 1.875² / (2π) × √(E I / (ρ A L⁴)) = 0.5595 × √(210 000 × 833.3 / (7.85e-9 × 100 × 100⁴)) = **835.4 Hz**.
CalculiX: 834.9 Hz (−0.06 %); the square section has two equal first modes. On the 100 x 10 x 10 block meshed in SALOME
(journey t_fea_teach): 833.5 Hz (−0.23 %).

### Buckling: a column fixed at one end

*Given:* 1 N along the bar onto the free end.
*Find:* the buckling load factor.
*Solution:* P = π² E I / (4 L²) = π² × 210 000 × 833.3 / (4 × 100²) = **43 180 N**, so a factor of 43 180. CalculiX:
43 140 (−0.09 %).

### Heat conduction: a bar between two temperatures

*Given:* the ends held at 400 and 300 K, the sides insulated.
*Find:* the temperature midway and the heat through the bar.
*Solution:* the temperature is linear: **350 K** midway; Q = k A ΔT / L = 50 × 100e-6 × 100 / 0.1 = **5 W**. CalculiX:
350.000 K and 5.000 W, exact (quadratic elements hold a linear field exactly). Convection h = 500 W/(m² K) to 300 K at
the far end (h L / k = 1): 350 K there. 1e5 W/m² in at one end, 300 K at the other: 500 K. 1 W made inside, both ends at
300 K: 302.5 K midway (q L² / 8 k).

### Thermal stress: a bar held from expanding

*Given:* held axially, free across, heated 100 K.
*Find:* the stress.
*Solution:* σ = −E α ΔT = −210 000 × 12e-6 × 100 = **−252 MPa**, the other principal stresses 0. CalculiX: von Mises
252.0 MPa, S3 −252.0, S1 0.00, Tresca 252.0 MPa.

### Dynamic: a step load

*Given:* 100 N put on the cantilever's tip at once, barely damped.
*Find:* the peak tip deflection.
*Solution:* a load applied suddenly gives twice its static deflection: 2 × 0.1905 = **0.381 mm**. CalculiX: 0.368 mm (the
modes kept and the damping take a little off).

### Frequency response: shaken at the tip

*Given:* 100 N swept 300 to 1500 Hz, 2 % damping.
*Find:* where the response peaks and how high.
*Solution:* at the first natural frequency, with an amplitude of about static / (2 ζ) = 0.1905 / 0.04 = **4.76 mm**.
CalculiX: the peak at 834.9 Hz, 4.60 mm.

### Reactions, sweeps

A cantilever's fixed end takes the 100 N tip load back: CalculiX's summed reaction 100.0000 N. A load sweep of a linear
study scales exactly (×2.000000 at twice the load); aluminium bends 3.04 times as far as steel (the ratio of their E, 3.05,
with Poisson's ratio differing a little).

## Where things are

| | |
|---|---|
| `study.ini` | the study (Setup writes it; the Run page's run controls are its `[run]` section) |
| `part.qcmesh` | the mesh SALOME made (`assets/salome/fea_mesh.py`) |
| `study.inp`, `study_mesh.inp` | the CalculiX deck, written from `study.ini` at each run |
| `study.frd`, `study.dat`, `study.sta`, `study.cvg` | CalculiX's results, printed totals, increments and iterations |
| `report.md`, `report/` | the command line's report; Write a report's, with charts |
| `studies/<name>/v<k>` | a study of the part: each variant a project of its own |
| `run.sh` | Run > Export run.sh |

Code: `festudy.c` (the study and its deck), `femesh.c` / `femeshq.c` (the mesh, its quality), `page_fea.c` (Setup),
`page_ccxrun.c` (run controls, convergence, report, studies), `ccxfrd.c` (the .frd's frames and fields), `vizfe.c` (the
mesh in the Visualization engine), `fereport.c`, `fesweep.c`, `fehand.c`, `fea_cli.c`.
