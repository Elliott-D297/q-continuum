#!/bin/bash
# engcase_openfoam.sh <test_engcase> <OpenFOAM bashrc> <scratch>: the motored engine run by OpenFOAM v2606 (docs/ENGINE_PLAN.md
# E2), BDC to BDC: 2-D flat and bowl, the X15, 3-D bowl, and 3-D flat on four processes. The mean pressure stays within 1 % of
# p V^k, and the mesh at the end (back at the bottom) and at the top passes checkMesh: a bowl is not squashed on the way.
te=$1; rc=$2; out=$3/engcase_openfoam
set --
. "$rc" || exit 2
rm -rf "$out"; mkdir -p "$out"
"$te" cases "$out" || exit 1
one() {
    d=$1; n=$(basename "$d"); cd "$d" || return 1
    { blockMesh && topoSet -dict system/topoSetDict.engine; } > log.mesh 2>&1 || { echo "FAIL $n: mesh"; tail -5 log.mesh; return 1; }
    if [[ $n == *np4 ]]; then
        printf 'FoamFile { version 2.0; format ascii; class dictionary; object decomposeParDict; }\nnumberOfSubdomains 4;\nmethod scotch;\n' > system/decomposeParDict
        { decomposePar && mpirun --oversubscribe --bind-to none -np 4 rhoPimpleFoam -parallel && reconstructPar; } > log.run 2>&1
    else rhoPimpleFoam > log.run 2>&1; fi || { echo "FAIL $n: run"; grep -A6 'FATAL' log.run | head; return 1; }
    f=0
    "$te" check "$d" || f=1
    top=$(foamListTimes | awk 'NR==FNR{t[n++]=$1} END{print t[int(n/2)-1]}')
    checkMesh -time "$top" > log.top 2>&1; checkMesh -latestTime > log.end 2>&1
    for l in top end; do grep -q '^Mesh OK' log.$l || { echo "FAIL $n: the mesh at the $l"; grep -E '\*\*\*|Failed' log.$l; f=1; }; done
    grep -o 'Overall domain bounding box.*' log.top | sed "s/^/    at the top (t = $top): /"
    return $f
}
pids=()
for d in "$out"/*/; do one "${d%/}" > "$out/$(basename "$d").txt" 2>&1 & pids+=($!); done
fail=0
for p in "${pids[@]}"; do wait "$p" || fail=1; done
cat "$out"/*.txt
[ $fail = 0 ] && echo "engcase_openfoam: all passed"
exit $fail
