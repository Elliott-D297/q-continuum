/* fea_cli.c -- a part study from the command line (improvement plan B8): q-continuum fea <project> [--mesh] [--no-run]
 * [--threads N]. Meshes the part in SALOME when there is no mesh, the part is newer than it, the mesh settings changed since
 * (.qc-mesh/mesh.key) or --mesh asks; writes study.inp from study.ini; runs CalculiX; writes report.md (what the study
 * found, plan B6). The Studies' sweeps run each variant this way (plan B7), and run.sh calls it. No window. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "app.h"
#include "fea_int.h"
#include "fereport.h"
#include "program.h"

static void mesh_key(const FeStudy *s, char *o, size_t cap) { snprintf(o, cap, "size %g order %d scale %g part %s refine %d\n", s->size, s->order, s->scale, s->part, s->nRef); }

int fea_cli_main(int argc, char **argv)
{
    char proj[PL_PATH];
    if (argc < 3 || !realpath(argv[2], proj)) { fprintf(stderr, "q-continuum fea: no such folder: %s\n", argc > 2 ? argv[2] : "(none)"); return 2; }
    bool forceMesh = false, run = true; int threads = 0;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--mesh")) forceMesh = true;
        else if (!strcmp(argv[i], "--no-run")) run = false;
        else if (!strcmp(argv[i], "--threads") && i + 1 < argc) threads = atoi(argv[++i]);
    }
    if (!fea_is_study(proj)) { fprintf(stderr, "q-continuum fea: %s isn't a part study (no study.ini)\n", proj); return 2; }
    env_detect(&A.env);
    settings_load(&A.set, &A.env);
    FeStudy s; fe_study_load(proj, &s);
    if (threads <= 0) threads = s.run.threads > 0 ? s.run.threads : 4;
    char mp[PL_PATH], part[PL_PATH], kp[PL_PATH], key[400];
    pl_join(mp, sizeof mp, proj, "part.qcmesh"); pl_join(part, sizeof part, proj, s.part); pl_join(kp, sizeof kp, proj, ".qc-mesh/mesh.key");
    mesh_key(&s, key, sizeof key);
    char *old = pl_read_file(kp, NULL);
    bool stale = !pl_is_file(mp) || forceMesh || (pl_mtime(part) > pl_mtime(mp)) || (old && strcmp(old, key));
    free(old);
    if (stale) {
        FeMesh cur; char err[300]; bool have = pl_is_file(mp) && femesh_load(mp, &cur, err, sizeof err);
        char cmd[PL_PATH * 6];
        bool ok = fea_mesh_command(proj, have ? &cur : NULL, cmd, sizeof cmd, err, sizeof err);
        if (have) femesh_free(&cur);
        if (!ok) { fprintf(stderr, "q-continuum fea: %s\n", err); return 1; }
        printf("== meshing %s in SALOME\n", s.part); fflush(stdout);
        char lp[PL_PATH], ql[PL_PATH + 8]; pl_join(lp, sizeof lp, proj, "log.mesh"); pl_shell_quote(ql, sizeof ql, lp);
        Str full; str_init(&full); str_catf(&full, "( %s ) > %s 2>&1", cmd, ql);
        int mrc = system(full.s); str_free(&full);
        if (mrc != 0 || !pl_is_file(mp)) { fprintf(stderr, "q-continuum fea: meshing failed (see %s)\n", lp); return 1; }
        pl_write_file(kp, key, strlen(key));
    }
    char err[400];
    if (!fea_prepare_run(proj, err, sizeof err)) { fprintf(stderr, "q-continuum fea: %s\n", err); return 1; }
    printf("== wrote study.inp (%s)\n", FE_AN_NAME[s.analysis]); fflush(stdout);
    if (!run) return 0;
    char ln[96], lp[PL_PATH], qp[PL_PATH + 8], ql[PL_PATH + 8], cmd[PL_PATH * 3];
    prog_log_name(PROG_CALCULIX, "study.inp", ln, sizeof ln); pl_join(lp, sizeof lp, proj, ln);
    pl_shell_quote(qp, sizeof qp, proj); pl_shell_quote(ql, sizeof ql, lp);
    snprintf(cmd, sizeof cmd, "cd %s && OMP_NUM_THREADS=%d CCX_NPROC_EQUATION_SOLVER=${CCX_NPROC_EQUATION_SOLVER:-1} ccx -i study > %s 2>&1", qp, threads, ql);   /* SPOOLES on one thread: see program.c */
    printf("== ccx -i study (%d thread%s)\n", threads, threads == 1 ? "" : "s"); fflush(stdout);
    int rc = system(cmd);
    char *log = pl_read_file(lp, NULL);
    bool failed = rc != 0 || !log || strstr(log, "*ERROR");
    if (failed) {
        const char *e = log ? strstr(log, "*ERROR") : NULL; char line[300] = "";
        if (e) sscanf(e, "%299[^\n]", line);
        fprintf(stderr, "q-continuum fea: CalculiX failed%s%s (see %s)\n", line[0] ? ": " : "", line, lp);
        free(log);
        return 1;
    }
    free(log);
    FeMesh m;
    if (femesh_load(mp, &m, err, sizeof err)) {
        FeReport r;
        if (fe_report_make(proj, &s, &m, &r)) {
            Str md; str_init(&md);
            str_catf(&md, "# %s\n\n", pl_basename(proj));
            fe_report_markdown(&r, &s, &md);
            char rp[PL_PATH]; pl_join(rp, sizeof rp, proj, "report.md");
            pl_write_file(rp, md.s, md.len);
            fputs(md.s, stdout);
            str_free(&md);
        }
        femesh_free(&m);
    }
    return 0;
}
