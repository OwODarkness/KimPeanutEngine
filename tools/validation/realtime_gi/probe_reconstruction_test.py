"""Check the production gather's scalar energy bound against constant-field quadrature."""
import ast
import json
import math
from pathlib import Path
import re

root = Path(__file__).resolve().parents[3]
shader = (root / "asset/shader/screen_probe_gather.frag").read_text()
expression = re.search(r"float energy_scale\s*=\s*([^;]+);", shader)
assert expression and ")*energy_scale*w" in shader.replace(" ", ""), "Gather must apply its energy bound"
condition, branches = expression.group(1).split("?")
positive, negative = branches.split(":")
allowed = (ast.Expression, ast.Name, ast.Load, ast.Constant, ast.Compare, ast.Gt, ast.BinOp, ast.Div)
for term in [condition, positive, negative]:
    assert all(isinstance(node, allowed) for node in ast.walk(ast.parse(term.strip(), mode="eval")))

def energy_scale(value):
    names = {"reconstructed_coverage": value, "coverage": min(max(value, 0), 1)}
    branch = positive if eval(condition, {"__builtins__": {}}, names) else negative
    return eval(branch, {"__builtins__": {}}, names)

for coverage in [-.2, 0, 1e-9, .4, 1, 1.4]:
    scale = energy_scale(coverage)
    assert 0 <= scale <= 1
    for radiance in [0, .01, 1, 20]:
        result = math.pi * radiance * max(coverage, 0) * scale + (1-min(max(coverage, 0), 1))*math.pi
        assert 0 <= result <= math.pi*max(radiance, 1)+1e-10
        if radiance == 1:
            assert abs(result-math.pi) < 1e-8, (coverage, result)

def oct_point(u, v):
    z = 1-abs(u)-abs(v)
    return ((1-abs(v))*(1 if u >= 0 else -1), (1-abs(u))*(1 if v >= 0 else -1), z) if z < 0 else (u, v, z)

size = 16
directions, weights = [], []
for y in range(size):
    for x in range(size):
        weight = 0.
        for sy in range(8):
            for sx in range(8):
                p = oct_point(2*(x+(sx+.5)/8)/size-1, 2*(y+(sy+.5)/8)/size-1)
                weight += sum(v*v for v in p)**-1.5
        p = oct_point(2*(x+.5)/size-1, 2*(y+.5)/size-1)
        length = math.sqrt(sum(v*v for v in p))
        directions.append(tuple(v/length for v in p))
        weights.append(weight*4/(64*size*size))
normalizer = 4*math.pi/sum(weights)
weights = [w*normalizer for w in weights]

def basis(n):
    x, y, z = n
    return [.2820947918, .4886025119*y, .4886025119*z, .4886025119*x,
            1.0925484306*x*y, 1.0925484306*y*z, .3153915653*(3*z*z-1),
            1.0925484306*x*z, .5462742153*(x*x-y*y)]

def wrap(x, y):
    if x < 0: x, y = -x-1, size-1-y
    elif x >= size: x, y = 2*size-x-1, size-1-y
    if y < 0: x, y = size-1-x, -y-1
    elif y >= size: x, y = size-1-x, 2*size-y-1
    return x, y

def angular_filter(values):
    output = [0.]*len(values)
    for y in range(size):
        for x in range(size):
            for dy in [-1, 0, 1]:
                for dx in [-1, 0, 1]:
                    sx, sy = wrap(x+dx, y+dy)
                    output[y*size+x] += (2 if dx == 0 else 1)*(2 if dy == 0 else 1)*values[sy*size+sx]/16
    return output

bands = [math.pi]+[2*math.pi/3]*3+[math.pi/4]*5
coefficients = [a*b for a,b in zip(basis((0,0,1)), bands)]
results = []
for phase in [0, 1, 17, 41, 1023]:
    a, t = 2*math.pi*((phase*.61803398875)%1), 2*math.pi*((phase*.41421356237)%1)
    ca, sa, ct, st = math.cos(a), math.sin(a), math.cos(t), math.sin(t)
    dirs = [(ca*(ct*x+st*z)-sa*y, sa*(ct*x+st*z)+ca*y, -st*x+ct*z) for x,y,z in directions]
    sh = [basis(d) for d in dirs]
    signed_weights = [w*sum(a*b for a,b in zip(b, coefficients)) for w,b in zip(weights,sh)]
    kernel = sum(signed_weights)
    known = [float(not(-.68 < d[2] < -.30)) for d in dirs]
    filtered = angular_filter(known)
    coverage = sum(a*b for a,b in zip(filtered, signed_weights))/kernel
    result = max(0,math.pi*coverage)*energy_scale(coverage)+(1-min(max(coverage,0),1))*math.pi
    assert abs(result/math.pi-1) < 1e-8, (phase, result)
    results.append({"phase":phase, "unclamped_coverage":coverage, "gathered_E":result, "expected_E":math.pi})
print(json.dumps({"status":"passed", "constant_mask_cases":results}, indent=2))
