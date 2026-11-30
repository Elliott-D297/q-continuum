/* vizfe.c -- a part study's finite-element mesh in the Visualization engine (improvement plan B6): see vizfe.h */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vizfe.h"
#include "pl_util.h"

/* each element kind's faces by corner (CalculiX's face numbering, so a boundary face's group comes from FeMesh fl) */
static const int TET_F[4][4] = { { 0, 1, 2, -1 }, { 0, 3, 1, -1 }, { 1, 3, 2, -1 }, { 2, 3, 0, -1 } };
static const int HEX_F[6][4] = { { 0, 1, 2, 3 }, { 4, 7, 6, 5 }, { 0, 4, 5, 1 }, { 1, 5, 6, 2 }, { 2, 6, 7, 3 }, { 3, 7, 4, 0 } };
static const int WED_F[5][4] = { { 0, 1, 2, -1 }, { 3, 5, 4, -1 }, { 0, 3, 4, 1 }, { 1, 4, 5, 2 }, { 2, 5, 3, 0 } };
static int faces_of(int ek, const int (**tab)[4])
{
    if (ek == 4 || ek == 10) { *tab = TET_F; return 4; }
    if (ek == 8 || ek == 20) { *tab = HEX_F; return 6; }
    if (ek == 6 || ek == 15) { *tab = WED_F; return 5; }
    return 0;
}
static int corners_of(int ek) { return ek == 4 || ek == 10 ? 4 : ek == 8 || ek == 20 ? 8 : ek == 6 || ek == 15 ? 6 : 0; }

typedef struct { int key[4]; int e, lf; } EFace;
static int cmp_ef(const void *a, const void *b)
{
    const EFace *x = a, *y = b;
    for (int k = 0; k < 4; k++) if (x->key[k] != y->key[k]) return x->key[k] < y->key[k] ? -1 : 1;
    return 0;
}
static void sort4(int *v) { for (int i = 1; i < 4; i++) for (int j = i; j > 0 && v[j] < v[j - 1]; j--) { int t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; } }

