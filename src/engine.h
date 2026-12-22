/* engine.h -- the engine definition and its 0-D maths (docs/ENGINE_PLAN.md step E0; user request 2026-12-12: "easily
 * set up internal combustion engine simulations, such as the XiDyMFoam LES simulation, and other engine related
 * simulations as well").
 *
 * One definition per case, <case>/engine.ini, feeds every engine study: the cylinder mesher (E1), the moving piston
 * (E2), the mixture and thermo (E3), the spark (E4), the Run page against crank angle (E6) and the CalculiX part loads
 * (Part B). This file holds what needs no OpenFOAM: slider-crank kinematics, the mixture, the ideal Otto cycle, the
 * motored (polytropic) curve and a single-zone Wiebe cycle, which give the reference curves the CFD is checked against.
 *
 * Conventions: crank angle in degrees, 0 = firing TDC, negative before it (-10 = 10 deg bTDC); the cycle runs
 * -360 .. +360. OpenFOAM time is seconds with t = 0 at the start of the crank window: theta = start + 6 rpm t.
 * SI units throughout (m, Pa, K, J, kg). */
#ifndef ENGINE_H
#define ENGINE_H
#include <stdbool.h>

#define ENG_M_AIR 28.97      /* kg/kmol, dry air */
#define ENG_AIR_N 4.76       /* kmol of air per kmol of O2 (O2 + 3.76 N2) */

typedef enum { FUEL_H2 = 0, FUEL_CH4, FUEL_C3H8, FUEL_C8H18, FUEL__N } EngFuel;
typedef struct {
    const char *word;        /* engine.ini: fuel = h2 */
    const char *name;        /* "Hydrogen (H2)" */
    double c, h, o;          /* atoms per molecule: CcHhOo */
    double molW;             /* kg/kmol */
    double lhv;              /* J/kg, lower heating value (Heywood, Internal Combustion Engine Fundamentals, App. D) */
    double phiLean, phiRich; /* flammability limits in air at 1 atm, 25 C, as equivalence ratios */
} EngFuelInfo;
const EngFuelInfo *eng_fuel(int f);

typedef enum { ES_MOTORED = 0, ES_COMBUSTION, ES_KNOCK, ES_FLAME_SPEED, ES_WALL_HEAT, ES_PORT_FLOW, ES__N } EngStudy;
typedef enum { ECROWN_FLAT = 0, ECROWN_BOWL, ECROWN__N } EngCrown;
typedef enum { ETURB_RANS = 0, ETURB_LES, ETURB__N } EngTurb;
typedef enum { EMESH_2D = 0, EMESH_3D, EMESH__N } EngMeshKind;
extern const char *const ENG_STUDY_WORD[ES__N], *const ENG_STUDY_NAME[ES__N];
extern const char *const ENG_CROWN_WORD[ECROWN__N], *const ENG_TURB_WORD[ETURB__N], *const ENG_MESH_WORD[EMESH__N];

typedef struct {
    EngStudy study;
    /* geometry */
    double bore, stroke, rod;            /* m; rod = connecting rod, centre to centre */
    double cr;                           /* compression ratio (V_BDC / V_TDC) */
    EngCrown crown;
    double bowlDia, bowlDepth;           /* m, a cylindrical bowl in the crown (ECROWN_BOWL) */
    EngMeshKind mesh;                    /* 2-D axisymmetric wedge or 3-D cylinder */
    double cell;                         /* m, the mesh's cell size (engmesh.h) */
    /* operating point */
    double rpm;
    double ivc, evo;                     /* deg: inlet valve closes, exhaust valve opens (the closed part of the cycle) */
    double start, end;                   /* deg: the CFD crank window */
    double pIvc, tIvc;                   /* Pa, K: the trapped charge at IVC */
    double k;                            /* polytropic exponent / ratio of specific heats for the 0-D cycle */
    /* mixture */
    EngFuel fuel;
    double phi;                          /* equivalence ratio */
    double residual;                     /* burned-gas mass fraction left from the last cycle, 0..0.5 */
    double afSt;                         /* stoichiometric air/fuel by mass; 0 = from the fuel's formula */
    double lhv;                          /* J/kg; 0 = the fuel's */
    /* ignition and burn (0-D Wiebe; the CFD's own flame comes in E4) */
    double spark;                        /* deg (negative = bTDC) */
    double sparkDepth;                   /* m below the fire deck, on the axis */
    double burnDeg;                      /* deg, Wiebe burn duration (a = 5: 99.3 % burned at its end) */
    double wiebeA, wiebeM;               /* xb = 1 - exp(-a ((theta - spark) / burnDeg)^(m + 1)) */
    /* charge motion and walls */
    EngTurb turb;
    double swirl, tumble;                /* ratios: charge rotation speed / crank speed */
    double intensity, length;            /* turbulence intensity (fraction of mean piston speed) and length scale, m */
    double tHead, tLiner, tPiston;       /* K, wall temperatures */
} EngineDef;

