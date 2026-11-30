#!/bin/bash
# make_cfd_box.sh <case dir>: a one-cell OpenFOAM case 0.1 x 0.01 x 0.01 m (a 100 x 10 x 10 mm bar in metres), a wall patch on
# each side; at time 1 a kinematic p of 1000 m²/s² on the top (zmax: 1 MPa at 1000 kg/m³) and T 400 / 300 K on the ends.
# For the CFD to FEA journey (improvement plan B9); test_fea_an writes the same case itself.
set -e
d=$1; mkdir -p "$d/constant/polyMesh" "$d/system" "$d/1"
hdr() { printf 'FoamFile\n{\n    version     2.0;\n    format      ascii;\n    class       %s;\n    object      %s;\n}\n\n' "$1" "$2"; }
{ hdr dictionary controlDict; printf 'application simpleFoam;\nstartTime 0;\nendTime 1;\ndeltaT 1;\n'; } > "$d/system/controlDict"
{ hdr vectorField points; printf '8\n(\n(0 0 0)\n(0.1 0 0)\n(0.1 0.01 0)\n(0 0.01 0)\n(0 0 0.01)\n(0.1 0 0.01)\n(0.1 0.01 0.01)\n(0 0.01 0.01)\n)\n'; } > "$d/constant/polyMesh/points"
{ hdr faceList faces; printf '6\n(\n4(0 4 7 3)\n4(1 2 6 5)\n4(0 1 5 4)\n4(3 7 6 2)\n4(0 3 2 1)\n4(4 5 6 7)\n)\n'; } > "$d/constant/polyMesh/faces"
{ hdr labelList owner; printf '6\n(\n0\n0\n0\n0\n0\n0\n)\n'; } > "$d/constant/polyMesh/owner"
{ hdr labelList neighbour; printf '0\n(\n)\n'; } > "$d/constant/polyMesh/neighbour"
{ hdr polyBoundaryMesh boundary; printf '6\n(\n'; s=0; for p in xmin xmax ymin ymax zmin zmax; do printf '%s { type wall; nFaces 1; startFace %d; }\n' $p $s; s=$((s+1)); done; printf ')\n'; } > "$d/constant/polyMesh/boundary"
{ hdr volScalarField p; printf 'dimensions [0 2 -2 0 0 0 0];\ninternalField uniform 0;\nboundaryField\n{\n'; for p in xmin xmax ymin ymax zmin; do printf '    %s { type fixedValue; value uniform 0; }\n' $p; done; printf '    zmax { type fixedValue; value uniform 1000; }\n}\n'; } > "$d/1/p"
{ hdr volScalarField T; printf 'dimensions [0 0 0 1 0 0 0];\ninternalField uniform 350;\nboundaryField\n{\n    xmin { type fixedValue; value uniform 400; }\n    xmax { type fixedValue; value uniform 300; }\n'; for p in ymin ymax zmin zmax; do printf '    %s { type zeroGradient; }\n' $p; done; printf '}\n'; } > "$d/1/T"
