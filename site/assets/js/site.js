const root = document.documentElement;
const modes = ['system', 'light', 'dark'];
const themeBtn = document.querySelector('[data-theme-toggle]');
function currentMode() { return root.dataset.theme || 'system'; }
function applyMode(m) {
  if (m === 'system') delete root.dataset.theme; else root.dataset.theme = m;
  try { m === 'system' ? localStorage.removeItem('theme') : localStorage.setItem('theme', m); } catch (e) {}
  themeBtn.dataset.mode = m;
  themeBtn.setAttribute('aria-label', 'Theme: ' + m);
  themeBtn.title = 'Theme: ' + m + ' (click to change)';
}
applyMode(currentMode());
themeBtn.addEventListener('click', () => applyMode(modes[(modes.indexOf(currentMode()) + 1) % 3]));

// Mobile menu
const menuBtn = document.querySelector('[data-menu]');
const scrim = document.querySelector('[data-scrim]');
function setMenu(open) {
  document.body.classList.toggle('nav-open', open);
  menuBtn.setAttribute('aria-expanded', String(open));
}
menuBtn.addEventListener('click', () => setMenu(!document.body.classList.contains('nav-open')));
scrim.addEventListener('click', () => setMenu(false));

// Keep the current page visible in the sidebar
document.querySelector('.side a.on')?.scrollIntoView({ block: 'center' });

// Image lightbox
const box = document.querySelector('[data-lightbox]');
const boxImg = box.querySelector('img');
const boxCap = box.querySelector('p');
const boxVid = box.querySelector('video');
function openBox(img) {
  boxImg.hidden = false; boxVid.hidden = true;
  boxImg.src = img.dataset.full || img.currentSrc || img.src;
  boxImg.alt = img.alt;
  const host = img.closest('.pair') || img;
  const shot = img.closest('.h-shot');
  const cap = host.closest('p')?.nextElementSibling || host.nextElementSibling;
  boxCap.textContent = shot ? shot.dataset.cap : cap && cap.querySelector && cap.querySelector('em:only-child') ? cap.textContent : img.alt;
  box.showModal();
}
document.querySelectorAll('.content img').forEach((img) => {
  if (img.closest('a') || img.closest('.hero h1')) return;
  img.classList.add('zoomable');
  img.tabIndex = 0;
  const open = () => openBox(img);
  img.addEventListener('click', open);
  img.addEventListener('keydown', (e) => { if (e.key === 'Enter') open(); });
});
// The home hero's clips open larger too, from the moment that was tapped.
document.querySelectorAll('.h-shot video').forEach((v) => v.addEventListener('click', () => {
  boxImg.hidden = true; boxVid.hidden = false;
  boxVid.poster = v.poster; boxVid.src = v.currentSrc || v.querySelector('source').src;
  boxVid.currentTime = v.currentTime;
  boxCap.textContent = v.closest('.h-shot').dataset.cap;
  box.showModal();
  boxVid.play().catch(() => {});
}));
box.addEventListener('click', (e) => { if (e.target !== boxVid) box.close(); });
box.addEventListener('close', () => { boxVid.pause(); boxVid.removeAttribute('src'); boxVid.load(); });

// Search (Pagefind, loaded on first use)
const searchBox = document.querySelector('[data-searchbox]');
const base = document.currentScript?.dataset.pagefind || document.querySelector('script[data-pagefind]').dataset.pagefind;
let ui;
async function openSearch() {
  if (!ui) {
    await new Promise((res, rej) => {
      const s = document.createElement('script');
      s.src = base + 'pagefind-ui.js';
      s.onload = res; s.onerror = rej;
      document.head.appendChild(s);
    }).catch(() => null);
    if (window.PagefindUI) {
      ui = new window.PagefindUI({ element: '#pagefind', showSubResults: true, showImages: false, resetStyles: false, autofocus: true });
    } else {
      document.getElementById('pagefind').textContent = 'Search is available on the published site.';
      ui = true;
    }
  }
  searchBox.showModal();
  searchBox.querySelector('input')?.focus();
}
document.querySelector('[data-search]').addEventListener('click', openSearch);
searchBox.addEventListener('click', (e) => { if (e.target === searchBox) searchBox.close(); });
document.addEventListener('keydown', (e) => {
  const typing = /input|textarea|select/i.test(document.activeElement?.tagName || '');
  if ((e.key === '/' && !typing) || (e.key.toLowerCase() === 'k' && (e.metaKey || e.ctrlKey))) {
    e.preventDefault();
    openSearch();
  }
});

