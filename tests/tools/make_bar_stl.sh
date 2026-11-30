#!/bin/bash
# make_bar_stl.sh <file.stl>: an ASCII STL of a 100 x 10 x 10 mm bar, a corner at the origin (the part of the B10 journey,
# the same bar test_fea_an checks every analysis on by hand)
f=$1; L=100; W=10; H=10
v() { echo "      vertex $1 $2 $3"; }
tri() { echo "  facet normal $1 $2 $3"; echo "    outer loop"; v $4 $5 $6; v $7 $8 $9; v ${10} ${11} ${12}; echo "    endloop"; echo "  endfacet"; }
{
echo "solid bar"
tri 0 0 -1  0 0 0  0 $W 0  $L $W 0;   tri 0 0 -1  0 0 0  $L $W 0  $L 0 0
tri 0 0 1   0 0 $H  $L 0 $H  $L $W $H; tri 0 0 1   0 0 $H  $L $W $H  0 $W $H
tri 0 -1 0  0 0 0  $L 0 0  $L 0 $H;   tri 0 -1 0  0 0 0  $L 0 $H  0 0 $H
tri 0 1 0   0 $W 0  0 $W $H  $L $W $H; tri 0 1 0   0 $W 0  $L $W $H  $L $W 0
tri -1 0 0  0 0 0  0 0 $H  0 $W $H;   tri -1 0 0  0 0 0  0 $W $H  0 $W 0
tri 1 0 0   $L 0 0  $L $W 0  $L $W $H; tri 1 0 0   $L 0 0  $L $W $H  $L 0 $H
echo "endsolid bar"
} > "$f"
