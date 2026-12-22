# Engine simulations: guide and hand checks

The user's guide to engine studies in Q-Continuum, with the hand-worked check behind each step of
`docs/ENGINE_PLAN.md`. Each number here is asserted in a ctest; the test is named under each check.

## The engine definition: `<case>/engine.ini`

One file for each case holds the engine. Every engine study reads it. Units are SI: m, Pa, K and rpm. Crank angles
are in degrees, with **0 at firing TDC** and negative values before it (−10 is 10° bTDC). CFD time starts at 0 at
`start`, so θ = start + 6·rpm·t.

| Section | Keys |
|---|---|
| `[engine]` | `study`: motored, combustion, knock, flame_speed, wall_heat, port_flow |
| `[geometry]` | `bore`, `stroke`, `rod` (centre to centre), `compression_ratio`, `crown` (flat / bowl), `bowl_diameter`, `bowl_depth`, `mesh` (2d / 3d), `cell_size` |
| `[operating]` | `rpm`, `ivc`, `evo` (valve events, deg), `start`, `end` (CFD window), `pressure_ivc`, `temperature_ivc`, `polytropic_k` |
| `[mixture]` | `fuel` (h2, ch4, c3h8, c8h18), `phi`, `residual` (mass fraction), `af_stoich` and `lhv` (`auto` = from the fuel) |
| `[ignition]` | `spark` (deg), `spark_depth` (m below the head), `burn_duration`, `wiebe_a`, `wiebe_m` |
| `[flow]` | `turbulence` (rans / les), `swirl`, `tumble`, `turbulence_intensity`, `turbulence_length` |
| `[walls]` | `t_head`, `t_liner`, `t_piston` |

The valves aren't modelled, so the CFD window has to lie between IVC and EVO.

## Hand checks: the engine core (E0, ctest `engine`)

### Slider crank

**Given:** the default engine: bore = stroke = 86 mm, rod L = 143.5 mm, CR 10.5, 2000 rpm. The crank radius is
a = S/2 = 43 mm.

**Find:** the volumes, the piston travel at 90°, and the piston speed and acceleration.

**Solution** (Heywood eq. 2.5):

- A = π·0.086²/4 = 5.8088 × 10⁻³ m². V_d = A·S = 499.56 cc. V_c = V_d/(CR − 1) = 52.585 cc. The flat crown sits
  V_c/A = 9.053 mm under the head at TDC.
- x(θ) = a(1 − cos θ) + L − √(L² − a² sin² θ). At 90°: x = 0.043 + 0.1435 − √(0.1435² − 0.043²) = 49.594 mm.
  That is past half the stroke (43 mm), because the rod's angle lowers the piston.
- ω = 2π·2000/60 = 209.44 rad/s. At 90°, v = ω·a = 9.006 m/s. The mean piston speed is 2·S·N = 5.733 m/s, and the
  average of v over a stroke equals it.
- Acceleration at TDC is ω²a(1 + a/L) = 2451.4 m/s². At BDC it is ω²a(a/L − 1) = −1321.0 m/s².
- The test also compares v and a with finite differences of x(θ) every 17°.

### Stoichiometric air/fuel ratio

CₓHᵧ needs a = x + y/4 kmol of O₂ for each kmol of fuel, and each kmol of O₂ comes with 4.76 kmol of air, so
A/F_st = 4.76·a·28.97/M_fuel:

| Fuel | a | M (kg/kmol) | A/F_st | Heywood |
|---|---|---|---|---|
| H₂ | 0.5 | 2.016 | 34.20 | 34.3 |
| CH₄ | 2 | 16.043 | 17.19 | 17.2 |
| C₃H₈ | 5 | 44.097 | 15.64 | 15.7 |
| C₈H₁₈ | 12.5 | 114.23 | 15.09 | 15.1 |

The heat released per kg of in-cylinder charge is q = (1 − x_r)·LHV/(1 + A/F)·min(1, 1/φ). Residual gas dilutes the
charge. When the mixture is rich, only 1/φ of the fuel finds oxygen to burn.

### The team's X15 on hydrogen (MATLAB inputs)