// Before/after pairs: find images made of two equal halves split by a plain
// vertical bar, and offer a drag slider in place of side by side.
function findSplit(img) {
  const w = img.naturalWidth, h = img.naturalHeight;
  if (!w || w / h < 1.6) return null;
  const c = document.createElement('canvas');
  c.width = w; c.height = h;
  const g = c.getContext('2d', { willReadFrequently: true });
  g.drawImage(img, 0, 0);
  let d;
  try { d = g.getImageData(0, 0, w, h).data; } catch (e) { return null; }
  const step = Math.max(1, Math.floor(h / 160));
  const flat = (x) => {
    let s = 0, s2 = 0, n = 0;
    for (let y = 0; y < h; y += step) {
      const i = (y * w + x) * 4, v = d[i] * .3 + d[i + 1] * .59 + d[i + 2] * .11;
      s += v; s2 += v * v; n++;
    }
    const m = s / n;
    return Math.sqrt(Math.max(0, s2 / n - m * m)) < 4;
  };
  const lo = Math.floor(w * .44), hi = Math.ceil(w * .56);
  let a = -1, b = -1;
  for (let x = lo; x <= hi; x++) {
    if (flat(x)) { if (a < 0) a = x; b = x; } else if (a >= 0 && b - a < 40) break;
  }
  if (a < 0) return null;
  const left = a, right = w - b - 1;
  if (Math.abs(left - right) > w * 0.02) return null;
  // Reject three-panel images: no other full-height bar inside either half.
  for (const [p, q] of [[0.22, 0.42], [0.58, 0.78]]) {
    for (let x = Math.floor(w * p); x <= Math.ceil(w * q); x++) if (flat(x) && flat(x + 1)) return null;
  }
  const half = Math.min(left, right);
  // Baked labels: white text with a dark outline near each half's top-left.
  const lum = (x, y) => { const i = (y * w + x) * 4; return d[i] * .3 + d[i + 1] * .59 + d[i + 2] * .11; };
  const label = (x0) => {
    const X = Math.floor(half * 0.7), Y = Math.floor(h * 0.2);
    const pts = [];
    for (let y = 2; y < Y - 2; y++) for (let x = x0 + 6; x < x0 + X - 2; x++) {
      if (lum(x, y) < 228) continue;
      if (Math.min(lum(x - 2, y), lum(x + 2, y), lum(x, y - 2), lum(x, y + 2)) > 40) continue;
      pts.push([x, y]);
    }
    if (pts.length < 12) return null;
    // Keep the first line of text only: rows near the top-most hit, and
    // columns joined to the left-most hit without a wide gap.
    const y1 = Math.min(...pts.map((q) => q[1]));
    const line = pts.filter((q) => q[1] <= y1 + h * 0.08).sort((p, q) => p[0] - q[0]);
    const x1 = line[0][0], gap = Math.max(8, half * 0.04);
    let x2 = x1;
    for (const q of line) { if (q[0] - x2 > gap) break; x2 = Math.max(x2, q[0]); }
    const y2 = Math.max(...line.filter((q) => q[0] <= x2).map((q) => q[1]));
    // Labels drawn on a solid box: grow to the end of the box.
    const my = Math.round((y1 + y2) / 2);
    while (x2 + 1 < x0 + half - 1 && lum(x2 + 1, my) < 30 && Math.abs(lum(x2 + 1, my) - lum(x2 + 1, Math.max(0, y1 - 1))) < 12) x2++;
    const pad = Math.max(4, Math.round(h * 0.01));
    const cw = Math.min(x2 + pad, x0 + half) - x0, ch = Math.min(h, y2 + pad);
    if (x1 - x0 > half * 0.25 || cw > half * 0.95 || ch > h * 0.16) return null;
    return { x: 3, y: 0, w: cw - 3, h: ch };
  };
  return { a, b, w, h, labels: [label(0), label(b + 1)] };
}