bool vz_mesh_fe(VzMesh *m, const FeMesh *fm)
{
    memset(m, 0, sizeof *m);
    long nf = 0;
    for (int e = 0; e < fm->ne; e++) { const int (*t)[4] = TET_F; nf += faces_of(fm->ek[e], &t); }
    EFace *F = malloc(sizeof *F * (size_t)(nf + 1));
    int *grpOf = malloc(sizeof(int) * 6 * (size_t)(fm->ne + 1));
    if (!F || !grpOf) { free(F); free(grpOf); snprintf(m->err, sizeof m->err, "Not enough memory free to show this mesh"); return false; }
    for (long i = 0; i < 6L * fm->ne; i++) grpOf[i] = -1;
    for (int f = 0; f < fm->nf; f++) if (fm->fe[f] >= 0 && fm->fe[f] < fm->ne && fm->fl[f] >= 1 && fm->fl[f] <= 6) grpOf[6 * fm->fe[f] + fm->fl[f] - 1] = fm->fg[f];
    long n = 0;
    for (int e = 0; e < fm->ne; e++) {
        const int (*t)[4] = TET_F; int k = faces_of(fm->ek[e], &t);
        for (int j = 0; j < k; j++) {
            EFace *x = &F[n++];
            for (int c = 0; c < 4; c++) x->key[c] = t[j][c] < 0 ? 0x7fffffff : fm->en[FE_MAXK * e + t[j][c]];
            sort4(x->key);
            x->e = e; x->lf = j;
        }
    }
    qsort(F, (size_t)n, sizeof *F, cmp_ef);
    /* internal faces (two elements), then the boundary by group (the last patch: faces of no group) */
    long nInt = 0, nB = 0;
    for (long i = 0; i < n; ) { if (i + 1 < n && !cmp_ef(&F[i], &F[i + 1])) { nInt++; i += 2; } else { nB++; i++; } }
    int ng = fm->ng < VZ_MAX_PATCHES - 1 ? fm->ng : VZ_MAX_PATCHES - 1;
    long *cnt = calloc((size_t)ng + 2, sizeof(long));
    m->nPoints = fm->n; m->nCells = fm->ne; m->nFaces = nInt + nB; m->nInternal = nInt;
    m->pt = malloc(sizeof(double) * 3 * (size_t)(fm->n + 1));
    m->fOff = malloc(sizeof(long) * (size_t)(m->nFaces + 1));
    m->fIdx = malloc(sizeof(long) * 4 * (size_t)(m->nFaces + 1));
    m->own = malloc(sizeof(long) * (size_t)(m->nFaces + 1));
    m->nei = malloc(sizeof(long) * (size_t)(nInt + 1));
    long *slot = calloc((size_t)ng + 2, sizeof(long));
    if (!cnt || !slot || !m->pt || !m->fOff || !m->fIdx || !m->own || !m->nei) {
        free(F); free(grpOf); free(cnt); free(slot); vz_mesh_free(m);
        snprintf(m->err, sizeof m->err, "Not enough memory free to show this mesh");
        return false;
    }
    memcpy(m->pt, fm->x, sizeof(double) * 3 * (size_t)fm->n);
    for (long i = 0; i < n; ) {
        if (i + 1 < n && !cmp_ef(&F[i], &F[i + 1])) { i += 2; continue; }
        int g = grpOf[6 * F[i].e + F[i].lf]; if (g < 0 || g >= ng) g = ng;
        cnt[g]++; i++;
    }
    int np = 0; long start = nInt;
    for (int g = 0; g <= ng; g++) {
        if (!cnt[g]) continue;
        FrPatch *p = &m->patch[np];
        snprintf(p->name, sizeof p->name, "%s", g < ng ? fm->gname[g] : "other");
        snprintf(p->type, sizeof p->type, "wall");
        p->start = start; p->nFaces = cnt[g];
        slot[g] = start; start += cnt[g];
        np++;
    }
    m->nPatch = np;
    /* each face: its corners turned so the normal points out of its owner (away from the owner's centroid) */
    long fi = 0, bi = 0;
    m->fOff[0] = 0;
    long *pos = malloc(sizeof(long) * (size_t)(m->nFaces + 1));       /* where each face's corners go in fIdx */
    if (!pos) { free(F); free(grpOf); free(cnt); free(slot); vz_mesh_free(m); snprintf(m->err, sizeof m->err, "Not enough memory free to show this mesh"); return false; }
    long *order = malloc(sizeof(long) * (size_t)(m->nFaces + 1));      /* face index -> the F entry */
    long *other = malloc(sizeof(long) * (size_t)(m->nFaces + 1));      /* the neighbour's F entry, -1 */
    if (!order || !other) { free(pos); free(order); free(other); free(F); free(grpOf); free(cnt); free(slot); vz_mesh_free(m); snprintf(m->err, sizeof m->err, "Not enough memory free to show this mesh"); return false; }
    for (long i = 0; i < n; ) {
        if (i + 1 < n && !cmp_ef(&F[i], &F[i + 1])) { order[fi] = i; other[fi] = i + 1; fi++; i += 2; }
        else { int g = grpOf[6 * F[i].e + F[i].lf]; if (g < 0 || g >= ng) g = ng; long f = slot[g]++; order[f] = i; other[f] = -1; bi++; i++; }
    }
    (void)bi;
    long k = 0;
    for (long f = 0; f < m->nFaces; f++) {
        const EFace *a = &F[order[f]];
        int e = a->e, en = 0, own = e, nb = other[f] >= 0 ? F[other[f]].e : -1;
        if (nb >= 0 && nb < own) { int t2 = own; own = nb; nb = t2; }
        const int (*t)[4] = TET_F; faces_of(fm->ek[e], &t);
        int c[4]; for (int j = 0; j < 4; j++) if (t[a->lf][j] >= 0) c[en++] = fm->en[FE_MAXK * e + t[a->lf][j]];
        /* orientation: the owner's centroid on the side the normal leaves */
        double ctr[3] = { 0, 0, 0 }, fc[3] = { 0, 0, 0 }, nrm[3] = { 0, 0, 0 };
        int nco = corners_of(fm->ek[own]);
        for (int j = 0; j < nco; j++) for (int d = 0; d < 3; d++) ctr[d] += fm->x[3 * fm->en[FE_MAXK * own + j] + d] / nco;
        for (int j = 0; j < en; j++) for (int d = 0; d < 3; d++) fc[d] += fm->x[3 * c[j] + d] / en;
        for (int j = 0; j < en; j++) {
            const double *p0 = &fm->x[3 * c[j]], *p1 = &fm->x[3 * c[(j + 1) % en]];
            nrm[0] += (p0[1] - fc[1]) * (p1[2] - fc[2]) - (p0[2] - fc[2]) * (p1[1] - fc[1]);
            nrm[1] += (p0[2] - fc[2]) * (p1[0] - fc[0]) - (p0[0] - fc[0]) * (p1[2] - fc[2]);
            nrm[2] += (p0[0] - fc[0]) * (p1[1] - fc[1]) - (p0[1] - fc[1]) * (p1[0] - fc[0]);
        }
        double dd = (fc[0] - ctr[0]) * nrm[0] + (fc[1] - ctr[1]) * nrm[1] + (fc[2] - ctr[2]) * nrm[2];
        if (dd < 0) for (int j = 0; j < en / 2; j++) { int t2 = c[j]; c[j] = c[en - 1 - j]; c[en - 1 - j] = t2; }
        for (int j = 0; j < en; j++) m->fIdx[k++] = c[j];
        m->fOff[f + 1] = k;
        m->own[f] = own;
        if (f < nInt) m->nei[f] = nb;
    }
    free(pos); free(order); free(other); free(F); free(grpOf); free(cnt); free(slot);
    return vz_mesh_finish(m);
}