**Given:** T₁ = 300 K, p₁ = 100 kPa, CR 9.45, φ 0.5, k 1.401, LHV 120 MJ/kg, A/F_st 34.07 (the team's value; the
formula gives 34.20).

- Mixture: 2φ = 1 kmol H₂ for each 4.76 kmol of air, so x_H₂ = 1/5.76 = 0.1736. Then
  M = 0.1736·2.016 + 0.8264·28.97 = 24.290 kg/kmol and R = 8314.5/24.290 = 342.29 J/kg K. This matches MATLAB.
- T₂ = 300·9.45^0.401 = 738.36 K and p₂ = 100·9.45^1.401 = 2325.8 kPa. These match MATLAB.
- **One difference from MATLAB:** the MATLAB script gives q_in = LHV·φ/A/F_st = 1761.1 kJ per kg *of air* but labels it
  per kg of charge. QC uses q per kg of charge: 1761.1 × 68.14/69.14 = 1735.6 kJ/kg (1.4 % lower). Then
  cv = R/(k − 1) = 853.6 J/kg K, T₃ = 738.4 + 1735.6/0.8536 = 2771.7 K, p₃ = 87.3 bar, and η = 1 − 9.45^−0.401 = 59.37 %,
  as in MATLAB.

### Single-zone cycle against the Otto cycle

The 0-D cycle integrates the first law for a closed, adiabatic charge with constant k:
dp = ((k − 1)·dQ − k·p·dV)/V, with the heat released on a Wiebe curve from the spark. In each step it takes half a
step of exact isentropic compression, then adds the step's heat at constant volume, then takes the other half step.
That makes it exact for pure compression and for an instant burn.

- **An instant burn at TDC gives the Otto cycle.** With the X15 inputs, a spark at 0° and a 0.01° burn, the peak
  pressure and temperature equal Otto's p₃ and T₃, the state at BDC after expansion equals Otto's state 4, and the
  gross IMEP equals Otto's W/V_d. All agree within 0.02 %.
- **Against `x15_cycle.py`** (the 2026-12-06 tools; a 60° burn from TDC, a = 5, m = 2, and that script's heat per
  kg of air): it peaks at 27.27 bar at +35° and 2074 K at +50°. QC agrees within 1 % and 1.5°. The script's explicit
  step reads TDC 0.2 % low.
- **Motored:** with no burn the cycle stays on p₁(V_IVC/V)^k to 10⁻⁹, with no net work. From BDC,
  p_TDC = 1 bar × 10.5^1.35 = 23.9 bar.
- **Wiebe:** x_b = 1 − exp(−a((θ − θ_s)/Δθ)^(m+1)). CA50 = θ_s + Δθ(ln 2/a)^(1/(m+1)). With the default spark at −25°
  and a 50° burn, CA50 = −25 + 50 × 0.51755 = +0.877°.
- **The default gasoline engine** (φ 1, k 1.35) peaks at 104 bar, between the motored 23.9 bar and Otto's 135 bar.
  A constant k with no heat loss, dissociation or incomplete combustion overestimates real peaks, which are
  60–80 bar. These curves are references for checking the CFD (E2, E6) and first-guess loads for parts (F1), not
  predictions.

### What the checks catch

These stop a run: a rod no longer than the crank radius; CR ≤ 1 or above 40; a bowl wider than the bore or holding
more than the clearance volume; a CFD window outside IVC…EVO; a spark outside the window, or below the crown at TDC.

These are notes: rod/crank ratio outside 2.5–5; a TDC gap under 0.5 mm; mean piston speed over 25 m/s; φ outside the
fuel's flammability limits.

## The cylinder's mesh (E1)

**New case > Engine cylinder** makes a case and opens **Mesh > Block builder** on its form. In any other blockMesh case,
pick the Engine cylinder template. Type the sizes, then **Write and mesh**. The sizes are kept in `engine.ini`, the mesh in
`system/blockMeshDict`. The run that goes with it is the next section.

- The axis is y. y = 0 is the crown at TDC, and the flat head is at y = the TDC gap. The mesh is made with the piston
  where the crank window starts, which is time 0.
