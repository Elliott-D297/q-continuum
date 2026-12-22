/* engine.c -- the engine definition (<case>/engine.ini) and its 0-D maths; see engine.h and docs/ENGINE_PLAN.md (E0).
 * Formulas: Heywood, Internal Combustion Engine Fundamentals (2nd ed.), ch. 2 (slider crank), 3 (mixtures),
 * 5 (Otto cycle) and 9 (Wiebe). Every number here has a hand-worked check in tests/test_engine.c. */
#include "engine.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "pl_util.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* LHV: Heywood App. D. Flammability limits (vol % in air at 1 atm: H2 4-75, CH4 5-15, C3H8 2.1-9.5, iso-octane
   0.95-6.0) turned into equivalence ratios: phi = x / (1 - x) * 4.76 a, a = c + h/4 - o/2. */
static const EngFuelInfo FUELS[FUEL__N] = {
    { "h2",     "Hydrogen (H2)",            0, 2,  0,   2.016, 120.0e6, 0.10, 7.1 },
    { "ch4",    "Methane (CH4)",            1, 4,  0,  16.043,  50.0e6, 0.50, 1.67 },
    { "c3h8",   "Propane (C3H8)",           3, 8,  0,  44.097,  46.4e6, 0.51, 2.5 },
    { "c8h18",  "Iso-octane (C8H18)",       8, 18, 0, 114.231,  44.3e6, 0.57, 3.8 },
};
const EngFuelInfo *eng_fuel(int f) { return &FUELS[f >= 0 && f < FUEL__N ? f : FUEL_C8H18]; }

const char *const ENG_STUDY_WORD[ES__N] = { "motored", "combustion", "knock", "flame_speed", "wall_heat", "port_flow" };
const char *const ENG_STUDY_NAME[ES__N] = { "Motored (no ignition)", "Spark-ignition combustion", "Knock and autoignition",
                                            "Flame speed and ignition delay", "Piston and head heat", "Intake port flow bench" };
const char *const ENG_CROWN_WORD[ECROWN__N] = { "flat", "bowl" };
const char *const ENG_TURB_WORD[ETURB__N] = { "rans", "les" };
const char *const ENG_MESH_WORD[EMESH__N] = { "2d", "3d" };

void eng_defaults(EngineDef *e)
{
    memset(e, 0, sizeof *e);
    e->study = ES_COMBUSTION;
    e->bore = 0.086; e->stroke = 0.086; e->rod = 0.1435; e->cr = 10.5;
    e->crown = ECROWN_FLAT; e->bowlDia = 0.04; e->bowlDepth = 0.005;
    e->mesh = EMESH_2D; e->cell = 0.0005;
    e->rpm = 2000;
    e->ivc = -180; e->evo = 180; e->start = -180; e->end = 180;
    e->pIvc = 1.0e5; e->tIvc = 330; e->k = 1.35;
    e->fuel = FUEL_C8H18; e->phi = 1.0; e->residual = 0.0;
    e->spark = -25; e->sparkDepth = 0.003; e->burnDeg = 50; e->wiebeA = 5; e->wiebeM = 2;
    e->turb = ETURB_RANS; e->swirl = 0; e->tumble = 0; e->intensity = 0.5; e->length = 0.002;
    e->tHead = 450; e->tLiner = 420; e->tPiston = 500;
}

void eng_preset_x15_h2(EngineDef *e)
{
    eng_defaults(e);
    e->bore = 0.137; e->stroke = 0.169; e->rod = 0.2615; e->cr = 9.45;
    e->rpm = 1000; e->pIvc = 100e3; e->tIvc = 300; e->k = 1.401;
    e->fuel = FUEL_H2; e->phi = 0.5; e->afSt = 34.07; e->lhv = 120e6;
    e->spark = -10; e->sparkDepth = 0.003; e->burnDeg = 60;
}

/* ---------------- engine.ini ---------------- */
void eng_ini_path(const char *casePath, char *out, int cap) { pl_join(out, cap, casePath, "engine.ini"); }

