#!/usr/bin/env python3
"""A small made-up town as map data, to check app/map.js without downloading anything: testmap.py <folder> writes town.osm.pbf, town.osm, town.geojson."""
import json, math, os, struct, sys, zlib
out = sys.argv[1]; os.makedirs(out, exist_ok=True); LON, LAT = 10.0, 50.0
nodes, ways = [], []          # (lon, lat, tags), ([node numbers], tags)
def node(x, y, **t): nodes.append((LON + x / 71500, LAT + y / 111320, t)); return len(nodes)
def way(pts, **t): ways.append(([node(x, y) for x, y in pts], t))
for i in range(-12, 13):
    k = 'primary' if i == 0 else 'secondary' if i % 6 == 0 else 'tertiary' if i % 3 == 0 else 'residential'
    way([(i * 150 + 15 * math.sin(j), j * 150) for j in range(-12, 13)], highway=k, name=f'{i + 13}. Street')
    way([(j * 150, i * 150 + 15 * math.sin(j)) for j in range(-12, 13)], highway=k, name=f'{chr(77 + i)} Avenue')
way([(-6000, -2600), (-2000, -2100), (2000, -2100), (6000, -1500)], highway='motorway', ref='A 1')
way([(-6000, 900), (-2000, 520), (-400, 700), (900, 480), (6000, 800)], waterway='river', name='Test River')
way([(320, -520), (580, -520), (590, -320), (330, -310), (320, -520)], leisure='park', name='Town Park')
way([(-900, 1000), (-500, 1000), (-450, 1300), (-850, 1350), (-900, 1000)], natural='water', name='Lake')
way([(-6000, -300), (6000, -900)], railway='rail')
node(0, 0, place='town', name='Emulator Town'); node(4500, 900, place='village', name='Testing Village')
# ---- XML and GeoJSON
esc = lambda s: s.replace('&', '&amp;').replace('"', '&quot;'); tags = lambda t: ''.join(f'<tag k="{k}" v="{esc(v)}"/>' for k, v in t.items())
with open(f'{out}/town.osm', 'w') as f:
    f.write('<?xml version="1.0"?><osm version="0.6">'); [f.write(f'<node id="{i}" lon="{a:.7f}" lat="{b:.7f}">{tags(t)}</node>') for i, (a, b, t) in enumerate(nodes, 1)]
    [f.write(f'<way id="{i}">' + ''.join(f'<nd ref="{n}"/>' for n in r) + tags(t) + '</way>') for i, (r, t) in enumerate(ways, 1)]; f.write('</osm>')
feat = [{'type': 'Feature', 'properties': t, 'geometry': {'type': 'LineString', 'coordinates': [nodes[n - 1][:2] for n in r]}} for r, t in ways] + [{'type': 'Feature', 'properties': t, 'geometry': {'type': 'Point', 'coordinates': [a, b]}} for a, b, t in nodes if t]
json.dump({'type': 'FeatureCollection', 'features': feat}, open(f'{out}/town.geojson', 'w'))
# ---- the binary format
def v(n):
    o = b''
    while n > 127: o += bytes([n & 127 | 128]); n >>= 7
    return o + bytes([n])
z = lambda n: n * 2 if n >= 0 else -n * 2 - 1; B = lambda f, b: v(f << 3 | 2) + v(len(b)) + b; I = lambda f, n: v(f << 3) + v(n)
def delta(l):
    o, p = b'', 0
    for x in l: o += v(z(x - p)); p = x
    return o
strs = ['']; S = lambda s: strs.index(s) if s in strs else (strs.append(s), len(strs) - 1)[1]
kv = b''.join(b''.join(v(S(k)) + v(S(x)) for k, x in t.items()) + b'\0' for _, _, t in nodes)
dense = B(1, delta(range(1, len(nodes) + 1))) + B(8, delta([round(b * 1e7) for _, b, _ in nodes])) + B(9, delta([round(a * 1e7) for a, _, _ in nodes])) + B(10, kv)
wb = b''.join(B(3, I(1, i) + B(2, b''.join(v(S(k)) for k in t)) + B(3, b''.join(v(S(x)) for x in t.values())) + B(8, delta(r))) for i, (r, t) in enumerate(ways, 1))
prim = B(1, b''.join(B(1, s.encode()) for s in strs)) + B(2, B(2, dense)) + B(2, wb)
def blob(kind, raw): b = I(2, len(raw)) + B(3, zlib.compress(raw)); h = B(1, kind) + I(3, len(b)); return struct.pack('>I', len(h)) + h + b
open(f'{out}/town.osm.pbf', 'wb').write(blob(b'OSMHeader', B(4, b'OsmSchema-V0.6') + B(4, b'DenseNodes')) + blob(b'OSMData', prim))
print(len(nodes), 'nodes', len(ways), 'ways')
