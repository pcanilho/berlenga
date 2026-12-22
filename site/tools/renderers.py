"""Build site/data/renderers.json: which renderers draw each feature line.

Four renderers, in this order: path traced (p), Forward+ (f), Mobile (m),
Compatibility (c). Each feature gets a four-letter code of Y (draws), N (does
not) or ? (not checked yet). Sources, strongest first:

1. site/data/renderers_confirmed.json: owner-confirmed codes, by
   "page#feature-id"; always win.
2. Project settings: where the engine reads the setting's name. Files of the
   path tracer count for p, Forward+ for f, Mobile for m, the OpenGL driver
   for c, shared RenderingDevice code for f and m, and renderer-free code
   (scene, physics, main) for all four; storage and culling prove nothing. Settings under
   rendering/pathtracing/ or rendering/streamline/ are path traced only.
3. The line's name: path traced only, or raster (not path traced).

Run after settings.py:  python3 site/tools/renderers.py
"""
import json, re, pathlib, subprocess
from collections import Counter

ROOT = pathlib.Path(__file__).resolve().parents[2]
DATA = ROOT / 'site/data'
R = 'pfmc'
ALL_FREE = ('scene/', 'main/', 'modules/', 'core/', 'servers/physics')
PS = {m.group(1) for m in re.finditer(r'<member name="([^"]+)"', (ROOT / 'doc/classes/ProjectSettings.xml').read_text())}


def anchor(s):  # Hugo anchorize for plain names
    s = re.sub(r'[^\w\s-]', '', s.lower(), flags=re.U)
    return re.sub(r'\s+', '-', s.strip())


def grep(key):
    out = subprocess.run(['git', 'grep', '-l', '-F', f'"{key}"', '--', '*.cpp', '*.h', '*.glsl'],
                         cwd=ROOT, capture_output=True, text=True).stdout.split()
    skip = ('rendering_server.cpp', 'project_settings.cpp')
    return [f for f in out if not f.endswith(skip) and 'doc_classes' not in f and 'tests/' not in f]


def from_files(files):
    yes = set()
    for f in files:
        if '/forward_clustered/' in f:
            yes.add('p' if re.search(r'raytrac|_pt\.|clusters', f) else 'f')
        elif '/forward_mobile/' in f:
            yes.add('m')
        elif f.startswith('drivers/gles3/'):
            yes.add('c')
        elif f.startswith(('servers/rendering/renderer_rd/storage_rd/', 'servers/rendering/renderer_scene_cull')):
            pass  # storage and culling: say nothing about who draws it
        elif f.startswith('servers/rendering/renderer_rd/'):
            yes.update('fm')
        elif f.startswith('drivers/vulkan/'):
            yes.update('pfm')
        elif f.startswith(ALL_FREE):
            yes.update(R)
    return yes


def code(yes, no=''):
    return ''.join('Y' if r in yes else ('N' if r in no else '?') for r in R)


def classify(x):
    pre, full = '', []
    for k in x['settings']:
        if '/' in k and k.split('/')[0] in ('rendering', 'physics', 'display', 'application', 'world'):
            pre = k.rsplit('/', 1)[0]
            full.append(k)
        elif pre and '.' not in k and pre + '/' + k in PS:
            full.append(pre + '/' + k)
    words = (x['name'] + ' ' + x['what']).lower()
    if full and all(k.startswith(('rendering/pathtracing/', 'rendering/streamline/')) for k in full):
        # Other settings on the line (node properties) may be raster ones.
        return code('p', '' if len(full) < len(x['settings']) else 'fmc')
    if full:
        yes = set()
        for k in full:
            yes |= from_files(grep(k))
        # Simulation on the GPU may need compute: renderer-free code alone
        # does not settle it.
        if yes == set(R) and re.search(r'\bgpu\b', words):
            yes = set()
        if yes:
            # A Mobile-only setting switches on what Forward+ already draws.
            if '/mobile/' in full[0] and 'forward+' in words:
                yes.add('f')
            # RenderingDevice code only: the OpenGL driver has no path for it.
            return code(yes, '' if 'c' in yes else 'c')
    name = x['name'].lower()
    if re.search(r'path[- ]trac|in the path tracer', name):
        return code('p', 'fmc')
    if re.search(r'\braster\b', name):
        return code('', 'p')
    return '????'


feats = json.loads((DATA / 'settings.json').read_text())['features']
conf_path = DATA / 'renderers_confirmed.json'
confirmed = json.loads(conf_path.read_text()) if conf_path.exists() else {}
lines, rows = {}, []
for x in feats:
    fid = anchor(x['name'])
    key = f"{x['page']}#{fid}"
    c = confirmed.get(key) or classify(x)
    lines[key] = c
    if c != '????':
        rows.append({'page': x['page'], 'title': x['title'], 'name': x['name'], 'id': fid, 'r': c})

(DATA / 'renderers.json').write_text(json.dumps({'lines': lines, 'rows': rows}, indent=0) + '\n')
print(DATA / 'renderers.json', Counter(lines.values()).most_common())