bool eng_exists(const char *casePath)
{
    char p[PL_PATH]; eng_ini_path(casePath, p, sizeof p);
    return pl_is_file(p);
}

static int word_of(const char *const *w, int n, const char *v, int dflt)
{
    for (int i = 0; i < n; i++) if (!strcasecmp(w[i], v)) return i;
    return dflt;
}

bool eng_load(const char *casePath, EngineDef *e)
{
    eng_defaults(e);
    char p[PL_PATH]; eng_ini_path(casePath, p, sizeof p);
    char *ini = pl_read_file(p, NULL);
    if (!ini) return false;
    char *save = NULL;
    for (char *line = strtok_r(ini, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        pl_trim_inplace(line);
        if (!line[0] || line[0] == '#' || line[0] == '[') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        pl_trim_inplace(k); pl_trim_inplace(v);
        double d = atof(v);
        if (!strcmp(k, "study")) e->study = word_of(ENG_STUDY_WORD, ES__N, v, ES_COMBUSTION);
        else if (!strcmp(k, "bore")) e->bore = d;
        else if (!strcmp(k, "stroke")) e->stroke = d;
        else if (!strcmp(k, "rod")) e->rod = d;
        else if (!strcmp(k, "compression_ratio")) e->cr = d;
        else if (!strcmp(k, "crown")) e->crown = word_of(ENG_CROWN_WORD, ECROWN__N, v, ECROWN_FLAT);
        else if (!strcmp(k, "bowl_diameter")) e->bowlDia = d;
        else if (!strcmp(k, "bowl_depth")) e->bowlDepth = d;
        else if (!strcmp(k, "mesh")) e->mesh = word_of(ENG_MESH_WORD, EMESH__N, v, EMESH_2D);
        else if (!strcmp(k, "cell_size")) e->cell = d;
        else if (!strcmp(k, "rpm")) e->rpm = d;
        else if (!strcmp(k, "ivc")) e->ivc = d;
        else if (!strcmp(k, "evo")) e->evo = d;
        else if (!strcmp(k, "start")) e->start = d;
        else if (!strcmp(k, "end")) e->end = d;
        else if (!strcmp(k, "pressure_ivc")) e->pIvc = d;
        else if (!strcmp(k, "temperature_ivc")) e->tIvc = d;
        else if (!strcmp(k, "polytropic_k")) e->k = d;
        else if (!strcmp(k, "fuel")) { for (int f = 0; f < FUEL__N; f++) if (!strcasecmp(FUELS[f].word, v)) e->fuel = f; }
        else if (!strcmp(k, "phi")) e->phi = d;
        else if (!strcmp(k, "residual")) e->residual = d;
        else if (!strcmp(k, "af_stoich")) e->afSt = strcmp(v, "auto") ? d : 0;
        else if (!strcmp(k, "lhv")) e->lhv = strcmp(v, "auto") ? d : 0;
        else if (!strcmp(k, "spark")) e->spark = d;
        else if (!strcmp(k, "spark_depth")) e->sparkDepth = d;
        else if (!strcmp(k, "burn_duration")) e->burnDeg = d;
        else if (!strcmp(k, "wiebe_a")) e->wiebeA = d;
        else if (!strcmp(k, "wiebe_m")) e->wiebeM = d;
        else if (!strcmp(k, "turbulence")) e->turb = word_of(ENG_TURB_WORD, ETURB__N, v, ETURB_RANS);
        else if (!strcmp(k, "swirl")) e->swirl = d;
        else if (!strcmp(k, "tumble")) e->tumble = d;
        else if (!strcmp(k, "turbulence_intensity")) e->intensity = d;
        else if (!strcmp(k, "turbulence_length")) e->length = d;
        else if (!strcmp(k, "t_head")) e->tHead = d;
        else if (!strcmp(k, "t_liner")) e->tLiner = d;
        else if (!strcmp(k, "t_piston")) e->tPiston = d;
    }
    free(ini);
    return true;
}

bool eng_save(const char *casePath, const EngineDef *e)
{
    Str o; str_init(&o);
    str_cat(&o, "# Q-Continuum engine definition (docs/ENGINE_PLAN.md). SI units: m, Pa, K, rpm.\n"
                "# Crank angles in degrees: 0 = firing TDC, negative before it (-10 = 10 deg bTDC).\n"
                "# CFD time t = 0 at `start`; theta = start + 6 rpm t.\n[engine]\n");
    str_catf(&o, "study = %s\n", ENG_STUDY_WORD[e->study]);
    str_cat(&o, "\n[geometry]\n");
    str_catf(&o, "bore = %.8g\nstroke = %.8g\nrod = %.8g\ncompression_ratio = %.8g\ncrown = %s\nbowl_diameter = %.8g\nbowl_depth = %.8g\nmesh = %s\ncell_size = %.8g\n",
             e->bore, e->stroke, e->rod, e->cr, ENG_CROWN_WORD[e->crown], e->bowlDia, e->bowlDepth, ENG_MESH_WORD[e->mesh], e->cell);
    str_cat(&o, "\n[operating]\n");
    str_catf(&o, "rpm = %.8g\nivc = %.8g\nevo = %.8g\nstart = %.8g\nend = %.8g\npressure_ivc = %.8g\ntemperature_ivc = %.8g\npolytropic_k = %.8g\n",
             e->rpm, e->ivc, e->evo, e->start, e->end, e->pIvc, e->tIvc, e->k);
    str_cat(&o, "\n[mixture]\n");
    str_catf(&o, "fuel = %s\nphi = %.8g\nresidual = %.8g\n", FUELS[e->fuel].word, e->phi, e->residual);
    if (e->afSt > 0) str_catf(&o, "af_stoich = %.8g\n", e->afSt); else str_cat(&o, "af_stoich = auto\n");
    if (e->lhv > 0) str_catf(&o, "lhv = %.8g\n", e->lhv); else str_cat(&o, "lhv = auto\n");
    str_cat(&o, "\n[ignition]\n");
    str_catf(&o, "spark = %.8g\nspark_depth = %.8g\nburn_duration = %.8g\nwiebe_a = %.8g\nwiebe_m = %.8g\n",
             e->spark, e->sparkDepth, e->burnDeg, e->wiebeA, e->wiebeM);
    str_cat(&o, "\n[flow]\n");
    str_catf(&o, "turbulence = %s\nswirl = %.8g\ntumble = %.8g\nturbulence_intensity = %.8g\nturbulence_length = %.8g\n",
             ENG_TURB_WORD[e->turb], e->swirl, e->tumble, e->intensity, e->length);
    str_cat(&o, "\n[walls]\n");
    str_catf(&o, "t_head = %.8g\nt_liner = %.8g\nt_piston = %.8g\n", e->tHead, e->tLiner, e->tPiston);
    char p[PL_PATH]; eng_ini_path(casePath, p, sizeof p);
    bool ok = pl_write_file(p, o.s, o.len);
    str_free(&o);
    return ok;
}

/* ---------------- geometry and kinematics ---------------- */
double eng_area(const EngineDef *e) { return M_PI * e->bore * e->bore / 4; }
double eng_vd(const EngineDef *e) { return eng_area(e) * e->stroke; }
double eng_vc(const EngineDef *e) { return e->cr > 1 ? eng_vd(e) / (e->cr - 1) : 0; }
double eng_bowl_volume(const EngineDef *e) { return e->crown == ECROWN_BOWL ? M_PI * e->bowlDia * e->bowlDia / 4 * e->bowlDepth : 0; }
double eng_clearance(const EngineDef *e) { return (eng_vc(e) - eng_bowl_volume(e)) / eng_area(e); }

/* x(theta) = a (1 - cos t) + L - sqrt(L^2 - a^2 sin^2 t), a = S/2 (Heywood eq. 2.5, measured from TDC) */
double eng_travel(const EngineDef *e, double theta)
{
    double a = e->stroke / 2, L = e->rod, t = theta * M_PI / 180, s = sin(t);
    double r = L * L - a * a * s * s;
    return a * (1 - cos(t)) + L - sqrt(r > 0 ? r : 0);
}
double eng_volume(const EngineDef *e, double theta) { return eng_vc(e) + eng_area(e) * eng_travel(e, theta); }
double eng_omega(const EngineDef *e) { return 2 * M_PI * e->rpm / 60; }
double eng_mean_speed(const EngineDef *e) { return 2 * e->stroke * e->rpm / 60; }

/* dx/dt and d2x/dt2 at constant crank speed w: dx/dt = w dx/dt', with
   dx/dt' = a s (1 + a c / R),  d2x/dt'2 = a c + a^2 (c^2 - s^2) / R + a^4 s^2 c^2 / R^3,  R = sqrt(L^2 - a^2 s^2) */
double eng_piston_speed(const EngineDef *e, double theta)
{
    double a = e->stroke / 2, L = e->rod, t = theta * M_PI / 180, s = sin(t), c = cos(t);
    double R = sqrt(fmax(L * L - a * a * s * s, 1e-30));
    return eng_omega(e) * a * s * (1 + a * c / R);
}
double eng_piston_accel(const EngineDef *e, double theta)
{
    double a = e->stroke / 2, L = e->rod, t = theta * M_PI / 180, s = sin(t), c = cos(t);
    double R = sqrt(fmax(L * L - a * a * s * s, 1e-30)), w = eng_omega(e);
    return w * w * (a * c + a * a * (c * c - s * s) / R + pow(a, 4) * s * s * c * c / (R * R * R));
}
double eng_time_of(const EngineDef *e, double theta) { return e->rpm > 0 ? (theta - e->start) / (6 * e->rpm) : 0; }
double eng_theta_of(const EngineDef *e, double t) { return e->start + 6 * e->rpm * t; }

/* ---------------- mixture ---------------- */
void eng_mixture(const EngineDef *e, EngMixture *m)
{
    const EngFuelInfo *f = eng_fuel(e->fuel);
    double a = f->c + f->h / 4 - f->o / 2;                   /* kmol O2 per kmol fuel, stoichiometric */
    memset(m, 0, sizeof *m);
    m->afSt = e->afSt > 0 ? e->afSt : a * ENG_AIR_N * ENG_M_AIR / f->molW;
    m->af = e->phi > 0 ? m->afSt / e->phi : 1e30;
    m->fuelFrac = 1 / (1 + m->af);
    double nf = e->phi / a;                                  /* kmol fuel per kmol O2 */
    m->xFuel = nf / (nf + ENG_AIR_N);
    m->molW = m->xFuel * f->molW + (1 - m->xFuel) * ENG_M_AIR;
    m->R = 8314.46261815324 / m->molW;
    m->cv = e->k > 1 ? m->R / (e->k - 1) : 0;
    m->cp = m->cv + m->R;
    m->lhv = e->lhv > 0 ? e->lhv : f->lhv;
    /* rich: only the fuel the oxygen can burn releases heat; residuals dilute the charge */
    m->qIn = (1 - e->residual) * m->fuelFrac * m->lhv * (e->phi > 1 ? 1 / e->phi : 1);
}

/* ---------------- cycles ---------------- */
void eng_otto(const EngineDef *e, EngOtto *o)
{
    EngMixture m; eng_mixture(e, &m);
    memset(o, 0, sizeof *o);
    double r = e->cr, k = e->k;
    o->qIn = m.qIn;
    o->T[1] = e->tIvc; o->p[1] = e->pIvc;
    o->T[2] = o->T[1] * pow(r, k - 1); o->p[2] = o->p[1] * pow(r, k);
    o->T[3] = o->T[2] + m.qIn / m.cv;  o->p[3] = o->p[2] * o->T[3] / o->T[2];
    o->T[4] = o->T[3] / pow(r, k - 1); o->p[4] = o->p[3] / pow(r, k);
    o->eta = 1 - pow(r, 1 - k);
    o->mass = e->pIvc * (eng_vc(e) + eng_vd(e)) / (m.R * e->tIvc);
    o->work = o->mass * o->eta * m.qIn;
    o->imep = eng_vd(e) > 0 ? o->work / eng_vd(e) : 0;
}

void eng_motored(const EngineDef *e, double theta, double *T, double *p)
{
    if (theta < e->ivc || theta > e->evo) { *T = e->tIvc; *p = e->pIvc; return; }
    double r = eng_volume(e, e->ivc) / eng_volume(e, theta);
    *p = e->pIvc * pow(r, e->k);
    *T = e->tIvc * pow(r, e->k - 1);
}

double eng_wiebe(const EngineDef *e, double theta)
{
    if (theta <= e->spark || e->burnDeg <= 0) return theta > e->spark ? 1 : 0;
    return 1 - exp(-e->wiebeA * pow((theta - e->spark) / e->burnDeg, e->wiebeM + 1));
}

static double wiebe_rate(const EngineDef *e, double theta)   /* d xb / d theta, 1/deg */
{
    if (theta <= e->spark || e->burnDeg <= 0) return 0;
    double u = (theta - e->spark) / e->burnDeg;
    return e->wiebeA * (e->wiebeM + 1) / e->burnDeg * pow(u, e->wiebeM) * exp(-e->wiebeA * pow(u, e->wiebeM + 1));
}

static double wiebe_at(const EngineDef *e, double x)          /* theta where xb = x */
{
    return e->spark + e->burnDeg * pow(-log(1 - x) / e->wiebeA, 1 / (e->wiebeM + 1));
}

/* First law for a closed, adiabatic, ideal-gas charge with constant k: dp = ((k - 1) dQ - k p dV) / V. Integrated by
   Strang splitting: half a step of exact isentropic compression, the step's heat at constant volume
   (dp = (k - 1) dQ / V), the other half step isentropic. Exact for pure compression and for an instant burn, second
   order in between. */
void eng_cycle(const EngineDef *e, double step, EngCycle *c)
{
    EngMixture m; eng_mixture(e, &m);
    memset(c, 0, sizeof *c);
    if (step <= 0) step = 0.05;
    int nsub = (int)ceil(1.0 / step);
    double h = 1.0 / nsub, k = e->k;
    double span = e->evo - e->ivc;
    int nDeg = (int)floor(span + 1e-9);
    if (nDeg < 0) return;
    if (nDeg > ENG_CYCLE_MAX - 1) nDeg = ENG_CYCLE_MAX - 1;
    double V = eng_volume(e, e->ivc);
    c->mass = e->pIvc * V / (m.R * e->tIvc);
    c->qTotal = e->study == ES_MOTORED ? 0 : c->mass * m.qIn;     /* motored: no ignition */
    double p = e->pIvc, th = e->ivc, work = 0;
    c->pMax = p; c->thetaPMax = th; c->tMax = e->tIvc; c->thetaTMax = th;
    for (int j = 0; j <= nDeg; j++) {
        if (j > 0) for (int s = 0; s < nsub; s++) {
            double th2 = th + h, Vm = eng_volume(e, th + h / 2), V2 = eng_volume(e, th2);
            double p0 = p;
            p *= pow(V / Vm, k);                                               /* half step, isentropic */
            p += (k - 1) * c->qTotal * (eng_wiebe(e, th2) - eng_wiebe(e, th)) / Vm;   /* heat at Vm */
            double pm = p;
            p *= pow(Vm / V2, k);                                              /* half step, isentropic */
            work += 0.5 * (p0 + pm) * (Vm - V) + 0.5 * (pm + p) * (V2 - Vm);
            th = th2; V = V2;
            double T = p * V / (c->mass * m.R);
            if (p > c->pMax) { c->pMax = p; c->thetaPMax = th; }
            if (T > c->tMax) { c->tMax = T; c->thetaTMax = th; }
        }
        th = e->ivc + j;            /* keep the samples on whole degrees despite rounding */
        c->theta[j] = th; c->V[j] = V; c->p[j] = p; c->T[j] = p * V / (c->mass * m.R);
        c->xb[j] = eng_wiebe(e, th); c->hrr[j] = c->qTotal * wiebe_rate(e, th);
    }
    c->n = nDeg + 1;
    c->imep = eng_vd(e) > 0 ? work / eng_vd(e) : 0;
    c->ca10 = wiebe_at(e, 0.1); c->ca50 = wiebe_at(e, 0.5); c->ca90 = wiebe_at(e, 0.9);
}

/* ---------------- checks and summary ---------------- */
static void line(char *out, int cap, int *len, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void line(char *out, int cap, int *len, const char *fmt, ...)
{
    if (*len >= cap - 1) return;
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(out + *len, cap - *len, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    *len += n < cap - *len ? n : cap - *len - 1;
    if (*len < cap - 1) { out[(*len)++] = '\n'; out[*len] = 0; }
}

int eng_check(const EngineDef *e, char *out, int cap, int *notes)
{
    int n = 0, nn = 0, len = 0;
    out[0] = 0;
#define BAD(...) do { line(out, cap, &len, __VA_ARGS__); n++; } while (0)
#define NOTE(...) do { line(out, cap, &len, "Note: " __VA_ARGS__); nn++; } while (0)
    bool geom = e->bore > 0 && e->stroke > 0 && e->rod > 0 && e->cr > 1;
    if (e->bore <= 0) BAD("The bore must be more than 0.");
    if (e->stroke <= 0) BAD("The stroke must be more than 0.");
    if (e->rod <= e->stroke / 2) { BAD("The connecting rod (%.1f mm) must be longer than the crank radius, half the stroke (%.1f mm).", e->rod * 1e3, e->stroke * 500); geom = false; }
    if (e->cr <= 1) BAD("The compression ratio must be more than 1.");
    else if (e->cr > 40) BAD("A compression ratio of %.3g is past any real engine (diesels reach about 23).", e->cr);
    if (e->rpm <= 0) BAD("The engine speed must be more than 0 rpm.");
    if (e->pIvc <= 0 || e->tIvc <= 0) BAD("The pressure and temperature at inlet valve closing must be more than 0 (absolute: Pa and K).");
    if (e->k <= 1 || e->k > 1.67) BAD("The polytropic exponent k must be between 1 and 1.67 (about 1.3 to 1.4 for engine gases).");
    if (e->phi <= 0) BAD("The equivalence ratio must be more than 0.");
    if (e->residual < 0 || e->residual >= 0.5) BAD("The residual gas fraction must be from 0 to 0.5.");
    if (e->ivc >= e->evo) BAD("The inlet valve must close (%.0f deg) before the exhaust valve opens (%.0f deg).", e->ivc, e->evo);
    if (e->ivc < -360 || e->evo > 360) BAD("IVC and EVO must lie in the cycle, -360 to +360 deg.");
    if (e->start >= e->end) BAD("The crank window must end after it starts.");
    else if (e->study != ES_PORT_FLOW && e->study != ES_FLAME_SPEED && (e->start < e->ivc - 1e-9 || e->end > e->evo + 1e-9))
        BAD("The crank window (%.0f to %.0f deg) must lie between IVC (%.0f) and EVO (%.0f): the valves aren't modelled, so the cylinder must stay closed.",
            e->start, e->end, e->ivc, e->evo);
    if (e->crown == ECROWN_BOWL) {
        if (e->bowlDia <= 0 || e->bowlDepth <= 0) BAD("The bowl needs a diameter and a depth (or choose a flat crown).");
        else if (e->bowlDia >= e->bore) BAD("The bowl (%.1f mm) must be narrower than the bore (%.1f mm).", e->bowlDia * 1e3, e->bore * 1e3);
    }
    if (geom) {
        double h = eng_clearance(e);
        if (h <= 0) BAD("The bowl (%.1f cc) holds more than the whole clearance volume (%.1f cc): lower the compression ratio or make the bowl smaller.",
                        eng_bowl_volume(e) * 1e6, eng_vc(e) * 1e6);
        else if (h < 0.5e-3) NOTE("The crown comes within %.2f mm of the head at TDC: the gap needs very small cells.", h * 1e3);
        double lam = e->rod / (e->stroke / 2);
        if (lam < 2.5 || lam > 5) NOTE("The rod is %.2f times the crank radius; real engines are 3 to 4.5.", lam);
        if (e->rpm > 0 && eng_mean_speed(e) > 25) NOTE("The mean piston speed is %.1f m/s; production engines stay under about 25 m/s.", eng_mean_speed(e));
        if (e->study == ES_COMBUSTION && h > 0 && e->sparkDepth >= h)
            BAD("The spark (%.1f mm below the head) is inside the piston at TDC: the gap there is %.1f mm.", e->sparkDepth * 1e3, h * 1e3);
    }
    if (e->study == ES_COMBUSTION) {
        if (e->spark < e->start || e->spark >= e->end) BAD("The spark (%.0f deg) must fire inside the crank window (%.0f to %.0f deg).", e->spark, e->start, e->end);
        if (e->burnDeg <= 0) BAD("The burn duration must be more than 0 deg.");
        if (e->wiebeA <= 0 || e->wiebeM <= -1) BAD("The Wiebe constants need a > 0 and m > -1 (5 and 2 are usual).");
    }
    const EngFuelInfo *f = eng_fuel(e->fuel);
    if (e->phi > 0 && (e->phi < f->phiLean || e->phi > f->phiRich))
        NOTE("phi %.2f is outside %s's flammability limits (%.2f to %.2f at 1 atm): it may not burn.", e->phi, f->name, f->phiLean, f->phiRich);
#undef BAD
#undef NOTE
    if (notes) *notes = nn;
    return n;
}

void eng_summary(const EngineDef *e, char *out, int cap)
{
    EngMixture m; eng_mixture(e, &m);
    EngOtto o; eng_otto(e, &o);
    EngCycle *c = malloc(sizeof *c);
    int len = 0;
    out[0] = 0;
    line(out, cap, &len, "## Engine: %s", ENG_STUDY_NAME[e->study]);
    line(out, cap, &len, "- Bore x stroke %.1f x %.1f mm, rod %.1f mm, CR %.3g: swept %.1f cc, clearance %.2f cc, crown %.2f mm from the head at TDC",
         e->bore * 1e3, e->stroke * 1e3, e->rod * 1e3, e->cr, eng_vd(e) * 1e6, eng_vc(e) * 1e6, eng_clearance(e) * 1e3);
    line(out, cap, &len, "- %.0f rpm: %.4g deg per ms, mean piston speed %.2f m/s, peak piston acceleration %.0f m/s2 (TDC)",
         e->rpm, 6 * e->rpm / 1e3, eng_mean_speed(e), eng_piston_accel(e, 0));
    line(out, cap, &len, "- %s at phi %.2f: A/F %.2f (stoichiometric %.2f), mixture %.2f kg/kmol, R %.1f J/kg K, %.0f kJ per kg of charge",
         eng_fuel(e->fuel)->name, e->phi, m.af, m.afSt, m.molW, m.R, m.qIn / 1e3);
    line(out, cap, &len, "- Ideal Otto (k %.3g): %.0f K, %.2f bar after compression; %.0f K, %.1f bar after burning; efficiency %.1f %%, IMEP %.2f bar",
         e->k, o.T[2], o.p[2] / 1e5, o.T[3], o.p[3] / 1e5, o.eta * 100, o.imep / 1e5);
    if (c) {
        eng_cycle(e, 0.05, c);
        double Tm, pm; eng_motored(e, 0, &Tm, &pm);
        line(out, cap, &len, "- Motored at TDC: %.1f bar, %.0f K", pm / 1e5, Tm);
        if (e->study == ES_COMBUSTION || e->study == ES_KNOCK || e->study == ES_WALL_HEAT)
            line(out, cap, &len, "- Wiebe burn from %.0f deg over %.0f deg (adiabatic, constant k: real peaks are lower): peak %.1f bar at %+.1f deg, peak %.0f K; CA10/50/90 %+.1f / %+.1f / %+.1f deg; gross IMEP %.2f bar",
                 e->spark, e->burnDeg, c->pMax / 1e5, c->thetaPMax, c->tMax, c->ca10, c->ca50, c->ca90, c->imep / 1e5);
        free(c);
    }
}
