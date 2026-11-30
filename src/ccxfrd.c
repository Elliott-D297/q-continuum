/* ccxfrd.c -- see ccxfrd.h. The .frd's layout (CalculiX 2.21, short format): "    2C" the nodes, "    3C" the elements, then
 * per result block a "  100C" line (the set number, the value, the node count, the analysis type, the step or mode number),
 * " -4  NAME  ncomp" and " -5" component lines, " -1" a node's values (id in columns 4-13, 12 columns a value from 14),
 * " -3" the block's end. Blocks with the same 100C line are one frame. */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ccxfrd.h"

const CcxFieldInfo CCX_FIELD[FF__N] = {
    { "Displacement", "DISP", "mm", 3 },
    { "Von Mises stress", "STRESS", "MPa", 1 },
    { "Max principal stress", "STRESS", "MPa", 1 },
    { "Mid principal stress", "STRESS", "MPa", 1 },
    { "Min principal stress", "STRESS", "MPa", 1 },
    { "Tresca stress", "STRESS", "MPa", 1 },
    { "Stress xx", "STRESS", "MPa", 1 }, { "Stress yy", "STRESS", "MPa", 1 }, { "Stress zz", "STRESS", "MPa", 1 },
    { "Stress xy", "STRESS", "MPa", 1 }, { "Stress yz", "STRESS", "MPa", 1 }, { "Stress zx", "STRESS", "MPa", 1 },
    { "Safety factor (yield)", "STRESS", "", 1 },
    { "Equivalent strain", "TOSTRAIN", "", 1 },
    { "Max principal strain", "TOSTRAIN", "", 1 },
    { "Plastic strain (PEEQ)", "PE", "", 1 },
    { "Temperature", "NDTEMP", "K", 1 },
    { "Heat flux", "FLUX", "kW/m²", 3 },
    { "Reaction force", "FORC", "N", 3 },
};

static int fint(const char *l, int col, int w)
{
    char b[16]; int n = (int)strlen(l);
    if (col >= n) return 0;
    if (w > 15) w = 15;
    memcpy(b, l + col, (size_t)w); b[w] = 0;
    return atoi(b);
}
static double fval(const char *l, int col)
{
    char b[16]; int n = (int)strlen(l);
    if (col >= n) return NAN;
    memcpy(b, l + col, 12); b[12] = 0;
    char *e; double v = strtod(b, &e);
    return e == b ? NAN : v;
}

void ccx_frd_index_free(CcxFrdIndex *x) { free(x->f); memset(x, 0, sizeof *x); }

bool ccx_frd_index(const char *path, CcxFrdIndex *x)
{
    memset(x, 0, sizeof *x);
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char line[512], last100[128] = "";
    int cap = 0; bool inNodes = false, newFrame = false;
    double val = 0; int type = 0, num = 0;
    for (;;) {
        long off = ftell(fp);
        if (!fgets(line, sizeof line, fp)) break;
        if (!strncmp(line, "    2C", 6)) { inNodes = true; continue; }
        if (inNodes) {
            if (!strncmp(line, " -1", 3)) { int id = fint(line, 3, 10); x->nNodes++; if (id > x->maxId) x->maxId = id; continue; }
            if (!strncmp(line, " -3", 3)) { inNodes = false; continue; }
        }
        if (!strncmp(line, "  100C", 6)) {
            char key[128]; size_t L = strcspn(line, "\r\n"); if (L > sizeof key - 1) L = sizeof key - 1;
            memcpy(key, line, L); key[L] = 0;
            newFrame = strcmp(key, last100) != 0;
            memcpy(last100, key, L + 1);
            /* "  100CL  101 834.9199859        1025                     2    1MODAL      1": value, nodes, type, number */
            char t0[16]; int set = 0, nn = 0;
            if (sscanf(line, "%15s %d %lf %d %d %d", t0, &set, &val, &nn, &type, &num) < 5) { type = 0; num = 0; }
            continue;
        }
        if (!strncmp(line, " -4", 3)) {
            if (newFrame || !x->nFrames) {
                if (x->nFrames == cap) {
                    int nc = cap ? cap * 2 : 64;
                    CcxFrame *nf = realloc(x->f, sizeof *nf * (size_t)nc);
                    if (!nf) { fclose(fp); ccx_frd_index_free(x); return false; }
                    x->f = nf; cap = nc;
                }
                CcxFrame *f = &x->f[x->nFrames++];
                memset(f, 0, sizeof *f);
                f->value = val; f->type = type; f->num = num;
                newFrame = false;
            }
            CcxFrame *f = &x->f[x->nFrames - 1];
            if (f->nb < CCX_FRD_BLOCKS) {
                CcxFrdBlock *b = &f->b[f->nb++];
                char nm[16] = ""; int nc = 0;
                sscanf(line + 3, "%15s %d", nm, &nc);
                snprintf(b->name, sizeof b->name, "%s", nm);
                b->nc = nc; b->off = off;
            }
        }
    }
    fclose(fp);
    return x->nFrames > 0;
}