function makeCompare(img, split) {
  const { a, b, w, h } = split;
  const half = Math.min(a, w - b - 1);
  const fig = document.createElement('div');
  fig.className = 'compare';
  fig.style.aspectRatio = `${half} / ${h}`;
  const src = img.currentSrc || img.src;
  const layer = (x0) => {
    const el = document.createElement('div');
    el.className = 'compare-layer';
    el.style.backgroundImage = `url("${src}")`;
    el.style.backgroundSize = `${(w / half) * 100}% 100%`;
    el.style.backgroundPosition = `${(x0 / (w - half)) * 100}% 0`;
    return el;
  };
  const after = layer(b + 1), before = layer(0), base = layer(0);
  before.classList.add('before');
  // Hide the right image's own label so it never peeks out beside the handle;
  // the left image shows through there and both labels are drawn as chips.
  const R = split.labels[1];
  if (R) {
    const lw = Math.min(100, ((R.x + R.w) / half) * 100 + 5), lh = Math.min(100, ((R.y + R.h) / h) * 100 + 2);
    after.style.clipPath = `polygon(${lw}% 0, 100% 0, 100% 100%, 0 100%, 0 ${lh}%, ${lw}% ${lh}%)`;
  }
  const handle = document.createElement('div');
  handle.className = 'compare-handle';
  handle.innerHTML = '<span aria-hidden="true">‹ ›</span>';
  const range = document.createElement('input');
  range.type = 'range'; range.min = 0; range.max = 100; range.value = 50; range.step = 0.5;
  range.className = 'compare-range';
  range.setAttribute('aria-label', 'Compare: ' + img.alt);
  fig.append(base, after, before, handle, range);
  split.labels.forEach((L, k) => {
    if (!L) return;
    const x0 = k ? b + 1 : 0;
    const chip = document.createElement('div');
    const crowded = split.labels[0] && split.labels[1] && (split.labels[0].w + split.labels[1].w) > half * 0.9;
    chip.className = 'compare-label ' + (k ? 'right' : 'left') + (k && crowded ? ' low' : '');
    chip.style.width = (L.w / half) * 100 + '%';
    chip.style.aspectRatio = `${L.w} / ${L.h}`;
    chip.style.top = (L.y / h) * 100 + '%';
    chip.style.backgroundImage = `url("${src}")`;
    chip.style.backgroundSize = `${(w / L.w) * 100}% ${(h / L.h) * 100}%`;
    chip.style.backgroundPosition = `${((x0 + L.x) / (w - L.w)) * 100}% ${(L.y / Math.max(1, h - L.h)) * 100}%`;
    fig.append(chip);
  });
  const set = (p) => { fig.style.setProperty('--pos', p + '%'); };
  set(50);
  range.addEventListener('input', () => set(range.value));
  const fromPointer = (e) => {
    const r = fig.getBoundingClientRect();
    const p = Math.min(100, Math.max(0, ((e.clientX - r.left) / r.width) * 100));
    range.value = p; set(p);
  };
  let drag = false;
  fig.addEventListener('pointerdown', (e) => { drag = true; fig.setPointerCapture(e.pointerId); fromPointer(e); });
  fig.addEventListener('pointermove', (e) => { if (drag || e.pointerType === 'mouse') fromPointer(e); });
  fig.addEventListener('pointerup', () => { drag = false; });
  return fig;
}

const pairMode = (() => { try { return localStorage.getItem('pairs') || 'slider'; } catch (e) { return 'slider'; } })();
function setupPair(img, probe) {
  const split = findSplit(probe || img);
  if (!split) return;
  const wrap = document.createElement('div');
  wrap.className = 'pair';
  img.replaceWith(wrap);
  const cmp = makeCompare(img, split);
  const bar = document.createElement('div');
  bar.className = 'pair-bar';
  bar.innerHTML = '<button type="button" data-v="slider">Slider</button><button type="button" data-v="side">Side by side</button><button type="button" data-v="zoom" aria-label="Enlarge">⤢</button>';
  wrap.append(cmp, img, bar);
  const show = (m) => {
    wrap.dataset.mode = m;
    bar.querySelectorAll('[data-v]').forEach((x) => x.setAttribute('aria-pressed', String(x.dataset.v === m)));
  };
  show(pairMode);
  bar.addEventListener('click', (e) => {
    const v = e.target.closest('[data-v]')?.dataset.v;
    if (!v) return;
    if (v === 'zoom') { openBox(img); return; }
    show(v);
    try { localStorage.setItem('pairs', v); } catch (err) {}
    document.querySelectorAll('.pair').forEach((p) => { if (p !== wrap) { p.dataset.mode = v; p.querySelectorAll('[data-v]').forEach((x) => x.setAttribute('aria-pressed', String(x.dataset.v === v))); } });
  });
}
document.querySelectorAll('.content img.zoomable').forEach((img) => {
  // The home hero and release pages have no pairs, so skip loading their originals.
  if (img.closest('.h-shot, [data-nosplit]')) return;
  // Find the split on the original frame: resized copies blur the divider.
  const go = () => {
    if (!img.dataset.full || img.naturalWidth >= +img.getAttribute('width')) { setupPair(img); return; }
    if (img.naturalWidth / img.naturalHeight < 1.6) return;
    if (findSplit(img)) { setupPair(img); return; }
    const probe = new Image();
    probe.onload = () => setupPair(img, probe);
    probe.src = img.dataset.full;
  };
  if (img.complete && img.naturalWidth) go();
  else img.addEventListener('load', go, { once: true });
});