void   eng_defaults(EngineDef *e);       /* a 2.0 L-class four-cylinder, one cylinder: 86 x 86 mm, CR 10.5, gasoline-like */
void   eng_preset_x15_h2(EngineDef *e);  /* the team's X15 on hydrogen: 137 x 169 mm, rod 261.5 mm, CR 9.45, phi 0.5, 1000 rpm */
void   eng_ini_path(const char *casePath, char *out, int cap);
bool   eng_load(const char *casePath, EngineDef *e);        /* defaults when there is no engine.ini (false) */
bool   eng_save(const char *casePath, const EngineDef *e);
bool   eng_exists(const char *casePath);

/* ---- geometry and kinematics ---- */
double eng_area(const EngineDef *e);                 /* bore area, m2 */
double eng_vd(const EngineDef *e);                   /* swept volume, m3 */
double eng_vc(const EngineDef *e);                   /* clearance volume Vd / (cr - 1), m3 */
double eng_bowl_volume(const EngineDef *e);          /* 0 for a flat crown */
double eng_clearance(const EngineDef *e);            /* crown-to-deck gap at TDC: (Vc - bowl) / area, m (<= 0: impossible) */
double eng_travel(const EngineDef *e, double theta); /* piston drop below TDC, m */
double eng_volume(const EngineDef *e, double theta); /* cylinder volume, m3 */
double eng_omega(const EngineDef *e);                /* crank speed, rad/s */
double eng_mean_speed(const EngineDef *e);           /* mean piston speed 2 S N, m/s */
double eng_piston_speed(const EngineDef *e, double theta);  /* d travel / dt, m/s (+ = moving down) */
double eng_piston_accel(const EngineDef *e, double theta);  /* d2 travel / dt2, m/s2 */
double eng_time_of(const EngineDef *e, double theta);       /* OpenFOAM time, s (t = 0 at e->start) */
double eng_theta_of(const EngineDef *e, double t);

/* ---- mixture ---- */
typedef struct {
    double afSt, af;          /* stoichiometric and actual air/fuel by mass */
    double fuelFrac;          /* fuel mass fraction of the fresh charge, 1 / (1 + af) */
    double xFuel;             /* fuel mole fraction of the fresh charge */
    double molW;              /* kg/kmol of the fresh charge */
    double R;                 /* J/(kg K) */
    double cv, cp;            /* J/(kg K) from R and k */
    double lhv;               /* J/kg of fuel */
    double qIn;               /* J per kg of in-cylinder charge (residuals included) released by burning it all */
} EngMixture;
void   eng_mixture(const EngineDef *e, EngMixture *m);

/* ---- ideal and 0-D cycles ---- */
typedef struct {
    double T[5], p[5];        /* states 1..4 (index 0 unused): 1 BDC, 2 after compression, 3 after heat addition, 4 after expansion */
    double eta;               /* 1 - r^(1-k) */
    double mass;              /* trapped charge, kg */
    double work;              /* J per cycle */
    double imep;              /* Pa */
    double qIn;               /* J/kg */
} EngOtto;
void   eng_otto(const EngineDef *e, EngOtto *o);      /* air-standard Otto with the mixture's R and k, from (pIvc, tIvc) at BDC */
/* polytropic compression / expansion from IVC: the motored state at theta. Outside IVC..EVO the valves are open:
   p = pIvc, T = tIvc. */
void   eng_motored(const EngineDef *e, double theta, double *T, double *p);
double eng_wiebe(const EngineDef *e, double theta);   /* burned mass fraction at theta */

#define ENG_CYCLE_MAX 721
typedef struct {
    int    n;                         /* points, one per crank degree from IVC to EVO */
    double theta[ENG_CYCLE_MAX], V[ENG_CYCLE_MAX], p[ENG_CYCLE_MAX], T[ENG_CYCLE_MAX], xb[ENG_CYCLE_MAX];
    double hrr[ENG_CYCLE_MAX];        /* heat-release rate, J/deg */
    double pMax, thetaPMax, tMax, thetaTMax;
    double ca10, ca50, ca90;          /* deg where 10/50/90 % has burned */
    double imep;                      /* gross IMEP, Pa: integral of p dV from IVC to EVO over Vd */
    double mass, qTotal;              /* kg trapped, J released */
} EngCycle;
/* single-zone, adiabatic, ideal gas with constant k; Wiebe heat release from the spark; integrated in `step` deg
   (0 = 0.05 deg). Heap-free: EngCycle is ~43 kB, so give it a static or malloc'd one. */
void   eng_cycle(const EngineDef *e, double step, EngCycle *c);

/* ---- checks ----
   problems that stop a run (returned count) and notes worth reading (*notes); one sentence per line in out */
int    eng_check(const EngineDef *e, char *out, int cap, int *notes);
/* a short Markdown summary: sizes, mixture, ideal cycle, motored and Wiebe peaks */
void   eng_summary(const EngineDef *e, char *out, int cap);

#endif