const CcxFrdBlock *ccx_frame_block(const CcxFrame *f, const char *name)
{
    for (int i = 0; i < f->nb; i++) if (!strcmp(f->b[i].name, name)) return &f->b[i];
    return NULL;
}

bool ccx_frd_block_read(const char *path, const CcxFrdBlock *b, const int *map, int mapN, int n, int nc, float *out)
{
    for (long i = 0; i < (long)n * nc; i++) out[i] = NAN;
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    if (fseek(fp, b->off, SEEK_SET)) { fclose(fp); return false; }
    char line[512];
    bool any = false;
    while (fgets(line, sizeof line, fp)) {
        if (!strncmp(line, " -3", 3)) break;
        if (strncmp(line, " -1", 3)) continue;
        int id = fint(line, 3, 10);
        if (id < 0 || id >= mapN || map[id] < 0 || map[id] >= n) continue;
        int i = map[id];
        for (int k = 0; k < nc && k < 6; k++) out[(long)i * nc + k] = (float)fval(line, 13 + 12 * k);
        any = true;
    }
    fclose(fp);
    return any;
}

int ccx_field_by_name(const char *name)
{
    for (int k = 0; k < FF__N; k++) if (!strcmp(CCX_FIELD[k].name, name)) return k;
    return -1;
}

int ccx_frame_fields(const CcxFrame *f, double yield, int *out)
{
    int n = 0;
    for (int k = 0; k < FF__N; k++) {
        if (!ccx_frame_block(f, CCX_FIELD[k].block)) continue;
        if (k == FF_SAFETY && !(yield > 0)) continue;
        out[n++] = k;
    }
    return n;
}

/* the eigenvalues of a symmetric 3x3 (the trigonometric solution of the characteristic cubic) */
void ccx_principal(const double s[6], double out[3])
{
    double a = s[0], b = s[1], c = s[2], d = s[3], e = s[4], f = s[5];   /* xx yy zz xy yz zx */
    double p1 = d * d + e * e + f * f;
    if (p1 < 1e-30 * (a * a + b * b + c * c + 1e-300)) {
        double v[3] = { a, b, c };
        for (int i = 0; i < 3; i++) for (int j = i + 1; j < 3; j++) if (v[j] > v[i]) { double t = v[i]; v[i] = v[j]; v[j] = t; }
        memcpy(out, v, sizeof v); return;
    }
    double q = (a + b + c) / 3;
    double p2 = (a - q) * (a - q) + (b - q) * (b - q) + (c - q) * (c - q) + 2 * p1;
    double p = sqrt(p2 / 6);
    double B[6] = { (a - q) / p, (b - q) / p, (c - q) / p, d / p, e / p, f / p };
    double detB = B[0] * (B[1] * B[2] - B[4] * B[4]) - B[3] * (B[3] * B[2] - B[4] * B[5]) + B[5] * (B[3] * B[4] - B[1] * B[5]);
    double r = detB / 2;
    double phi = r <= -1 ? M_PI / 3 : r >= 1 ? 0 : acos(r) / 3;
    out[0] = q + 2 * p * cos(phi);
    out[2] = q + 2 * p * cos(phi + 2 * M_PI / 3);
    out[1] = 3 * q - out[0] - out[2];
}