// On this page: highlight the topic being read.
(() => {
  const links = [...document.querySelectorAll('.toc a')];
  if (!links.length) return;
  const heads = links.map(a => document.getElementById(decodeURIComponent(a.hash.slice(1)))).filter(Boolean);
  const update = () => {
    let cur = 0;
    heads.forEach((h, i) => { if (h.getBoundingClientRect().top < 140) cur = i; });
    if (innerHeight + scrollY >= document.body.scrollHeight - 4) cur = heads.length - 1;
    links.forEach((a, i) => a.classList.toggle('on', i === cur));
  };
  addEventListener('scroll', update, { passive: true });
  update();
})();

// Settings page: filter box and tabs.
(() => {
  const box = document.querySelector('[data-set-filter]');
  if (!box) return;
  const sections = [...document.querySelectorAll('[data-set-section]')];
  const tabs = [...document.querySelectorAll('[data-set-tab]')];
  const count = document.querySelector('[data-set-count]');
  const empty = document.querySelector('[data-set-empty]');
  const area = document.querySelector('[data-set-area]');
  const off = document.querySelector('[data-set-off]');
  let tab = 'all';
  const run = () => {
    const words = box.value.toLowerCase().split(/\s+/).filter(Boolean);
    let shown = 0, total = 0;
    for (const s of sections) {
      const on = tab === 'all' || s.dataset.setSection === tab;
      let n = 0;
      for (const r of s.querySelectorAll('tbody tr')) {
        total += on ? 1 : 0;
        const t = r.dataset.text || (r.dataset.text = r.textContent.toLowerCase().replace(/_/g, ' ') + ' ' + r.textContent.toLowerCase());
        const ok = on && words.every(w => t.includes(w)) && (!area.value || r.dataset.area === area.value) && (!off.checked || r.hasAttribute('data-off'));
        r.hidden = !ok; n += ok ? 1 : 0;
      }
      s.hidden = !n; shown += n;
    }
    count.textContent = (words.length || area.value || off.checked) ? `${shown} of ${total} settings` : `${total} settings`;
    empty.hidden = shown > 0;
  };
  box.addEventListener('input', run);
  area.addEventListener('change', run);
  off.addEventListener('change', run);
  tabs.forEach(b => b.addEventListener('click', () => {
    tab = b.dataset.setTab; tabs.forEach(x => x.classList.toggle('on', x === b)); run();
  }));
  const q = new URLSearchParams(location.search).get('q');
  if (q) box.value = q;
  run();
})();

// Feature pages: link setting names to their row on the settings page.
(() => {
  const el = document.getElementById('setmap');
  if (!el) return;
  let pairs; try { pairs = JSON.parse(el.textContent); } catch (e) { return; }
  const page = location.pathname.split('/').filter(Boolean).pop();
  const map = new Map();
  for (let i = 0; i + 2 < pairs.length; i += 3) {
    const name = pairs[i], id = pairs[i + 1], pg = pairs[i + 2];
    const k = name.trim();
    if (!k || (map.has(k) && !(pg && pg === page))) continue;
    map.set(k, id);
  }
  const base = el.dataset.url;
  document.querySelectorAll('.prose code').forEach((c) => {
    if (c.closest('a, pre')) return;
    const id = map.get(c.textContent.trim());
    if (!id) return;
    const a = document.createElement('a');
    a.className = 'setlink'; a.href = base + '#' + id; a.title = 'In the settings table';
    c.replaceWith(a); a.appendChild(c);
  });
})();

