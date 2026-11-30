/* vizfe.h -- a part study's finite-element mesh in the Visualization engine (improvement plan B6). The elements become
 * cells (their corner faces; mid-side nodes are points no face uses), faces shared by two elements internal faces, the
 * rest boundary faces grouped into patches by the part's face groups (the faces a user picks on Setup). The points are the
 * mesh's nodes in order, so a nodal result is the field's point values exactly: no averaging takes the peak off a stress. */
#ifndef VIZFE_H
#define VIZFE_H
#include <stdbool.h>
#include "femesh.h"
#include "viz.h"

bool vz_mesh_fe(VzMesh *m, const FeMesh *fm);                /* false: out of memory (err says) */
/* a field from values at the nodes (nc 1 or 3 a node, NAN where none): points exact, cells and boundary faces the mean of
   their corners; dims holds the unit itself ("MPa"), which the page shows as it is */
bool vz_field_nodal(VzField *f, const VzMesh *m, const float *v, int nc, const char *name, const char *unit);
#endif
