/* test_engine.c -- the engine core (engine.c, docs/ENGINE_PLAN.md E0) against hand calculations:
 * test_engine <scratch dir>. The working for every number is in docs/ENGINE_GUIDE.md ("Hand checks: the engine core"). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"
#include "pl_util.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)
static bool near(double a, double b, double rel) { return fabs(a - b) <= rel * fmax(fabs(b), 1e-300); }

static EngCycle cyc;

int main(int argc, char **argv)
{
    EngineDef e; eng_defaults(&e);   /* 86 x 86 mm, rod 143.5 mm, CR 10.5, 2000 rpm */

    /* ---- geometry: A = pi 0.086^2 / 4, Vd = A S, Vc = Vd / (CR - 1) ---- */
    CHECK(near(eng_area(&e), 5.808804816e-3, 1e-9), "area %g", eng_area(&e));
    CHECK(near(eng_vd(&e), 4.995572142e-4, 1e-9), "Vd %g", eng_vd(&e));
    CHECK(near(eng_vc(&e), 5.258496992e-5, 1e-9), "Vc %g", eng_vc(&e));
    CHECK(near(eng_volume(&e, 180) / eng_volume(&e, 0), 10.5, 1e-12), "V(BDC)/V(TDC) = CR");
    CHECK(near(eng_clearance(&e), eng_vc(&e) / eng_area(&e), 1e-12) && near(eng_clearance(&e), 9.0526e-3, 1e-4), "flat crown gap %g", eng_clearance(&e));
    /* ---- slider crank: x(90) = a + L - sqrt(L^2 - a^2); v(90) = w a; a(TDC) = w^2 a (1 + a/L); a(BDC) = w^2 a (a/L - 1) ---- */
    CHECK(fabs(eng_travel(&e, 0)) < 1e-15 && near(eng_travel(&e, 180), 0.086, 1e-12) && near(eng_travel(&e, -180), 0.086, 1e-12), "travel at TDC/BDC");
    CHECK(near(eng_travel(&e, 90), 0.04959401036, 1e-9), "travel(90) %.10g", eng_travel(&e, 90));
    CHECK(near(eng_travel(&e, 90), eng_travel(&e, -90), 1e-12) && near(eng_travel(&e, 30), eng_travel(&e, 390), 1e-9), "symmetric and periodic");
    CHECK(near(eng_omega(&e), 209.4395102, 1e-9) && near(eng_mean_speed(&e), 5.733333333, 1e-9), "w, mean piston speed");
    CHECK(near(eng_piston_speed(&e, 90), 9.005898940, 1e-9), "v(90) %.10g", eng_piston_speed(&e, 90));
    CHECK(near(eng_piston_accel(&e, 0), 2451.391173, 1e-9), "a(TDC) %.10g", eng_piston_accel(&e, 0));
    CHECK(near(eng_piston_accel(&e, 180), -1320.990954, 1e-9), "a(BDC) %.10g", eng_piston_accel(&e, 180));
    CHECK(fabs(eng_piston_speed(&e, 0)) < 1e-12 && eng_piston_speed(&e, -90) < 0, "at rest at TDC, rising before it");
    /* the derivatives against central differences of the travel */
    for (double th = -170; th <= 170; th += 17) {
        double h = 1e-3, dt = h / (6 * e.rpm);
        double v = (eng_travel(&e, th + h) - eng_travel(&e, th - h)) / (2 * dt);
        double acc = (eng_travel(&e, th + h) - 2 * eng_travel(&e, th) + eng_travel(&e, th - h)) / (dt * dt);
        CHECK(fabs(eng_piston_speed(&e, th) - v) < 1e-6 * 10, "v(%g) %g vs %g", th, eng_piston_speed(&e, th), v);
        CHECK(fabs(eng_piston_accel(&e, th) - acc) < 0.05, "a(%g) %g vs %g", th, eng_piston_accel(&e, th), acc);
    }
    /* mean of |v| over a stroke = mean piston speed */
    double sum = 0; int nsum = 0;
    for (double th = 0.005; th < 180; th += 0.01) { sum += eng_piston_speed(&e, th); nsum++; }
    CHECK(near(sum / nsum, eng_mean_speed(&e), 1e-6), "mean of v over a stroke %g", sum / nsum);
    /* ---- crank angle <-> time: 2000 rpm = 12 deg/ms; window starts at -180 ---- */
    CHECK(near(eng_time_of(&e, 0), 0.015, 1e-12) && near(eng_theta_of(&e, 0.015), 0, 1e-9) && eng_time_of(&e, -180) == 0, "time of TDC");
    /* ---- bowl: Vbowl = pi 0.04^2 / 4 * 0.005 = 6.283 cc; gap = (Vc - Vbowl) / A ---- */
    e.crown = ECROWN_BOWL;
    CHECK(near(eng_bowl_volume(&e), 6.283185307e-6, 1e-9), "bowl volume");
    CHECK(near(eng_clearance(&e), (5.258496992e-5 - 6.283185307e-6) / 5.808804816e-3, 1e-8), "bowl gap %g", eng_clearance(&e));
    e.crown = ECROWN_FLAT;

    /* ---- mixtures: stoichiometric A/F = (c + h/4) 4.76 * 28.97 / M (Heywood: 15.1, 17.2, 15.7, 34.3) ---- */
    const double afWant[FUEL__N] = { 34.20069444, 17.19094932, 15.63566683, 15.08973046 };
    for (int f = 0; f < FUEL__N; f++) {
        EngineDef g; eng_defaults(&g); g.fuel = f; g.phi = 1;
        EngMixture m; eng_mixture(&g, &m);
        CHECK(near(m.afSt, afWant[f], 1e-8), "%s A/F %.8g", eng_fuel(f)->word, m.afSt);
        CHECK(near(m.qIn, eng_fuel(f)->lhv / (1 + m.afSt), 1e-12), "%s heat per kg of charge", eng_fuel(f)->word);
    }
    {   /* rich: only 1/phi of the fuel burns; residuals dilute */
        EngineDef g; eng_defaults(&g); g.phi = 1.25; g.residual = 0.1;
        EngMixture m; eng_mixture(&g, &m);
        CHECK(near(m.qIn, 0.9 * 44.3e6 / (1 + m.afSt / 1.25) / 1.25, 1e-12), "rich + residual heat %g", m.qIn);
    }

    /* ---- the team's X15 (MATLAB inputs): same mixture R, T2, P2; heat per kg of CHARGE, not per kg of air ---- */
    EngineDef x; eng_preset_x15_h2(&x);
    EngMixture mx; eng_mixture(&x, &mx);
    EngOtto o; eng_otto(&x, &o);
    CHECK(near(mx.molW, 24.29048611, 1e-9) && near(mx.R, 342.2929694, 1e-9), "X15 mixture M %.10g R %.10g", mx.molW, mx.R);
    CHECK(near(o.T[2], 738.3621231, 1e-9) && near(o.p[2], 2325840.688, 1e-9), "X15 T2 %.10g P2 %.10g", o.T[2], o.p[2]);
    CHECK(near(mx.qIn, 1761080.129 * 68.14 / 69.14, 1e-9), "X15 q_in = MATLAB's x AF/(1+AF): %.10g", mx.qIn);
    CHECK(near(o.eta, 0.5936953013, 1e-9), "X15 Otto efficiency %.10g", o.eta);
    /* T3 by hand: cv = R / (k - 1) = 853.6; T3 = T2 + q / cv */
    CHECK(near(o.T[3], 738.3621231 + mx.qIn / (342.2929694 / 0.401), 1e-9) && near(o.p[3], o.p[2] * o.T[3] / o.T[2], 1e-12), "X15 T3 %g", o.T[3]);
    CHECK(near(o.T[4], o.T[3] / pow(9.45, 0.401), 1e-12) && near(o.work, o.mass * o.eta * mx.qIn, 1e-12), "X15 T4, work");

    /* ---- an instant burn at TDC in the single-zone cycle IS the Otto cycle (Strang splitting is exact there) ---- */
    x.spark = 0; x.burnDeg = 0.01;
    eng_cycle(&x, 0.0005, &cyc);
    CHECK(cyc.n == 361 && cyc.theta[0] == -180 && cyc.theta[360] == 180, "one point a degree, IVC to EVO: %d", cyc.n);
    CHECK(near(cyc.p[180], o.p[2] * 1.0, 1e-12) || near(cyc.p[180], o.p[2], 1e-9), "p at TDC before the burn %.10g vs %.10g", cyc.p[180], o.p[2]);
    CHECK(near(cyc.pMax, o.p[3], 2e-4), "peak = Otto p3: %.8g vs %.8g", cyc.pMax, o.p[3]);
    CHECK(near(cyc.tMax, o.T[3], 2e-4), "peak T = Otto T3: %.8g vs %.8g", cyc.tMax, o.T[3]);
    CHECK(near(cyc.p[360], o.p[4], 2e-4) && near(cyc.T[360], o.T[4], 2e-4), "BDC after expansion = Otto 4: %g %g", cyc.p[360], o.p[4]);
    CHECK(near(cyc.imep, o.imep, 1e-3), "gross IMEP = Otto IMEP: %.6g vs %.6g", cyc.imep, o.imep);
    CHECK(near(cyc.mass, o.mass, 1e-12), "trapped mass");

    /* ---- x15_cycle.py (2026-12-06 tools), burn 60 deg from TDC, with its heat per kg of air (lhv scaled to match):
       peak 27.27 bar at +35 deg (whole degrees; its explicit step reads TDC 0.2 % low) ---- */
    eng_preset_x15_h2(&x);
    x.spark = 0; x.burnDeg = 60; x.lhv = 120e6 * (0.5 + 34.07) / 34.07;
    eng_cycle(&x, 0.05, &cyc);
    CHECK(near(cyc.pMax, 2727233.0, 0.01) && fabs(cyc.thetaPMax - 35) <= 1.5, "x15_cycle peak %.6g at %g", cyc.pMax, cyc.thetaPMax);
    CHECK(near(cyc.tMax, 2074.16, 0.01) && fabs(cyc.thetaTMax - 50) <= 1.5, "x15_cycle peak T %.6g at %g", cyc.tMax, cyc.thetaTMax);
    /* heat release adds up: sum of hrr (1 deg rectangles) = Q xb(EVO) */
    double q = 0; for (int i = 0; i < cyc.n; i++) q += cyc.hrr[i];
    CHECK(near(q, cyc.qTotal * eng_wiebe(&x, 180), 2e-3), "sum of HRR %g vs %g", q, cyc.qTotal);

    /* ---- motored: the cycle without a burn is the polytropic curve; p(TDC) = p1 CR^k from BDC ---- */
    eng_defaults(&e); e.study = ES_MOTORED;
    double Tm, pm; eng_motored(&e, 0, &Tm, &pm);
    CHECK(near(pm, 1e5 * pow(10.5, 1.35), 1e-12) && near(Tm, 330 * pow(10.5, 0.35), 1e-12), "motored TDC %g bar %g K", pm / 1e5, Tm);
    eng_motored(&e, -200, &Tm, &pm);
    CHECK(pm == e.pIvc && Tm == e.tIvc, "valves open before IVC");
    eng_cycle(&e, 0.05, &cyc);
    double worst = 0;
    for (int i = 0; i < cyc.n; i++) { eng_motored(&e, cyc.theta[i], &Tm, &pm); worst = fmax(worst, fabs(cyc.p[i] / pm - 1)); }
    CHECK(worst < 1e-9 && fabs(cyc.imep) < 1, "motored cycle on the polytropic curve (%g), no net work (%g Pa)", worst, cyc.imep);
    /* a late IVC traps less: p(TDC) = p1 (V(-140) / Vc)^k */
    e.ivc = -140; e.start = -140;
    eng_motored(&e, 0, &Tm, &pm);
    CHECK(near(pm, 1e5 * pow(eng_volume(&e, -140) / eng_vc(&e), 1.35), 1e-12) && pm < 1e5 * pow(10.5, 1.35), "late IVC");

    /* ---- Wiebe: CA50 = spark + dtheta (ln 2 / a)^(1/(m+1)) = -25 + 50 x 0.51755 = +0.877 ---- */
    eng_defaults(&e);
    eng_cycle(&e, 0.05, &cyc);
    CHECK(near(cyc.ca50, 0.8774705639, 1e-8) && near(eng_wiebe(&e, cyc.ca10), 0.1, 1e-12) && near(eng_wiebe(&e, cyc.ca90), 0.9, 1e-12), "CA10/50/90");
    CHECK(eng_wiebe(&e, -25) == 0 && near(eng_wiebe(&e, 25), 1 - exp(-5), 1e-12), "Wiebe ends");
    {   /* a finite burn peaks between the motored TDC pressure and Otto's p3 (here by hand: 23.9 and 135 bar), after TDC */
        EngOtto od; eng_otto(&e, &od);
        double Tt, pt; eng_motored(&e, 0, &Tt, &pt);
        CHECK(cyc.pMax > pt && cyc.pMax < od.p[3] && near(od.p[3], 135e5, 0.01) && cyc.thetaPMax > 0 && cyc.thetaPMax < 25,
              "default engine peak %.1f bar at %+.1f (motored %.1f, Otto %.1f)", cyc.pMax / 1e5, cyc.thetaPMax, pt / 1e5, od.p[3] / 1e5);
    }

    /* ---- checks ---- */
    char msg[2048]; int notes;
    eng_defaults(&e);
    CHECK(eng_check(&e, msg, sizeof msg, &notes) == 0 && notes == 0, "defaults pass: %s", msg);
    eng_preset_x15_h2(&x);
    CHECK(eng_check(&x, msg, sizeof msg, &notes) == 0 && notes == 0, "X15 passes: %s", msg);
    e.rod = 0.04;
    CHECK(eng_check(&e, msg, sizeof msg, &notes) >= 1 && strstr(msg, "longer than the crank radius"), "short rod: %s", msg);
    eng_defaults(&e); e.crown = ECROWN_BOWL; e.bowlDia = 0.07; e.bowlDepth = 0.02;
    CHECK(eng_check(&e, msg, sizeof msg, &notes) >= 1 && strstr(msg, "holds more than the whole clearance"), "bowl too big: %s", msg);
    eng_defaults(&e); e.start = -200;
    CHECK(eng_check(&e, msg, sizeof msg, &notes) >= 1 && strstr(msg, "must lie between IVC"), "window before IVC: %s", msg);
    eng_defaults(&e); e.spark = -190;
    CHECK(eng_check(&e, msg, sizeof msg, &notes) >= 1 && strstr(msg, "inside the crank window"), "spark outside: %s", msg);
    eng_defaults(&e); e.sparkDepth = 0.012;
    CHECK(eng_check(&e, msg, sizeof msg, &notes) >= 1 && strstr(msg, "inside the piston at TDC"), "spark below the crown: %s", msg);
    eng_defaults(&e); e.fuel = FUEL_CH4; e.phi = 0.4;
    CHECK(eng_check(&e, msg, sizeof msg, &notes) == 0 && notes == 1 && strstr(msg, "flammability"), "lean methane note: %s", msg);
    eng_defaults(&e); e.rpm = 9000;
    CHECK(eng_check(&e, msg, sizeof msg, &notes) == 0 && notes == 1 && strstr(msg, "mean piston speed"), "fast: %s", msg);

    /* ---- engine.ini round trip ---- */
    const char *scratch = argc > 1 ? argv[1] : "/tmp";
    char dir[PL_PATH]; pl_join(dir, sizeof dir, scratch, "engine_ini");
    pl_mkdirs(dir);
    char ini[PL_PATH]; eng_ini_path(dir, ini, sizeof ini); remove(ini);
    CHECK(!eng_exists(dir) && !eng_load(dir, &e) && e.bore == 0.086, "no engine.ini: defaults");
    eng_preset_x15_h2(&x); x.crown = ECROWN_BOWL; x.mesh = EMESH_3D; x.turb = ETURB_LES; x.study = ES_KNOCK; x.swirl = 1.8; x.residual = 0.05;
    CHECK(eng_save(dir, &x) && eng_exists(dir), "save");
    EngineDef y; eng_load(dir, &y);
    CHECK(!memcmp(&x, &y, sizeof x), "round trip keeps every value");
    eng_defaults(&x);
    CHECK(eng_save(dir, &x) && eng_load(dir, &y) && y.afSt == 0 && y.lhv == 0, "auto A/F and LHV stay auto");
    char *txt = pl_read_file(ini, NULL);
    CHECK(txt && strstr(txt, "af_stoich = auto") && strstr(txt, "fuel = c8h18") && strstr(txt, "[geometry]"), "readable ini");
    free(txt);

    /* ---- summary ---- */
    char sm[4096]; eng_preset_x15_h2(&x); eng_summary(&x, sm, sizeof sm);
    CHECK(strstr(sm, "137.0 x 169.0 mm") && strstr(sm, "Hydrogen") && strstr(sm, "Ideal Otto") && strstr(sm, "CA10/50/90"), "summary:\n%s", sm);
    if (argc > 2) printf("%s", sm);

    if (fails) { printf("%d failures\n", fails); return 1; }
    printf("ok (0 failures)\n");
    return 0;
}
