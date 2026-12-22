#!/bin/bash
# engmesh_openfoam.sh <test_engmesh> <OpenFOAM bashrc> <scratch>: the engine cylinder's meshes against OpenFOAM v2606
# (docs/ENGINE_PLAN.md E1): the 2-D wedge and the 3-D O-grid, flat and bowl, near TDC and from BDC. blockMesh makes each with
# no faces left over; checkMesh passes it; its cells are the count promised and its volume the cylinder's at that crank angle.
te=$1; rc=$2; out=$3/engmesh_openfoam
set --
. "$rc" || exit 2
rm -rf "$out"; mkdir -p "$out"
fail=0
"$te" cases "$out" || fail=1
for d in "$out"/*/; do
    n=$(basename "$d"); read -r cells vol < "$d/expect"
    if ! blockMesh -case "$d" > "$d/log.blockMesh" 2>&1; then echo "FAIL $n: blockMesh"; tail -5 "$d/log.blockMesh"; fail=1; continue; fi
    grep -q defaultFaces "$d/constant/polyMesh/boundary" && { echo "FAIL $n: faces in no patch"; fail=1; }
    checkMesh -case "$d" > "$d/log.checkMesh" 2>&1
    grep -q '^Mesh OK' "$d/log.checkMesh" || { echo "FAIL $n: checkMesh"; grep -E '\*\*\*|Failed' "$d/log.checkMesh"; fail=1; }
    got=$(awk '/^ *cells:/{print $2; exit}' "$d/log.checkMesh"); gv=$(grep -o 'Total volume = [0-9.e+-]*' "$d/log.checkMesh" | awk '{print $4}' | sed 's/\.$//')
    [ "$got" = "$cells" ] || { echo "FAIL $n: $got cells, $cells promised"; fail=1; }
    awk -v a="$gv" -v b="$vol" 'BEGIN{d=a/b-1; if (d<0) d=-d; exit !(d<1e-4)}' || { echo "FAIL $n: volume $gv, by hand $vol"; fail=1; }
    printf "%-12s %8s cells  volume %s (by hand %s)  %s  skew %s  aspect %s\n" "$n" "$got" "$gv" "$vol" "$(grep -o 'non-orthogonality Max: [0-9.e+-]*' "$d/log.checkMesh")" \
        "$(grep -o 'Max skewness = [0-9.e+-]*' "$d/log.checkMesh" | awk '{print $4}')" "$(grep -o 'Max aspect ratio = [0-9.e+-]*' "$d/log.checkMesh" | awk '{print $5}')"
done
[ $fail = 0 ] && echo "engmesh_openfoam: all passed"
exit $fail