float *ccx_frame_field(const char *path, const CcxFrame *f, int k, const int *map, int mapN, int n, double yield)
{
    if (k < 0 || k >= FF__N) return NULL;
    const CcxFieldInfo *fi = &CCX_FIELD[k];
    const CcxFrdBlock *b = ccx_frame_block(f, fi->block);
    if (!b) return NULL;
    float *out = malloc(sizeof(float) * (size_t)n * (size_t)fi->nc);
    if (!out) return NULL;
    if (fi->nc == 3 && (k == FF_DISP || k == FF_FLUX || k == FF_RF)) {
        if (!ccx_frd_block_read(path, b, map, mapN, n, 3, out)) { free(out); return NULL; }
        const CcxFrdBlock *bi = k == FF_DISP ? ccx_frame_block(f, "DISPI") : NULL;
        float *im = bi ? malloc(sizeof(float) * (size_t)n * 3) : NULL;
        if (im && ccx_frd_block_read(path, bi, map, mapN, n, 3, im))
            for (long i = 0; i < (long)n * 3; i++) if (!isnan(out[i]) && !isnan(im[i])) out[i] = hypotf(out[i], im[i]);
        free(im);
        return out;
    }
    int bc = k == FF_PEEQ || k == FF_TEMP ? 1 : 6;
    float *raw = bc == 1 ? out : malloc(sizeof(float) * (size_t)n * 6);
    if (!raw || !ccx_frd_block_read(path, b, map, mapN, n, bc, raw)) { if (raw != out) free(raw); free(out); return NULL; }
    if (bc == 1) return out;
    for (long i = 0; i < n; i++) {
        double s[6]; bool nan = false;
        for (int j = 0; j < 6; j++) { s[j] = raw[i * 6 + j]; if (isnan(s[j])) nan = true; }
        if (nan) { out[i] = NAN; continue; }
        double v = NAN;
        if (k == FF_VM || k == FF_SAFETY) {
            double vm = sqrt(0.5 * ((s[0] - s[1]) * (s[0] - s[1]) + (s[1] - s[2]) * (s[1] - s[2]) + (s[2] - s[0]) * (s[2] - s[0])) + 3 * (s[3] * s[3] + s[4] * s[4] + s[5] * s[5]));
            v = k == FF_VM ? vm : vm > 0 ? fmin(20, yield / vm) : 20;
        } else if (k >= FF_S1 && k <= FF_TRESCA) {
            double pr[3]; ccx_principal(s, pr);
            v = k == FF_S1 ? pr[0] : k == FF_S2 ? pr[1] : k == FF_S3 ? pr[2] : pr[0] - pr[2];
        } else if (k >= FF_SXX && k <= FF_SZX) v = s[k - FF_SXX];
        else if (k == FF_EEQ) {                     /* von Mises equivalent strain, sqrt(2/3 e':e'), the shears tensor components */
            double tr = (s[0] + s[1] + s[2]) / 3, d0 = s[0] - tr, d1 = s[1] - tr, d2 = s[2] - tr;
            v = sqrt(2.0 / 3.0 * (d0 * d0 + d1 * d1 + d2 * d2 + 2 * (s[3] * s[3] + s[4] * s[4] + s[5] * s[5])));
        } else if (k == FF_E1) { double pr[3]; ccx_principal(s, pr); v = pr[0]; }
        out[i] = (float)v;
    }
    free(raw);
    return out;
}
