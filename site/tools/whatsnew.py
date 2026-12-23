"""Build site/data/whatsnew.json for the What's new page.

Compares the feature lines in site/content/features between releases (git
tags v1.2.3): a bold feature name that appears is new, one whose line
text changed is updated. The first entry covers main since the latest release.
Release tags and dates come from site/data/releases.json (written by the docs
workflow from the GitHub API) or, without it, from the local v* tags.
Needs the tags' history (fetch-depth 0). Run from anywhere:
    python3 site/tools/whatsnew.py
"""
import json, re, subprocess, pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
FEAT = 'site/content/features'
OUT = ROOT / 'site/data/whatsnew.json'
KEEP = 12
VERSION = re.compile(r'^v(\d+)\.(\d+)\.(\d+)$')
# The last build published under its commit id, before version tags: the first version is compared with it.
BEFORE_VERSIONS = 'a7f97b69d06666ba1c47072c20e1485743760a1a'

def git(*a):
    return subprocess.run(['git', '-C', str(ROOT), *a], capture_output=True, text=True).stdout

def newest_first(rel):
    return sorted(rel, key=lambda r: [int(n) for n in VERSION.match(r[0]).groups()], reverse=True)

def releases():
    p = ROOT / 'site/data/releases.json'
    if p.exists():
        try:
            rel = json.loads(p.read_text())
            out = [(r['tag_name'], (r.get('published_at') or '')[:10]) for r in rel
                   if VERSION.match(r.get('tag_name', '')) and not r.get('draft')]
            return newest_first(out)
        except (ValueError, KeyError, TypeError):
            pass
    rows = git('for-each-ref', '--sort=-creatordate', '--format=%(refname:short) %(creatordate:short)', 'refs/tags/v*')
    return newest_first([tuple(l.split()) for l in rows.splitlines() if VERSION.match(l.split()[0])])

RENAMED = {'other': 'quality-and-performance'}  # old page names, so a rename is not news

LINE = re.compile(r'^(\s*)- \*\*(.+?)\*\*(.*)$')

_blobs = {}

def features(ref):
    """{(page, name): (title, text)} for the feature lines at ref (None = working tree), or None if the site did not exist."""
    if ref:
        rows = [l.split(None, 3) for l in git('ls-tree', f'{ref}:{FEAT}').splitlines()]
        if not rows:
            return None
        files = [(r[3], r[2]) for r in rows if len(r) == 4 and r[1] == 'blob']
    else:
        files = [(p.name, None) for p in (ROOT / FEAT).glob('*.md')]
    out = {}
    for f, blob in files:
        if not f.endswith('.md') or f == '_index.md':
            continue
        if blob:
            # Same blob in several releases: read it once (a partial clone fetches it on demand).
            if blob not in _blobs:
                _blobs[blob] = git('cat-file', '-p', blob)
            text = _blobs[blob]
        else:
            text = (ROOT / FEAT / f).read_text()
        if re.search(r'^settings:\s*false', text, re.M):
            continue  # catalogue pages list names, not features
        m = re.search(r'^title:\s*"(.+?)"', text, re.M)
        title = m.group(1) if m else f[:-3]
        page = RENAMED.get(f[:-3], f[:-3])
        for line in text.split('\n'):
            m = LINE.match(line)
            if m and not m.group(1):
                out[(page, m.group(2).strip())] = (title, ' '.join(m.group(3).split()))
    return out

def diff(old, new):
    added, changed = [], []
    # A line that moved to another page keeps its history: match by name.
    by_name = {}
    for (pg, name), v in old.items():
        by_name.setdefault(name, v)
    for k, (title, text) in new.items():
        e = {'page': k[0], 'title': title, 'name': k[1]}
        prev = old.get(k) or by_name.get(k[1])
        if prev is None:
            added.append(e)
        elif prev[1] != text:
            changed.append(e)
    return added, changed

def main():
    rel = [r for r in releases() if git('rev-parse', '-q', '--verify', r[0] + '^{commit}').strip()]
    rel.append((BEFORE_VERSIONS, ''))
    entries = []
    head = features(None)
    newer, newer_ref = head, None
    for tag, date in rel[:KEEP + 1]:
        old = features(tag)
        if old is None:
            break
        added, changed = diff(old, newer)
        entries.append({'tag': newer_ref, 'date': newer_date if newer_ref else '', 'since': tag,
                        'new': added, 'changed': changed})
        newer, newer_ref, newer_date = old, tag, date
    entries = [e for e in entries if e['new'] or e['changed']][:KEEP]
    # Link every feature to the page it is on now.
    now = {}
    for (pg, name), (title, _) in head.items():
        now.setdefault(name, (pg, title))
    for e in entries:
        for f in e['new'] + e['changed']:
            if (f['page'], f['name']) not in head and f['name'] in now:
                f['page'], f['title'] = now[f['name']]
    OUT.write_text(json.dumps(entries, indent=1) + '\n')
    print(f'{OUT.relative_to(ROOT)}: {len(entries)} entries')

if __name__ == '__main__':
    main()
