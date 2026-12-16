/* test_wallyplus.c -- the first cell for a y+ from the case's openings (wallyplus.h), against hand-worked numbers
   (docs/CALCULATORS.md, "y+ from the part's openings") */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "wallyplus.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b, rel, what) CHECK(fabs((double)(a) - (double)(b)) <= (rel) * fabs((double)(b)), "%s: %.6g, expected %.6g", what, (double)(a), (double)(b))

int main(int argc, char **argv)
{
    /* Fanning Cf: laminar 16/Re; turbulent Haaland smooth, within 1 % of Blasius (f = 0.316 Re^-1/4) at Re 1e5 */
    NEAR(wp_pipe_cf(1000), 0.016, 1e-9, "laminar Cf at Re 1000");
    NEAR(wp_pipe_cf(1e5), 0.316 * pow(1e5, -0.25) / 4, 0.01, "Haaland smooth against Blasius at Re 1e5");

    /* an intake: one round inlet, 50 mm at 20 m/s, four round outlets of 40 mm; air, nu 1.5e-5, resolved, y+ 1.
       Inlet: Re 66 667, Haaland a = -1.8 log10(6.9 / 66667) = 7.173, f = 0.019435, Cf = 0.004859, u_tau = 0.9858,
       first cell 2 nu / u_tau = 30.43 um. Outlets: Q = 20 x 1.9635e-3 = 0.03927 m³/s over 5.0265e-3 m² = 7.8125 m/s,
       Re 20 833, Cf = 0.006372, u_tau = 0.44098: y+ there 0.5 x 30.43e-6 x 0.44098 / 1.5e-5 = 0.447 */
    WpIn in; memset(&in, 0, sizeof in);
    in.internal = true; in.nu = 1.5e-5; in.yplus = 1; in.resolved = true;
    in.port[in.n++] = (WpPort){ "inlet", WP_INLET, M_PI * 0.025 * 0.025, M_PI * 0.05, 0, 20 };
    for (int k = 0; k < 4; k++) in.port[in.n++] = (WpPort){ "outlet", WP_OUTLET, M_PI * 0.02 * 0.02, M_PI * 0.04, 0, 0 };
    WpOut o;
    CHECK(wp_design(&in, &o), "intake: no design");
    CHECK(o.gov == 0, "intake: the inlet governs (gov %d)", o.gov);
    NEAR(o.Q, 0.03927, 1e-3, "intake: volume flow");
    NEAR(o.p[1].U, 7.8125, 1e-3, "intake: outlet speed");
    NEAR(o.p[0].utau, 0.9858, 2e-3, "intake: inlet u_tau");
    NEAR(o.h1, 30.43e-6, 3e-3, "intake: first cell");
    NEAR(o.p[1].yp, 0.447, 5e-3, "intake: outlets' y+");
    NEAR(o.ypMax, 1, 1e-9, "intake: greatest y+ is the target");
    /* 4 A / P: a 50 mm square inlet is as wide as the round one */
    in.port[0] = (WpPort){ "inlet", WP_INLET, 0.05 * 0.05, 0.2, 0, 20 };
    wp_design(&in, &o);
    NEAR(o.p[0].D, 0.05, 1e-9, "square inlet: hydraulic diameter");
    /* outlets narrower than the inlet: the fast outlets govern. One 20 mm outlet takes the 50 mm inlet's flow: 125 m/s */
    in.port[0] = (WpPort){ "inlet", WP_INLET, M_PI * 0.025 * 0.025, M_PI * 0.05, 0, 20 };
    in.n = 2; in.port[1] = (WpPort){ "nozzle", WP_OUTLET, M_PI * 0.01 * 0.01, M_PI * 0.02, 0, 0 };
    wp_design(&in, &o);
    CHECK(o.gov == 1, "nozzle: the outlet governs (gov %d)", o.gov);
    NEAR(o.p[1].U, 125, 1e-6, "nozzle: speed");
    CHECK(o.p[0].yp < 1, "nozzle: the inlet's y+ under the target (%g)", o.p[0].yp);
    /* wall functions, y+ 50: the slow outlets (y+ 22 at the inlet's first cell) raise it to keep 30 there */
    in.n = 0; in.resolved = false; in.yplus = 50;
    in.port[in.n++] = (WpPort){ "inlet", WP_INLET, M_PI * 0.025 * 0.025, M_PI * 0.05, 0, 20 };
    for (int k = 0; k < 4; k++) in.port[in.n++] = (WpPort){ "outlet", WP_OUTLET, M_PI * 0.02 * 0.02, M_PI * 0.04, 0, 0 };
    wp_design(&in, &o);
    CHECK(o.raised, "functions: raised for the slow outlets");
    NEAR(o.ypMin, 30, 1e-6, "functions: least y+");
    NEAR(o.ypMax, 30 * 0.9858 / 0.44098, 5e-3, "functions: greatest y+");
    /* external: the plate, as sim_wall_spacing: L 1 m at 10 m/s, Re 666 667, Cf 0.026 Re^-1/7 = 0.003828,
       u_tau 0.4375, y+ 1 at 68.57 um */
    WpIn ex; memset(&ex, 0, sizeof ex);
    ex.L = 1; ex.U = 10; ex.nu = 1.5e-5; ex.yplus = 1; ex.resolved = true;
    CHECK(wp_design(&ex, &o), "plate: no design");
    NEAR(o.h1, 68.57e-6, 3e-3, "plate: first cell");
    /* nothing to go on */
    WpIn none; memset(&none, 0, sizeof none); none.internal = true; none.nu = 1.5e-5; none.yplus = 1;
    CHECK(!wp_design(&none, &o), "no openings: no design");

    /* a run's y+ */
    NEAR(wp_rescale(1e-4, 10, 30, 1, true), 1e-5, 1e-9, "resolved: mean 10 to 1");
    NEAR(wp_rescale(1e-4, 1.2, 12, 1, true), 1e-4 * 5 / 12, 1e-9, "resolved: the greatest held to 5");
    NEAR(wp_rescale(1e-4, 10, 30, 50, false), 5e-4, 1e-9, "functions: mean 10 to 50");
    NEAR(wp_rescale(1e-4, 100, 2000, 50, false), 0.3e-4, 1e-9, "functions: the greatest over 300, the mean kept at 30");
    CHECK(wp_rescale(1e-4, 0, 0, 1, true) == 0, "nothing measured");

    /* what a run taught: u_tau = 2 y+ nu / h on each wall, over the opening's. nu 1.5e-5, h 1e-4, y+ 2 -> 0.6 m/s */
    WpCal cal; memset(&cal, 0, sizeof cal); cal.geo = 123.456;
    CHECK(wp_learn(&cal, "wall_1", 2, 5, 1e-4, 1.5e-5, 0.5) && wp_learn(&cal, "wall 2", 1, 3, 1e-4, 1.5e-5, 0.5), "learnt");
    NEAR(wp_wall_k(&cal, "wall_1"), 1.2, 1e-9, "wall_1's ratio"); NEAR(wp_wall_k(&cal, "wall 2"), 0.6, 1e-9, "wall 2's");
    NEAR(wp_wall_k(&cal, "other"), 1.2, 1e-9, "a wall never measured: the greatest"); CHECK(wp_wall_k(NULL, "x") == 1, "none: 1");
    CHECK(!wp_learn(&cal, "bad", 0, 0, 1e-4, 1.5e-5, 0.5) && !wp_learn(&cal, "bad", 1, 1, 0, 1.5e-5, 0.5) && cal.n == 2, "nothing to learn from");
    if (argc > 1) {
        WpCal in2; char cs[1024]; snprintf(cs, sizeof cs, "%s/wallyplus", argv[1]);
        CHECK(wp_cal_save(cs, &cal) && wp_cal_load(cs, 123.456, &in2) && in2.n == 2, "kept and read back");
        NEAR(wp_wall_k(&in2, "wall 2"), 0.6, 1e-5, "a name with a space read back");
        CHECK(!wp_cal_load(cs, 99, &in2), "another part's isn't used");
    }
    /* one first cell for walls of 0.6 (9/10 of the area) and 0.3 m/s: mean 0.57 -> h = 2 x 1.5e-5 / 0.57 */
    double ut[3] = { 0.6, 0.3, 6 }, ar[3] = { 9, 1, 0 };
    NEAR(wp_first_cell(ut, ar, 2, 1.5e-5, 1, true), 3e-5 / 0.57, 1e-9, "the mean at the target");
    ut[1] = 6;                                             /* mean 1.14; the wall at 6 m/s would get 5.3: held to 2 */
    NEAR(wp_first_cell(ut, ar, 2, 1.5e-5, 1, true), 1e-5, 1e-9, "no wall over twice it");
    ut[1] = 0.1;                                           /* wall functions: the slow wall kept at 30 */
    NEAR(wp_first_cell(ut, ar, 2, 1.5e-5, 50, false), 60 * 1.5e-5 / 0.1, 1e-9, "the slowest in the log layer");
    CHECK(wp_first_cell(ut, ar, 0, 1.5e-5, 1, true) == 0, "no walls");
    if (fails) { printf("%d failed\n", fails); return 1; }
    printf("ok\n");
    return 0;
}