bool vz_field_nodal(VzField *f, const VzMesh *m, const float *v, int nc, const char *name, const char *unit)
{
    memset(f, 0, sizeof *f);
    if (nc < 1 || nc > 3) return false;                         /* a scalar or a vector */
    f->nc = nc;
    snprintf(f->name, sizeof f->name, "%s", name);
    snprintf(f->dims, sizeof f->dims, "%s", unit && *unit ? unit : "-");
    long nb = m->nFaces - m->nInternal;
    f->p = malloc(sizeof(double) * (size_t)nc * (size_t)(m->nPoints + 1));
    f->c = calloc((size_t)nc * (size_t)(m->nCells + 1), sizeof(double));
    f->b = calloc((size_t)nc * (size_t)(nb + 1), sizeof(double));
    int *cc = calloc((size_t)m->nCells + 1, sizeof(int));
    if (!f->p || !f->c || !f->b || !cc) { free(cc); vz_field_free(f); return false; }
    for (long i = 0; i < m->nPoints * nc; i++) f->p[i] = v[i];
    /* a cell's value: the mean of its corners' (each point once), NAN ones left out; a boundary face's: of its corners */
    for (long c = 0; c < m->nCells; c++) {
        double s[3] = { 0, 0, 0 }; int k = 0;
        for (long q = m->cfOff[c]; q < m->cfOff[c + 1]; q++) {
            long fa = m->cfIdx[q];
            for (long j = m->fOff[fa]; j < m->fOff[fa + 1]; j++) {
                long p = m->fIdx[j];
                if (isnan(f->p[p * nc])) continue;
                for (int d = 0; d < nc; d++) s[d] += f->p[p * nc + d];
                k++;
            }
        }
        for (int d = 0; d < nc; d++) f->c[c * nc + d] = k ? s[d] / k : NAN;   /* each corner counted once per face: an even weighting */
    }
    for (long fa = m->nInternal; fa < m->nFaces; fa++) {
        double s[3] = { 0, 0, 0 }; int k = 0;
        for (long j = m->fOff[fa]; j < m->fOff[fa + 1]; j++) {
            long p = m->fIdx[j];
            if (isnan(f->p[p * nc])) continue;
            for (int d = 0; d < nc; d++) s[d] += f->p[p * nc + d];
            k++;
        }
        for (int d = 0; d < nc; d++) f->b[(fa - m->nInternal) * nc + d] = k ? s[d] / k : NAN;
    }
    free(cc);
    return true;
}