// Copy buttons on code blocks.
(() => {
  document.querySelectorAll('.prose pre').forEach((pre) => {
    const wrap = document.createElement('div');
    wrap.className = 'pre-wrap';
    pre.replaceWith(wrap); wrap.appendChild(pre);
    const b = document.createElement('button');
    b.className = 'iconbtn copy'; b.type = 'button'; b.setAttribute('aria-label', 'Copy');
    const icon = '<svg viewBox="0 0 24 24" width="16" height="16" aria-hidden="true"><rect x="9" y="9" width="11" height="11" rx="2" fill="none" stroke="currentColor" stroke-width="2"/><path d="M5 15V6a2 2 0 0 1 2-2h9" fill="none" stroke="currentColor" stroke-width="2"/></svg>';
    const tick = '<svg viewBox="0 0 24 24" width="16" height="16" aria-hidden="true"><path d="m5 12 5 5 9-10" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/></svg>';
    b.innerHTML = icon;
    b.addEventListener('click', async () => {
      try { await navigator.clipboard.writeText(pre.innerText.replace(/\n$/, '')); } catch (e) { return; }
      b.innerHTML = tick; b.classList.add('done'); b.setAttribute('aria-label', 'Copied');
      setTimeout(() => { b.innerHTML = icon; b.classList.remove('done'); b.setAttribute('aria-label', 'Copy'); }, 1500);
    });
    wrap.appendChild(b);
  });
})();

// Settings page: show a linked row even if a filter would hide it.
(() => {
  const go = () => {
    const id = decodeURIComponent(location.hash.slice(1));
    const row = id && document.getElementById(id);
    if (!row || row.tagName !== 'TR') return;
    const box = document.querySelector('[data-set-filter]');
    if (row.hidden && box) { box.value = ''; box.dispatchEvent(new Event('input')); }
    const all = document.querySelector('[data-set-tab="all"]');
    if (row.closest('[hidden]') && all) all.click();
    row.scrollIntoView({ block: 'start' });
  };
  window.addEventListener('hashchange', go);
  if (location.hash) requestAnimationFrame(go);
})();

// Downloads: mark the build for this system.
(() => {
  const items = document.querySelectorAll('.dl-row');
  if (!items.length) return;
  const ua = navigator.userAgent, plat = (navigator.userAgentData && navigator.userAgentData.platform) || navigator.platform || '';
  let os = '';
  if (/Win/i.test(plat) || /Windows/.test(ua)) os = 'windows';
  else if (/Mac/i.test(plat) || /Mac OS X/.test(ua)) { if (!/iPhone|iPad/.test(ua)) os = 'macos'; }
  else if (/Linux/i.test(plat) || /Linux/.test(ua)) { if (!/Android/.test(ua)) os = /aarch64|arm64|armv8/i.test(plat + ua) ? 'linux-arm64' : 'linux-x64'; }
  items.forEach((a) => { if (a.dataset.os === os) a.classList.add('mine'); });
})();



// Feature pages: each bold feature name gets its own link (#name, as Hugo's anchorize).
(() => {
  const prose = document.querySelector('.prose');
  if (!prose || !document.querySelector('.eyebrow')) return;
  const slug = (t) => t.trim().toLowerCase().replace(/\s+/g, '-').replace(/[^\p{L}\p{N}_-]/gu, '');
  prose.querySelectorAll(':scope > ul > li').forEach((li) => {
    let host = li;
    if (li.firstElementChild && li.firstElementChild.tagName === 'P' && li.firstChild === li.firstElementChild) host = li.firstElementChild;
    const b = host.firstElementChild;
    if (!b || b.tagName !== 'STRONG' || host.firstChild !== b) return;
    const id = slug(b.textContent);
    if (!id || document.getElementById(id)) return;
    li.id = id;
    li.classList.add('feat');
    const a = document.createElement('a');
    a.className = 'anchor'; a.href = '#' + id; a.textContent = '#';
    a.setAttribute('aria-label', 'Link to this feature'); a.setAttribute('data-pagefind-ignore', '');
    li.prepend(a);
  });
  const id = decodeURIComponent(location.hash.slice(1));
  const el = id && document.getElementById(id);
  if (el && el.classList.contains('feat')) requestAnimationFrame(() => el.scrollIntoView({ block: 'start' }));
})();

// Long setting names break after "/" and "_" instead of mid-word.
(() => {
  document.querySelectorAll('.prose code, .set-table code').forEach((c) => {
    if (c.children.length || c.textContent.length < 24 || c.closest('pre')) return;
    c.innerHTML = c.textContent.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/([/_.])/g, '$1<wbr>');
  });
})();

