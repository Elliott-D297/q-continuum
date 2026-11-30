/* fea_int.h -- what the part study's pages share (page_fea.c, page_ccxrun.c, page_prog.c): not for other pages.
 * One copy of the study is kept (page_fea.c), so the Run page's run controls and the Setup page never overwrite each other. */
#ifndef FEA_INT_H
#define FEA_INT_H
#include <stdbool.h>
#include "raylib.h"
#include "festudy.h"
#include "runner.h"

FeStudy *fea_study(const char *proj);          /* the study of proj, read when it changes project (page_fea.c) */
void     fea_study_changed(void);              /* save it (study.ini) */
int      fea_mesh_nodes(void);                 /* the mesh's nodes (0: not meshed) */

/* page_ccxrun.c (improvement plan B5): the run controls on the Run page's left column; the convergence chart (per Newton
   iteration from <job>.cvg, per increment from <job>.sta) in place of the log chart, false when there is nothing to draw;
   the cutback watch while it runs and the fixes when it stopped on one of CalculiX's convergence errors */
float fea_runctl_panel(const char *proj, float x, float y, float w, bool locked);
bool  ccx_conv_chart(Rectangle r, const char *dir, const char *job, bool live, LogMon *pm);   /* pm: the log chart's tab */
float ccx_watch_panel(const char *dir, const char *job, float x, float y, float w, bool live, const char *fatalMsg, bool stopped);
#endif
