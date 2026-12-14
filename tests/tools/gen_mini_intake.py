# gen_mini_intake.py <out.stl> [runner mm]: a small intake for iterative meshing (t_mesh_improve): a 200 x 60 x 60 mm
# plenum, the Inlet at x = 0, three square runners (Outlet_1..3) standing 60 mm up from its top. Their re-entrant edges
# where they meet the plenum are where snappyHexMesh's prism layers fold when the stack is thick. Every face is cut on
# the same 10 mm grid (5 mm for runner sizes not a multiple of 10), so the edges match: the surface is closed.
import sys
out = sys.argv[1]
rw = float(sys.argv[2]) / 1000 if len(sys.argv) > 2 else 0.02
L, W, H, R = 0.2, 0.06, 0.06, 0.06
s = 0.01 if abs(rw / 0.01 - round(rw / 0.01)) < 1e-9 else 0.005
solids = {}

def tri(name, a, b, c):
    solids.setdefault(name, []).append((a, b, c))

def quad(name, a, b, c, d):
    tri(name, a, b, c); tri(name, a, c, d)

def steps(a, b):
    n = max(1, int(round((b - a) / s)))
    return [a + (b - a) * i / n for i in range(n + 1)]

def grid(name, f, u0, u1, v0, v1, skip=None):
    """quads f(u, v) over [u0,u1] x [v0,v1], ordered so the normal is (du x dv); skip(uc, vc): a hole"""
    us, vs = steps(u0, u1), steps(v0, v1)
    for i in range(len(us) - 1):
        for j in range(len(vs) - 1):
            if skip and skip((us[i] + us[i + 1]) / 2, (vs[j] + vs[j + 1]) / 2):
                continue
            quad(name, f(us[i], vs[j]), f(us[i + 1], vs[j]), f(us[i + 1], vs[j + 1]), f(us[i], vs[j + 1]))

runners = [(0.04 + k * 0.06, (W - rw) / 2) for k in range(3)]   # (x, y) of each runner's low corner
def hole(x, y):
    return any(a < x < a + rw and b < y < b + rw for a, b in runners)

grid("Inlet", lambda u, v: (0, v, u), 0, H, 0, W)              # x = 0, normal -x: (z, y)
grid("walls", lambda u, v: (L, u, v), 0, W, 0, H)              # x = L, +x: (y, z)
grid("walls", lambda u, v: (u, 0, v), 0, L, 0, H)              # y = 0, -y: (x, z)
grid("walls", lambda u, v: (v, W, u), 0, H, 0, L)              # y = W, +y: (z, x)
grid("walls", lambda u, v: (v, u, 0), 0, W, 0, L)              # z = 0, -z: (y, x)
grid("walls", lambda u, v: (u, v, H), 0, L, 0, W, hole)        # z = H, +z: (x, y), the runners' holes left out
for k, (a, b) in enumerate(runners):
    X, Y, T = a + rw, b + rw, H + R
    grid("walls", lambda u, v: (a, v, u), H, T, b, Y)          # x = a, -x
    grid("walls", lambda u, v: (X, u, v), b, Y, H, T)          # x = a + w, +x
    grid("walls", lambda u, v: (u, b, v), a, X, H, T)          # y = b, -y
    grid("walls", lambda u, v: (v, Y, u), H, T, a, X)          # y = b + w, +y
    grid("Outlet_%d" % (k + 1), lambda u, v: (u, v, T), a, X, b, Y)   # the top, +z

with open(out, "w") as f:
    for name, ts in solids.items():
        f.write("solid %s\n" % name)
        for t in ts:
            f.write(" facet normal 0 0 0\n  outer loop\n" + "".join("   vertex %.9g %.9g %.9g\n" % p for p in t) + "  endloop\n endfacet\n")
        f.write("endsolid %s\n" % name)