// Long feature lines: show the first sentence or two, fold the rest behind "More".
(() => {
  const words = (t) => (t.match(/\S+/g) || []).length;
  document.querySelectorAll('.prose.blocks li.feat > p:first-of-type').forEach((p) => {
    const text = p.textContent;
    if (words(text) <= 45) return;
    // Walk text nodes to find a cut after at least 18 words: a sentence end, else "; ".
    const walker = document.createTreeWalker(p, NodeFilter.SHOW_TEXT);
    let seen = 0, cut = null;
    for (const pass of [/[.!?](?=\s+[A-Z])/g, /;(?=\s)/g]) {
      walker.currentNode = p; seen = 0;
      let n;
      while ((n = walker.nextNode())) {
        if (n.parentElement.closest('code')) { seen += words(n.data); continue; }
        pass.lastIndex = 0; let m;
        while ((m = pass.exec(n.data))) {
          const before = seen + words(n.data.slice(0, m.index + 1));
          if (before >= 18 && words(text) - before >= 12) { cut = { node: n, at: m.index + 1 }; break; }
        }
        if (cut) break;
        seen += words(n.data);
      }
      if (cut) break;
    }
    if (!cut) return;
    const range = document.createRange();
    range.setStart(cut.node, cut.at);
    range.setEnd(p, p.childNodes.length);
    const rest = document.createElement('span');
    rest.className = 'f-rest';
    rest.append(range.extractContents());
    rest.hidden = true;
    const btn = document.createElement('button');
    btn.type = 'button'; btn.className = 'f-more'; btn.textContent = 'More';
    btn.setAttribute('aria-expanded', 'false');
    btn.addEventListener('click', () => {
      rest.hidden = !rest.hidden;
      btn.textContent = rest.hidden ? 'More' : 'Less';
      btn.setAttribute('aria-expanded', String(!rest.hidden));
    });
    p.append(rest, ' ', btn);
  });
})();

// Home hero: crossfade through the shots every 7 s; bars and arrow keys
// jump, hover pauses.
// A shot with data-ms stays that long, and its clip plays from the start.
// Reduced motion: no timer, the first shot holds and the bars still switch.
document.querySelectorAll('[data-fade]').forEach(fig => {
  const still = matchMedia('(prefers-reduced-motion: reduce)').matches;
  const shots = [...fig.querySelectorAll('.h-shot')], cap = fig.querySelector('figcaption');
  if (shots.length < 2) return;
  const dots = document.createElement('div'); dots.className = 'h-dots';
  fig.querySelector('.h-frame').append(dots);
  let cur = 0, timer = null, ahead = null, hover = false, left = 7000, since = 0;
  const bars = shots.map((s, i) => {
    const b = document.createElement('button'); b.type = 'button';
    b.setAttribute('aria-label', 'Show shot ' + (i + 1) + ': ' + s.dataset.area);
    b.onclick = () => show(i); dots.append(b); return b;
  });
  const next = (ms) => { clearTimeout(timer); left = ms; since = Date.now(); if (!still && !hover) timer = setTimeout(() => show((cur + 1) % shots.length), ms); };
  function show(i) {
    cur = i;
    shots.forEach((s, j) => {
      s.classList.toggle('on', j === i);
      const v = s.querySelector('video');
      if (v) { if (j === i && !still) { if (s.dataset.ms) v.currentTime = 0; v.play().catch(() => {}); } else if (j !== i) v.pause(); }
    });
    bars.forEach((b, j) => { b.classList.toggle('done', j < i); b.classList.remove('on'); });
    void bars[i].offsetWidth; bars[i].classList.add('on');
    const s = shots[i], ms = +s.dataset.ms || 7000; bars[i].style.setProperty('--ms', ms + 'ms'); cap.textContent = s.dataset.cap + ' ';
    const a = document.createElement('a'); a.href = s.dataset.href; a.textContent = s.dataset.area + ' \u2192'; cap.append(a);
    next(ms);
    // Fetch the next clip shortly before its turn, not at page load.
    clearTimeout(ahead);
    const nv = shots[(i + 1) % shots.length].querySelector('video');
    if (nv && !still) ahead = setTimeout(() => { nv.preload = 'auto'; }, Math.max(0, ms - 4000));
  }
  fig.addEventListener('mouseenter', () => { hover = true; fig.classList.add('paused'); clearTimeout(timer); left = Math.max(0, left - (Date.now() - since)); });
  fig.addEventListener('mouseleave', () => { hover = false; fig.classList.remove('paused'); next(left); });
  // Left and right arrow keys step through the shots while the hero is in view,
  // unless a field, a slider, a clip or an open dialog has the keys.
  document.addEventListener('keydown', (e) => {
    if ((e.key !== 'ArrowLeft' && e.key !== 'ArrowRight') || e.defaultPrevented || e.metaKey || e.ctrlKey || e.altKey || e.shiftKey) return;
    if (document.querySelector('dialog[open]') || e.target.closest?.('input,textarea,select,video,[contenteditable],[role="slider"]')) return;
    const r = fig.getBoundingClientRect();
    if (r.bottom <= 0 || r.top >= innerHeight) return;
    e.preventDefault();
    show((cur + (e.key === 'ArrowRight' ? 1 : shots.length - 1)) % shots.length);
  });
  show(0);
});