- **2-D section:** a 5° wedge with a 0.01 mm hole on the axis (patch `axis`, meant for a slip condition) instead of cells
  that shrink to nothing there. The other patches are `piston`, `head`, `liner`, `front` and `back`.
- **Full 3-D:** an O-grid. With a bowl, the core square sits inside the bowl. Patches: `piston`, `head`, `liner`.
- **A bowl** takes its volume from the TDC gap, so the compression ratio stays as typed.
- **Cells** are the same size everywhere across the bore. Between crown and head they stretch with the piston, so their count
  is set by the geometric mean of the gap at the start and the smallest gap. "or at most ... cells" works out the cell size.

### Hand checks (ctest `engmesh`, `engmesh_openfoam`)

- **X15 section, 0.15 mm cells, −10° to 120°:** 68.49/0.15 = 457 cells across. The gap is 20.0 mm at TDC and 21.7 mm at the
  start, so there are √(20.0 × 21.7)/0.15 = 139 cells between crown and head. The hand-built case had 457 × 145.
- **X15 in 3-D, 0.68 mm cells, from TDC:** 294.8 cc/(0.68 mm)³ = 938 000 cells. The hand-built LES mesh had 940 032, and QC's
  is within 5 % of that.
- **Volume:** checkMesh's total volume equals the slider-crank volume at the start angle to 10⁻⁴, after allowing for the flat
  faces round the liner (a factor sin a/a, where a is the angle of one flat; 0.99873 for the 5° wedge).

### The run-time estimate

Cost = cells × steps × 47 core-µs. That is the X15 3-D run of 2026-12-06: 992 800 cells, 1234 steps, 3597 s on 16 cores.
The time step is the smaller of two limits, both on the smallest cell side in the window: an acoustic Courant number of 10,
and a flow Courant number of 0.2 at four times the mean piston speed. For the X15 LES (60°) it comes within a factor of
2.5 of the real 82 minutes on 16 cores. It is a guide for choosing a cell size, not a promise.

## The motored run (E2)

A motored engine is turned over with no spark: the piston squeezes the gas and lets it out again. **Write and mesh** sets the
run up along with the mesh; then press **Run case**. The form shows the pressure to expect, and after the run how close it came.
Monitors on the Run page has the mean pressure and temperature against time.

- **Set up:** rhoPimpleFoam, one gas with a constant k, no heat through the walls, laminar. There is no turbulence and no heat
  loss yet, so a real motored engine reads lower.
- **The start:** the gas at rest, squeezed by p V^k from the pressure and temperature as the inlet valve closes.
- **The piston** follows the slider crank from a table every 0.1 deg (`constant/tables/pistonMotion`). The cells between crown and
  head stretch evenly; a bowl moves with the piston unchanged.
- **Changing the engine** and writing again updates only the files that change. If you had edited one of those by hand, your
  version is kept as `.bak`.
- **A case with fields of its own** gets the mesh only.
- The residuals of p and h sit near 1 all through the run. That is normal here: OpenFOAM scales them by how much the field
  varies in space, and the gas is nearly the same everywhere. The Run page's alert leaves them out for an engine.

### Hand checks (ctest `engcase`, `engcase_openfoam`)

- **The table**, 2000 rpm from BDC, so 1 deg = 1/12000 s: the piston is up 86 mm at 15 ms (TDC), and 86 - 49.594 = 36.406 mm
  at 7.5 ms (-90 deg).
- **The peak:** 1 bar x 10.5^1.35 = 23.91 bar and 330 K x 10.5^0.35 = 751.5 K at TDC.
- **The time step:** the default engine at 0.8 mm cells, BDC to BDC. The largest difference from p V^k was 0.26 % at 0.25 deg,
  0.53 % at 0.5 deg and 1.07 % at 1 deg: in proportion, as a first-order scheme should. 0.25 deg is used.
- **Five engines** (2-D flat, 2-D and 3-D with a 20 mm bowl, 3-D on four processes, the X15): within 0.27 %, and checkMesh passes
  the mesh at TDC and at the end.