// Reduced motion: hold looping clips on their first frame.
if (matchMedia('(prefers-reduced-motion: reduce)').matches) {
  document.querySelectorAll('video[autoplay]').forEach(v => { v.removeAttribute('autoplay'); v.pause(); });
}

// Renderer switch: each feature line carries data-r, four letters for path
// traced, Forward+, Mobile and Compatibility (Y draws, N does not, ? not
// checked yet; site/tools/renderers.py). Lines a renderer does not draw fold
// away; the choice is remembered and can be set with ?renderer=m.
{
  const keys = ['p', 'f', 'm', 'c'];
  const names = {p: 'Path traced', f: 'Forward+', m: 'Mobile', c: 'Compatibility'};
  const notes = {
    p: 'Path traced: Forward+ with the path tracer on, on Windows and Linux.',
    f: 'Forward+: desktop, on Vulkan and Direct3D 12.',
    m: 'Mobile: Android and iOS, and desktop; Vulkan and Metal.',
    c: 'Compatibility: Web and older devices; OpenGL.'
  };
  const picks = document.querySelectorAll('[data-pf-pick]');
  const feats = [...document.querySelectorAll('li.feat[data-r]')];
  for (const li of feats) {
    const r = li.dataset.r;
    if (!r.includes('N')) continue;
    const yes = keys.filter((k, i) => r[i] === 'Y').map((k) => names[k]);
    const s = document.createElement('span');
    s.className = 'pfs'; s.dataset.pagefindIgnore = '';
    s.textContent = yes.length ? yes.join(', ') : 'Not ' + keys.filter((k, i) => r[i] === 'N').map((k) => names[k].toLowerCase()).join(', ');
    li.querySelector('.fname')?.insertBefore(s, li.querySelector('.fname .anchor'));
  }
  const note = document.createElement('p');
  note.className = 'pf-note'; note.hidden = true;
  if (feats.length) document.getElementById('main')?.prepend(note);
  const apply = (f) => {
    for (const b of document.querySelectorAll('[data-pf-pick] button')) b.setAttribute('aria-pressed', String(b.dataset.pf === f));
    const i = keys.indexOf(f);
    let hid = 0;
    for (const li of feats) {
      const off = i >= 0 && li.dataset.r[i] === 'N';
      li.classList.toggle('pf-off', off); hid += off;
    }
    note.hidden = i < 0;
    if (i >= 0) note.textContent = notes[f] + (hid ? ' ' + hid + (hid === 1 ? ' line it does not draw is' : ' lines it does not draw are') + ' hidden.' : '');
    try { localStorage.setItem('renderer', f); } catch (e) {}
  };
  for (const pick of picks) pick.addEventListener('click', (e) => { const b = e.target.closest('button'); if (b) apply(b.dataset.pf); });
  let saved = '';
  try { saved = localStorage.getItem('renderer') || ''; } catch (e) {}
  const q = new URLSearchParams(location.search).get('renderer');
  if (q !== null && (q === '' || keys.includes(q))) saved = q;
  if (!keys.includes(saved)) saved = '';
  apply(saved);
}

// Demos page: a clip plays while it is on screen, and loads a screen ahead.
(() => {
  const laps = [...document.querySelectorAll('video[data-lap]')];
  if (!laps.length) return;
  if (matchMedia('(prefers-reduced-motion: reduce)').matches) { laps.forEach(v => { v.controls = true; }); return; }
  const near = new IntersectionObserver((es) => es.forEach(e => { if (e.isIntersecting) { e.target.preload = 'auto'; near.unobserve(e.target); } }), { rootMargin: '100% 0px' });
  const seen = new IntersectionObserver((es) => es.forEach(e => { if (e.isIntersecting) e.target.play().catch(() => {}); else e.target.pause(); }), { threshold: 0.05 });
  laps.forEach(v => { near.observe(v); seen.observe(v); });
})();

// A demo's opening: a looping clip with transparency, so the title stands in
// the sky behind the ship. Safari and other browsers share no video format with
// an alpha channel, so the clip carries it as a second picture under the first
// (colour over black, then opacity at half height) and WebGL joins the two. The
// still stays for reduced motion, data saving, slow links and no WebGL.
(() => {
  const stage = document.querySelector('[data-scene]'), box = stage?.querySelector('.x-scene');
  const net = navigator.connection || {};
  if (!box || matchMedia('(prefers-reduced-motion: reduce)').matches || net.saveData || /2g|3g/.test(net.effectiveType || '')) return;
  const kind = matchMedia('(max-width: 860px)').matches ? 'tall' : 'wide';
  const cv = document.createElement('canvas'), v = document.createElement('video');
  const gl = cv.getContext('webgl', { alpha: true, premultipliedAlpha: true, antialias: false });
  if (!gl) return;
  cv.setAttribute('aria-hidden', 'true'); v.setAttribute('aria-hidden', 'true'); v.tabIndex = -1;
  v.muted = v.loop = v.playsInline = true; v.setAttribute('muted', ''); v.setAttribute('playsinline', ''); v.preload = 'auto';
  for (const [ext, type] of [['av1.mp4', 'video/mp4; codecs="av01.0.12M.08"'], ['mp4', 'video/mp4']]) {
    const s = document.createElement('source'); s.src = stage.dataset.scene + '-' + kind + '.' + ext; s.type = type; v.append(s);
  }
  let loc, on = false;
  const setup = () => {
    const sh = (t, src) => { const s = gl.createShader(t); gl.shaderSource(s, src); gl.compileShader(s); return s; };
    const p = gl.createProgram();
    gl.attachShader(p, sh(gl.VERTEX_SHADER, 'attribute vec2 a;varying vec2 u;void main(){u=vec2(a.x*.5+.5,.5-a.y*.5);gl_Position=vec4(a,0.,1.);}'));
    // u runs from the top; s: the colour's share of the frame's height; the opacity fills the rest.
    gl.attachShader(p, sh(gl.FRAGMENT_SHADER, 'precision highp float;varying vec2 u;uniform sampler2D t;uniform vec2 s;void main(){vec3 c=texture2D(t,vec2(u.x,min(u.y*s.x,s.x-s.y))).rgb;float a=texture2D(t,vec2(u.x,max(s.x+s.y,s.x+u.y*(1.-s.x)))).r;a=clamp((a-.02)/.96,0.,1.);gl_FragColor=vec4(min(c,vec3(a)),a);}'));
    gl.linkProgram(p); gl.useProgram(p);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(0); gl.bindAttribLocation(p, 0, 'a'); gl.vertexAttribPointer(gl.getAttribLocation(p, 'a'), 2, gl.FLOAT, false, 0, 0);
    gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
    for (const k of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, k, gl.CLAMP_TO_EDGE);
    for (const k of [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER]) gl.texParameteri(gl.TEXTURE_2D, k, gl.LINEAR);
    loc = gl.getUniformLocation(p, 's');
  };
  const draw = () => {
    if (v.readyState >= 2 && !gl.isContextLost()) {
      const w = v.videoWidth, h = v.videoHeight, top = Math.round(h * 2 / 3);
      if (cv.width !== w) { cv.width = w; cv.height = top; gl.viewport(0, 0, w, top); gl.uniform2f(loc, 2 / 3, 1 / h); }
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGB, gl.RGB, gl.UNSIGNED_BYTE, v);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
      box.classList.add('live');
    }
    if (on) next();
  };
  const next = () => v.requestVideoFrameCallback ? v.requestVideoFrameCallback(draw) : requestAnimationFrame(draw);
  setup();
  cv.addEventListener('webglcontextlost', (e) => { e.preventDefault(); box.classList.remove('live'); });
  cv.addEventListener('webglcontextrestored', () => { cv.width = 1; setup(); });
  box.append(v, cv);
  new IntersectionObserver((es) => es.forEach(e => {
    if (e.isIntersecting && !on) { on = true; v.play().then(next, () => { on = false; }); }
    else if (!e.isIntersecting && on) { on = false; v.pause(); }
  })).observe(stage);
})();
