#!/usr/bin/env node
// Generates the original, local-only visual & audio assets used by the launcher frontend.
// Usage: node scripts/make-web-assets.mjs
// Outputs: web/assets/backgrounds/*.svg, web/assets/icon.svg, web/assets/audio/daybreak.wav
import { mkdirSync, writeFileSync, statSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const WEB = join(ROOT, 'web', 'assets');
const BG = join(WEB, 'backgrounds');
const AUDIO = join(WEB, 'audio');
mkdirSync(BG, { recursive: true });
mkdirSync(AUDIO, { recursive: true });

/* ------------------------------------------------------------------ helpers */
function mulberry32(a) {
  return function () {
    a |= 0; a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const f = (n) => Math.round(n * 10) / 10;
const W = 1600, H = 900;

function lg(id, stops, x1 = 0, y1 = 0, x2 = 0, y2 = 1) {
  return `<linearGradient id="${id}" x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}">${stops
    .map(([o, c, a = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${a}"/>`).join('')}</linearGradient>`;
}
function rg(id, stops, cx = 0.5, cy = 0.5, r = 0.5) {
  return `<radialGradient id="${id}" cx="${cx}" cy="${cy}" r="${r}">${stops
    .map(([o, c, a = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${a}"/>`).join('')}</radialGradient>`;
}
function blur(id, dev, pad = 35) {
  return `<filter id="${id}" x="-${pad}%" y="-${pad}%" width="${100 + pad * 2}%" height="${100 + pad * 2}%"><feGaussianBlur stdDeviation="${dev}"/></filter>`;
}
function stars(seed, count, { x0 = 0, x1 = W, y0 = 0, y1 = H * 0.6, maxR = 1.5, color = '#eaf4ff', minA = 0.15, maxA = 0.85, glow = 0 } = {}) {
  const r = mulberry32(seed); let s = '';
  for (let i = 0; i < count; i++) {
    const x = f(x0 + r() * (x1 - x0)), y = f(y0 + Math.pow(r(), 1.4) * (y1 - y0));
    const rad = (0.35 + Math.pow(r(), 3) * maxR).toFixed(2);
    const a = (minA + r() * (maxA - minA)).toFixed(2);
    s += `<circle cx="${x}" cy="${y}" r="${rad}" fill="${color}" opacity="${a}"/>`;
    if (glow && r() < glow) s += `<circle cx="${x}" cy="${y}" r="${f(rad * 4)}" fill="${color}" opacity="0.12"/>`;
  }
  return s;
}
// Builds a rugged ridge path across the full width ending at `base`.
function ridge(seed, { base, amp = 70, steps = 22, rough = 0.55, bias = 0, offset = 0 } = {}) {
  const r = mulberry32(seed);
  const pts = [];
  for (let i = 0; i <= steps; i++) {
    const x = (W / steps) * i + (i === 0 || i === steps ? 0 : (r() - 0.5) * (W / steps) * 0.5);
    const wave = Math.sin((i + offset) * 0.55 + seed) * 0.35 + Math.sin((i + offset) * 0.21 + seed * 0.3) * 0.3;
    const peak = -amp * (0.35 + Math.abs(Math.sin((i + offset) * 0.9 + seed)) * 0.55 + wave * 0.35 + (r() - 0.5) * rough * 0.3) + bias;
    pts.push([Math.max(0, Math.min(W, x)), base + peak]);
  }
  let d = `M0,${H} L${f(pts[0][0])},${f(pts[0][1])}`;
  for (let i = 1; i < pts.length; i++) {
    const [px, py] = pts[i - 1], [x, y] = pts[i];
    const mx = (px + x) / 2;
    d += ` Q${f(px)},${f(py)} ${f(mx)},${f((py + y) / 2)}`;
    d += ` L${f(x)},${f(y)}`;
  }
  d += ` L${W},${H} Z`;
  return d;
}
function waves(seed, y, count, amp, len, color, opacity = 0.3) {
  const r = mulberry32(seed); let s = '';
  for (let i = 0; i < count; i++) {
    const yy = y + i * (10 + r() * 9), w = f(len * (0.5 + r() * 1.2));
    const x = f(r() * (W - w));
    s += `<path d="M${x},${f(yy)} q${f(w * 0.25)},-${f(amp)} ${f(w * 0.5)},0 t${f(w * 0.5)},0" fill="none" stroke="${color}" stroke-width="${f(1 + r() * 2)}" stroke-linecap="round" opacity="${(opacity * (0.35 + r() * 0.65)).toFixed(2)}"/>`;
  }
  return s;
}
function birds(seed, x, y, n, color, scale = 1) {
  const r = mulberry32(seed); let s = '';
  for (let i = 0; i < n; i++) {
    const bx = f(x + (r() - 0.5) * 260 * scale), by = f(y + (r() - 0.5) * 110 * scale), w = f((7 + r() * 9) * scale), h = f((3 + r() * 4) * scale);
    s += `<path d="M${f(bx - w)},${f(by - h * 0.4)} q${f(w * 0.5)},-${f(h)} ${f(w)},${f(h * 0.4)} q${f(w * 0.5)},-${f(h)} ${f(w)},-${f(h * 0.4)}" fill="none" stroke="${color}" stroke-width="${f(1.3 * scale)}" stroke-linecap="round" opacity="${(0.35 + r() * 0.4).toFixed(2)}"/>`;
  }
  return s;
}
function svg(defs, body, title) {
  const out = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" width="${W}" height="${H}" preserveAspectRatio="xMidYMid slice"><title>${title}</title><defs>${defs}</defs>${body}</svg>`;
  // lightweight minification: drop ".0" tails and redundant whitespace between tags
  return out.replace(/(\d)\.0(?=["\s,])/g, '$1').replace(/>\s+</g, '><').replace(/\s{2,}/g, ' ');
}
function vignette(id = 'vg', strength = 0.5) {
  return `<radialGradient id="${id}" cx="0.5" cy="0.45" r="0.78"><stop offset="0.5" stop-color="#000" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity="${strength}"/></radialGradient>`;
}
function bottomShade(id = 'bs', color = '#03060f', strength = 0.55) {
  return lg(id, [[0, color, 0], [0.65, color, strength * 0.4], [1, color, strength]]);
}
// Fir tree silhouette along a baseline.
function firs(seed, { base, count, hMin = 40, hMax = 110, color = '#04110f', opacity = 0.85, x0 = 0, x1 = W } = {}) {
  const r = mulberry32(seed); let s = '';
  for (let i = 0; i < count; i++) {
    const x = f(x0 + r() * (x1 - x0)), h = f(hMin + r() * (hMax - hMin)), y = base + (r() - 0.5) * 10, w = f(h * (0.26 + r() * 0.08));
    s += `<path d="M${x},${f(y - h)} L${f(x + w)},${f(y - h * 0.52)} L${f(x + w * 0.55)},${f(y - h * 0.54)} L${f(x + w * 1.05)},${f(y - h * 0.2)} L${f(x + w * 0.5)},${f(y - h * 0.22)} L${f(x + w * 1.25)},${f(y)} L${f(x - w * 1.25)},${f(y)} L${f(x - w * 0.5)},${f(y - h * 0.22)} L${f(x - w * 1.05)},${f(y - h * 0.2)} L${f(x - w * 0.55)},${f(y - h * 0.54)} L${f(x - w)},${f(y - h * 0.52)} Z" fill="${color}" opacity="${opacity}"/>`;
  }
  return s;
}
function blossom(x, y, size, color, opacity = 0.9) {
  let p = '';
  for (let i = 0; i < 5; i++) {
    const a = (i / 5) * Math.PI * 2 - Math.PI / 2;
    const px = x + Math.cos(a) * size * 0.55, py = y + Math.sin(a) * size * 0.55;
    p += `<ellipse cx="${f(px)}" cy="${f(py)}" rx="${f(size * 0.42)}" ry="${f(size * 0.3)}" transform="rotate(${f((a * 180) / Math.PI + 90)} ${f(px)} ${f(py)})" fill="${color}" opacity="${opacity}"/>`;
  }
  p += `<circle cx="${f(x)}" cy="${f(y)}" r="${f(size * 0.16)}" fill="#ffe7b0" opacity="${opacity}"/>`;
  return p;
}

/* ================================================================ AURORA */
function sceneAurora() {
  const defs = [
    lg('sky', [[0, '#030816'], [0.38, '#071a33'], [0.66, '#0c3147'], [0.8, '#15505a'], [1, '#0a2434']]),
    rg('glow', [[0, '#7dffd0', 0.42], [0.4, '#2bb6a8', 0.16], [1, '#2bb6a8', 0]], 0.56, 0.62, 0.6),
    lg('au1', [[0, '#7dffe0', 0], [0.15, '#7dffe0', 0.85], [0.55, '#39d6b6', 0.5], [1, '#1a7ca8', 0]]),
    lg('au2', [[0, '#a7ffd8', 0], [0.2, '#8bf7c6', 0.6], [0.6, '#2bb0d8', 0.3], [1, '#2b5f9c', 0]]),
    lg('au3', [[0, '#7fb4ff', 0], [0.3, '#7fb4ff', 0.35], [0.7, '#3a6fd0', 0.2], [1, '#26337a', 0]]),
    rg('moon', [[0, '#e8fbff', 0.95], [0.25, '#bfeaff', 0.45], [1, '#bfeaff', 0]], 0.5, 0.5, 0.5),
    lg('m1', [[0, '#16394b'], [1, '#0a1c29']]),
    lg('m2', [[0, '#234f5e'], [0.35, '#133441'], [1, '#07131d']]),
    lg('m3', [[0, '#0d2735'], [1, '#040b12']]),
    lg('lake', [[0, '#0a2434'], [0.4, '#071a2a'], [1, '#030913']]),
    lg('reflection', [[0, '#7dffe0', 0.5], [0.5, '#39d6b6', 0.12], [1, '#39d6b6', 0]]),
    rg('snow', [[0, '#d6fff2', 0.5], [1, '#d6fff2', 0]], 0.5, 0.5, 0.5),
    blur('b1', 20, 40), blur('b2', 10, 40), blur('b3', 3), blur('b4', 26, 50),
    vignette('vg', 0.55), lg('bs', [[0, '#02060e', 0], [1, '#02060e', 0.62]]),
  ];
  let b = '';
  b += `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  b += `<rect width="${W}" height="${H}" fill="url(#glow)"/>`;
  b += stars(11, 175, { y1: 520, glow: 0.05 });
  // Milky band of faint stars
  b += `<g transform="rotate(-18 800 220)" opacity="0.5">${stars(19, 100, { x0: 0, x1: W, y0: 120, y1: 330, maxR: 1.1 })}</g>`;
  // moon
  b += `<circle cx="1225" cy="168" r="150" fill="url(#moon)" opacity="0.55"/><circle cx="1225" cy="168" r="34" fill="#eefcff" opacity="0.92"/><circle cx="1214" cy="160" r="6" fill="#cfe9f0" opacity="0.35"/><circle cx="1236" cy="178" r="4" fill="#cfe9f0" opacity="0.3"/>`;
  // Aurora curtains
  const curtain = (x, w, top, mid, bottom, fill, op, seed) => {
    const r = mulberry32(seed);
    let d = `M${x - w},${bottom} C${x - w * 0.7},${mid} ${x - w * 0.55},${top + 60} ${x - w * 0.22},${top}`;
    const rays = [];
    const n = 9;
    for (let i = 0; i <= n; i++) {
      const yy = top + ((bottom - top) / n) * i + (r() - 0.5) * 26;
      const xx = x - w * 0.22 + (i / n) * w * 0.5 + Math.sin(i * 1.7 + seed) * 26;
      rays.push([xx, yy]);
    }
    for (let i = 1; i <= n; i++) {
      const [px, py] = rays[i - 1], [cx, cy] = rays[i];
      d += ` Q${f(px - 18)},${f((py + cy) / 2 + 20)} ${f(cx)},${f(cy)}`;
    }
    const last = rays[rays.length - 1];
    d += ` C${f(last[0] + w * 0.35)},${mid} ${f(x + w * 0.8)},${f(mid + 230)} ${f(x + w * 1.05)},${bottom} Z`;
    return `<path d="${d}" fill="${fill}" opacity="${op}" filter="url(#b2)"/>`;
  };
  b += `<g filter="url(#b1)" opacity="0.95">`;
  b += curtain(520, 290, 60, 300, 620, 'url(#au1)', 0.95, 3);
  b += curtain(840, 230, 140, 380, 640, 'url(#au2)', 0.85, 8);
  b += curtain(310, 210, 210, 440, 640, 'url(#au3)', 0.8, 12);
  b += curtain(1120, 230, 100, 360, 640, 'url(#au1)', 0.55, 17);
  b += `</g>`;
  // elongated bright streaks
  b += `<g filter="url(#b3)" opacity="0.5"><path d="M300,260 C460,140 560,90 700,66" fill="none" stroke="#c6fff0" stroke-width="5"/><path d="M655,210 C760,130 870,90 960,92" fill="none" stroke="#a8ffe7" stroke-width="3"/></g>`;
  // Distant ridges
  b += `<path d="${ridge(31, { base: 590, amp: 120, bias: -35, steps: 18 })}" fill="url(#m1)"/>`;
  b += `<path d="${ridge(37, { base: 625, amp: 80, bias: -20, steps: 20, offset: 4 })}" fill="url(#m2)"/>`;
  // snow highlights on second ridge
  b += `<path d="${ridge(37, { base: 625, amp: 62, bias: -26, steps: 20, offset: 4 })}" fill="url(#snow)" opacity="0.35"/>`;
  // Lake
  b += `<rect x="0" y="636" width="${W}" height="${H - 636}" fill="url(#lake)"/>`;
  b += `<rect x="0" y="632" width="${W}" height="5" fill="#8fffe6" opacity="0.25" filter="url(#b3)"/>`;
  // water shimmer + aurora reflection
  b += `<g transform="translate(0 636) scale(1 0.34)">${''}</g>`;
  b += waves(41, 648, 22, 2.4, 240, '#7dffe0', 0.28);
  b += waves(43, 660, 18, 2.2, 320, '#9fe8ff', 0.16);
  b += `<g filter="url(#b4)" opacity="0.6"><path d="M300,650 L780,650 L700,880 L420,880 Z" fill="url(#reflection)"/></g>`;
  // moon reflection
  b += `<g opacity="0.55" filter="url(#b3)"><rect x="1198" y="642" width="54" height="4" rx="2" fill="#d9f7ff"/><rect x="1210" y="654" width="32" height="3" rx="1.5" fill="#d9f7ff"/><rect x="1188" y="668" width="76" height="3" rx="1.5" fill="#d9f7ff" opacity="0.6"/><rect x="1204" y="686" width="40" height="2" rx="1" fill="#d9f7ff" opacity="0.5"/></g>`;
  // Near snowy shore / silhouette
  b += `<path d="${ridge(53, { base: 790, amp: 130, bias: 20, steps: 14, offset: 9 })}" fill="url(#m3)"/>`;
  b += `<path d="${ridge(59, { base: 842, amp: 75, bias: 25, steps: 12, offset: 2 })}" fill="#02070c"/>`;
  // small lit cabin
  b += `<g opacity="0.95"><rect x="1092" y="756" width="46" height="30" rx="2" fill="#0b1720"/><path d="M1084,758 L1115,734 L1146,758 Z" fill="#e9f7fb" opacity="0.22"/><rect x="1108" y="767" width="12" height="12" fill="#ffd88a"/><circle cx="1114" cy="773" r="26" fill="#ffcf7a" opacity="0.16" filter="url(#b1)"/></g>`;
  b += `<rect width="${W}" height="${H}" fill="url(#vg)"/><rect y="600" width="${W}" height="300" fill="url(#bs)"/>`;
  b += birds(7, 980, 260, 4, '#0a1a26', 0.8);
  return svg(defs.join(''), b, 'Aurora over a frozen lake');
}

/* ================================================================ SAKURA */
function sceneSakura() {
  const defs = [
    lg('sky', [[0, '#221a3a'], [0.3, '#553a63'], [0.55, '#b0697f'], [0.72, '#eda08f'], [0.86, '#ffd3ad'], [1, '#f6b2a6']]),
    rg('sun', [[0, '#fff4d6', 0.95], [0.18, '#ffd9a8', 0.75], [0.5, '#ffb1a0', 0.28], [1, '#ff9fa0', 0]], 0.5, 0.5, 0.5),
    lg('haze', [[0, '#ffc9b5', 0], [1, '#ffb6a4', 0.35]]),
    lg('m1', [[0, '#7a4a6a'], [1, '#b06d80']]),
    lg('m2', [[0, '#523354'], [1, '#31223f']]),
    lg('m3', [[0, '#2a1c35'], [1, '#160f20']]),
    lg('water', [[0, '#f2a99e'], [0.3, '#bb7d92'], [1, '#3a2746']]),
    rg('petalGlow', [[0, '#ffd7d0', 0.7], [1, '#ffd7d0', 0]]),
    lg('branch', [[0, '#1a1018'], [1, '#3a202a']]),
    blur('b1', 26, 50), blur('b2', 8), blur('b3', 3), blur('b4', 14, 40),
    vignette('vg', 0.42), lg('bs', [[0, '#150b20', 0], [1, '#150b20', 0.62]]),
  ];
  let b = '';
  b += `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  b += `<circle cx="1040" cy="560" r="520" fill="url(#sun)"/>`;
  b += `<circle cx="1040" cy="560" r="76" fill="#fff2d1" opacity="0.95"/>`;
  // soft scattered clouds lit by the sun
  const cloud = (x, y, w, h, fill, op) => `<ellipse cx="${x}" cy="${y}" rx="${w}" ry="${h}" fill="${fill}" opacity="${op}" filter="url(#b4)"/>`;
  b += cloud(300, 200, 320, 34, '#f3a2a5', 0.28) + cloud(620, 130, 260, 24, '#f6b8b0', 0.22) + cloud(1180, 250, 320, 30, '#ffd2b1', 0.35) + cloud(880, 330, 380, 24, '#ffcdb5', 0.3) + cloud(150, 380, 240, 20, '#d893a7', 0.25);
  b += `<g opacity="0.5">${stars(23, 90, { y1: 300, maxR: 1.1, color: '#fff3ea' })}</g>`;
  // birds
  b += birds(5, 760, 300, 5, '#3a2338', 0.9);
  // Mountain ranges
  b += `<path d="${ridge(5, { base: 600, amp: 150, bias: -40, steps: 18 })}" fill="url(#m1)" opacity="0.85"/>`;
  b += `<path d="${ridge(9, { base: 635, amp: 105, bias: -20, steps: 20, offset: 5 })}" fill="url(#m2)" opacity="0.95"/>`;
  // mist band
  b += `<rect x="0" y="540" width="${W}" height="150" fill="url(#haze)" filter="url(#b1)" opacity="0.8"/>`;
  // Lake
  b += `<rect x="0" y="646" width="${W}" height="${H - 646}" fill="url(#water)"/>`;
  b += `<rect x="0" y="640" width="${W}" height="7" fill="#ffe0c4" opacity="0.35" filter="url(#b3)"/>`;
  // Sun reflection path
  b += `<g opacity="0.7" filter="url(#b3)"><rect x="990" y="652" width="100" height="4" rx="2" fill="#fff3d6"/><rect x="1008" y="664" width="64" height="3" rx="1.5" fill="#fff3d6"/><rect x="978" y="678" width="124" height="3" rx="1.5" fill="#ffe3ba" opacity="0.7"/><rect x="1004" y="698" width="72" height="3" rx="1.5" fill="#ffe3ba" opacity="0.55"/><rect x="986" y="722" width="108" height="2" rx="1" fill="#ffe3ba" opacity="0.45"/><rect x="1012" y="752" width="56" height="2" rx="1" fill="#ffe3ba" opacity="0.35"/></g>`;
  b += waves(13, 662, 16, 2.4, 260, '#ffe0d2', 0.3);
  b += waves(17, 700, 14, 3, 300, '#3a2746', 0.25);
  // Far shore with pagoda silhouette
  b += `<path d="${ridge(21, { base: 690, amp: 70, bias: 5, steps: 16, offset: 3 })}" fill="url(#m3)"/>`;
  // pagoda
  b += `<g fill="#120c1c" opacity="0.92"><rect x="330" y="590" width="18" height="100"/><path d="M296,640 Q339,612 382,640 L370,646 L308,646 Z"/><path d="M306,612 Q339,590 372,612 L362,618 L316,618 Z"/><path d="M314,588 Q339,568 364,588 L356,594 L322,594 Z"/><path d="M320,566 Q339,548 358,566 L351,571 L327,571 Z"/><path d="M337,548 L339,524 L341,548 Z"/></g>`;
  // Foreground shore (bottom)
  b += `<path d="M0,800 C260,770 420,820 700,800 C1000,778 1240,806 1600,780 L1600,900 L0,900 Z" fill="#140d1c"/>`;
  // Foreground cherry tree (right)
  b += `<path d="M1500,900 C1460,800 1400,700 1340,600 C1300,540 1270,500 1210,470 L1224,460 C1280,490 1320,530 1364,590 C1390,560 1420,500 1450,440 L1464,448 C1436,520 1408,590 1408,690 C1430,760 1480,840 1540,900 Z" fill="url(#branch)"/>`;
  b += `<path d="M1364,590 C1300,560 1250,560 1180,580 L1178,570 C1240,546 1310,540 1372,566 Z" fill="#2a1622"/>`;
  b += `<path d="M1408,690 C1360,660 1320,660 1250,690 L1244,680 C1310,644 1368,646 1416,668 Z" fill="#2a1622"/>`;
  b += `<path d="M1428,520 C1480,480 1530,470 1590,486" fill="none" stroke="#2a1622" stroke-width="12" stroke-linecap="round"/>`;
  // Blossom canopy clusters
  const r = mulberry32(77); let canopy = '';
  const centers = [[1170, 420, 150, 90], [1320, 360, 170, 95], [1460, 300, 170, 100], [1540, 430, 150, 90], [1240, 520, 140, 70], [1400, 480, 130, 70], [1100, 470, 100, 55], [1350, 250, 120, 60], [1460, 600, 100, 60]];
  for (const [cx, cy, rx, ry] of centers) {
    for (let i = 0; i < 7; i++) {
      const a = r() * Math.PI * 2, rad = Math.sqrt(r());
      const x = cx + Math.cos(a) * rx * rad, y = cy + Math.sin(a) * ry * rad, s = 18 + r() * 30;
      canopy += `<circle cx="${f(x)}" cy="${f(y)}" r="${f(s)}" fill="${r() < 0.4 ? '#ffb6c6' : r() < 0.7 ? '#f993b0' : '#ffd3da'}" opacity="${(0.35 + r() * 0.4).toFixed(2)}"/>`;
    }
  }
  b += `<g filter="url(#b2)">${canopy}</g>`;
  // crisp blossoms on top
  for (let i = 0; i < 14; i++) {
    const cx = 1040 + r() * 560, cy = 240 + r() * 340;
    b += blossom(cx, cy, 11 + r() * 12, r() < 0.5 ? '#ffe1e6' : '#ffc0d0', 0.55 + r() * 0.35);
  }
  b += `<circle cx="1310" cy="360" r="280" fill="url(#petalGlow)" opacity="0.22"/>`;
  // Falling petals
  for (let i = 0; i < 24; i++) {
    const x = r() * W, y = 120 + r() * 720, s = 5 + r() * 9, rot = r() * 180;
    b += `<ellipse cx="${f(x)}" cy="${f(y)}" rx="${f(s)}" ry="${f(s * 0.52)}" transform="rotate(${f(rot)} ${f(x)} ${f(y)})" fill="${r() < 0.5 ? '#ffd7de' : '#ffb2c4'}" opacity="${(0.3 + r() * 0.55).toFixed(2)}"/>`;
  }
  // grass/flowers on foreground
  for (let i = 0; i < 24; i++) {
    const x = r() * W, y = 820 + r() * 70;
    b += `<circle cx="${f(x)}" cy="${f(y)}" r="${f(1.5 + r() * 2.5)}" fill="${r() < 0.5 ? '#ffb9cb' : '#ffd9df'}" opacity="${(0.3 + r() * 0.5).toFixed(2)}"/>`;
  }
  b += `<rect width="${W}" height="${H}" fill="url(#vg)"/><rect y="620" width="${W}" height="280" fill="url(#bs)"/>`;
  return svg(defs.join(''), b, 'Sakura lake at twilight');
}

/* ================================================================ OCEAN */
function sceneOcean() {
  const defs = [
    lg('sky', [[0, '#030a1c'], [0.35, '#0a2246'], [0.62, '#16457a'], [0.8, '#3d7aa6'], [0.9, '#8fc4d4'], [1, '#d8e8e4']]),
    rg('moonGlow', [[0, '#f4f0da', 0.95], [0.12, '#cfe9f1', 0.5], [0.4, '#7cb8d8', 0.18], [1, '#7cb8d8', 0]], 0.5, 0.5, 0.5),
    rg('hglow', [[0, '#ffe9c4', 0.5], [0.5, '#8ec7de', 0.15], [1, '#8ec7de', 0]], 0.5, 0.5, 0.5),
    lg('sea1', [[0, '#3f83a0'], [0.2, '#1c587c'], [0.6, '#0c3557'], [1, '#04152c']]),
    lg('sea2', [[0, '#7cc0d1', 0.45], [0.12, '#2d7a99', 0.8], [0.5, '#10476a'], [1, '#051c36']]),
    lg('sea3', [[0, '#3b8ea9'], [0.15, '#175b7c'], [0.6, '#082b48'], [1, '#03111f']]),
    lg('lightpath', [[0, '#ffeccb', 0.9], [0.5, '#ffe2b1', 0.4], [1, '#ffe2b1', 0]]),
    blur('b1', 22, 50), blur('b2', 3), blur('b3', 9, 45), blur('b4', 36, 50),
    vignette('vg', 0.5), lg('bs', [[0, '#010712', 0], [1, '#010712', 0.65]]),
  ];
  let b = '';
  b += `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  b += `<g opacity="0.85">${stars(31, 210, { y1: 450, glow: 0.05 })}</g>`;
  // thin clouds
  b += `<g filter="url(#b4)" opacity="0.55"><ellipse cx="320" cy="360" rx="360" ry="26" fill="#2a4b74"/><ellipse cx="1180" cy="300" rx="380" ry="22" fill="#31547f"/><ellipse cx="800" cy="470" rx="520" ry="18" fill="#7aa7c4" opacity="0.7"/><ellipse cx="420" cy="520" rx="380" ry="16" fill="#a6c6d6" opacity="0.6"/></g>`;
  // moon
  b += `<circle cx="1090" cy="250" r="330" fill="url(#moonGlow)"/>`;
  b += `<circle cx="1090" cy="250" r="52" fill="#f8f2df"/><circle cx="1076" cy="240" r="10" fill="#d8d0b9" opacity="0.5"/><circle cx="1104" cy="266" r="7" fill="#d8d0b9" opacity="0.45"/><circle cx="1106" cy="236" r="4" fill="#d8d0b9" opacity="0.4"/>`;
  b += birds(9, 900, 330, 6, '#e7f4fa', 0.9);
  b += `<g transform="translate(0 590)">`;
  // horizon glow
  b += `<ellipse cx="1090" cy="0" rx="520" ry="80" fill="url(#hglow)"/>`;
  // layer 1 far sea
  b += `<path d="M0,0 L1600,0 L1600,120 C1300,100 1000,110 700,128 C420,144 200,138 0,120 Z" fill="url(#sea1)"/>`;
  b += `<g opacity="0.7">${waves(41, 8, 10, 2, 200, '#d8f0f7', 0.35)}</g>`;
  // light path base
  b += `<g filter="url(#b3)" opacity="0.8"><path d="M1050,0 L1130,0 L1210,310 L970,310 Z" fill="url(#lightpath)" opacity="0.55"/></g>`;
  // layer 2
  b += `<path d="M0,150 C160,128 330,166 520,140 C720,112 900,150 1100,134 C1300,118 1450,146 1600,132 L1600,310 L1600,900 L0,900 Z" fill="url(#sea2)" opacity="0.92"/>`;
  b += waves(43, 160, 16, 3.4, 280, '#e6f7fb', 0.3);
  b += waves(47, 200, 12, 4, 240, '#061e36', 0.4);
  // layer 3 foreground swells
  b += `<path d="M0,300 C220,262 430,318 680,296 C900,276 1140,314 1360,292 C1470,282 1540,292 1600,282 L1600,310 L1600,900 L0,900 Z" fill="url(#sea3)"/>`;
  b += waves(53, 330, 18, 5, 300, '#bfe9f2', 0.28);
  b += waves(59, 386, 16, 6, 360, '#d9f5fb', 0.18);
  b += waves(61, 450, 14, 8, 380, '#02101e', 0.5);
  // sparkle reflections in light path
  const r = mulberry32(211);
  for (let i = 0; i < 50; i++) {
    const y = 8 + Math.pow(r(), 0.8) * 300, spread = 36 + y * 0.42, x = 1090 + (r() - 0.5) * spread * 2, w = 8 + r() * 28 * (0.5 + y / 300);
    b += `<rect x="${f(x - w / 2)}" y="${f(y)}" width="${f(w)}" height="${f(1.2 + r() * 2)}" rx="1.5" fill="#fff0cf" opacity="${(0.25 + r() * 0.65).toFixed(2)}"/>`;
  }
  b += `</g>`;
  // Far sail boat
  b += `<g opacity="0.8" transform="translate(420 572)"><path d="M0,18 L88,18 L78,30 L12,30 Z" fill="#071a2d"/><path d="M44,16 L44,-38 L74,10 Z" fill="#c3dadf" opacity="0.75"/><path d="M40,16 L40,-26 L16,12 Z" fill="#8caebd" opacity="0.6"/></g>`;
  // rocks
  b += `<g fill="#030d18"><path d="M60,900 L110,790 Q150,760 190,800 L250,900 Z"/><path d="M210,900 L252,838 Q286,822 310,856 L350,900 Z"/></g>`;
  b += `<rect width="${W}" height="${H}" fill="url(#vg)"/><rect y="620" width="${W}" height="280" fill="url(#bs)"/>`;
  return svg(defs.join(''), b, 'Moonlit ocean');
}

/* ================================================================ DUSK */
function sceneDusk() {
  const defs = [
    lg('sky', [[0, '#141a3c'], [0.28, '#3c3262'], [0.5, '#8c4a6b'], [0.66, '#d56f64'], [0.78, '#f5a05c'], [0.88, '#ffd089'], [1, '#ffe4ac']]),
    rg('sun', [[0, '#fff5cf', 1], [0.16, '#ffe3a0', 0.85], [0.36, '#ffb56f', 0.4], [0.68, '#ff8d62', 0.14], [1, '#ff8d62', 0]], 0.5, 0.5, 0.5),
    lg('cloudD', [[0, '#2c2a56', 0.9], [0.55, '#7a466c', 0.7], [1, '#ffbe85', 0.55]]),
    lg('m1', [[0, '#6b3c61'], [1, '#b05e6e']]),
    lg('m2', [[0, '#3a2347'], [1, '#231633']]),
    lg('m3', [[0, '#1a1029'], [1, '#0a0716']]),
    lg('water', [[0, '#ffc07a'], [0.16, '#d77a6d'], [0.45, '#6a3b62'], [1, '#160e28']]),
    lg('glint', [[0, '#fff1c4', 0.95], [0.5, '#ffd591', 0.4], [1, '#ffd591', 0]]),
    lg('mist', [[0, '#ffd6a0', 0], [1, '#ffc08c', 0.4]]),
    blur('b1', 28, 50), blur('b2', 10, 40), blur('b3', 3), blur('b4', 16, 40),
    vignette('vg', 0.48), lg('bs', [[0, '#090615', 0], [1, '#090615', 0.66]]),
  ];
  let b = '';
  b += `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  b += `<g opacity="0.6">${stars(67, 120, { y1: 300, color: '#fff2e0' })}</g>`;
  // sun glow & disc
  b += `<circle cx="800" cy="580" r="560" fill="url(#sun)"/>`;
  b += `<circle cx="800" cy="596" r="64" fill="#fff7da"/><circle cx="800" cy="596" r="78" fill="#ffe2a6" opacity="0.4" filter="url(#b2)"/>`;
  // stylised clouds streaks
  const cl = (x, y, w, h, op) => `<g opacity="${op}"><ellipse cx="${x}" cy="${y}" rx="${w}" ry="${h}" fill="url(#cloudD)" filter="url(#b4)"/><ellipse cx="${f(x - w * 0.2)}" cy="${f(y + h * 0.25)}" rx="${f(w * 0.7)}" ry="${f(h * 0.55)}" fill="#ffcf9c" opacity="0.35" filter="url(#b4)"/></g>`;
  b += cl(300, 200, 300, 26, 0.55) + cl(1180, 160, 340, 24, 0.5) + cl(560, 320, 280, 20, 0.55) + cl(1080, 380, 320, 22, 0.6) + cl(250, 440, 250, 18, 0.45) + cl(1320, 470, 260, 18, 0.55);
  b += birds(11, 620, 300, 7, '#2a1830', 1);
  // mountains layered
  b += `<path d="${ridge(71, { base: 620, amp: 170, bias: -50, steps: 18 })}" fill="url(#m1)" opacity="0.82"/>`;
  b += `<path d="${ridge(73, { base: 650, amp: 120, bias: -30, steps: 22, offset: 4 })}" fill="url(#m2)"/>`;
  b += `<rect x="0" y="560" width="${W}" height="120" fill="url(#mist)" filter="url(#b1)" opacity="0.75"/>`;
  // lake
  b += `<rect x="0" y="666" width="${W}" height="${H - 666}" fill="url(#water)"/>`;
  b += `<g filter="url(#b3)" opacity="0.9"><path d="M732,666 L868,666 L970,900 L640,900 Z" fill="url(#glint)" opacity="0.8"/></g>`;
  // sun reflection bars
  const rr = mulberry32(97);
  for (let i = 0; i < 30; i++) {
    const y = 674 + i * 7 + rr() * 3, w = 130 - i * 2.2 + rr() * 50;
    b += `<rect x="${f(800 - w / 2 + (rr() - 0.5) * 20)}" y="${f(y)}" width="${f(Math.max(20, w))}" height="${f(2 + rr() * 2)}" rx="2" fill="#ffeec2" opacity="${(0.8 - i * 0.02).toFixed(2)}"/>`;
  }
  b += waves(79, 676, 16, 2.6, 260, '#ffe3b0', 0.3);
  b += waves(83, 710, 14, 3, 320, '#2a1738', 0.35);
  // shoreline silhouettes & reeds
  b += `<path d="${ridge(89, { base: 790, amp: 110, bias: 25, steps: 16, offset: 2 })}" fill="url(#m3)"/>`;
  b += `<g stroke="#070512" stroke-linecap="round" opacity="0.92">`;
  const r2 = mulberry32(101);
  for (let i = 0; i < 60; i++) {
    const x = i < 34 ? r2() * 360 : 1260 + r2() * 340, base = 900, h = 46 + r2() * 120;
    b += `<path d="M${f(x)},${base} Q${f(x + (r2() - 0.5) * 40)},${f(base - h * 0.6)} ${f(x + (r2() - 0.5) * 70)},${f(base - h)}" fill="none" stroke-width="${f(2 + r2() * 2.4)}"/>`;
    if (r2() < 0.35) b += `<ellipse cx="${f(x + (r2() - 0.5) * 60)}" cy="${f(base - h * 0.86)}" rx="5" ry="14" fill="#070512" opacity="0.9"/>`;
  }
  b += `</g>`;
  b += `<rect width="${W}" height="${H}" fill="url(#vg)"/><rect y="620" width="${W}" height="280" fill="url(#bs)"/>`;
  return svg(defs.join(''), b, 'Golden dusk over the lake');
}

/* ================================================================ FOREST */
function sceneForest() {
  const defs = [
    lg('sky', [[0, '#04120f'], [0.25, '#0a2823'], [0.5, '#155044'], [0.68, '#3f8368'], [0.82, '#9dc59a'], [1, '#d7e3b4']]),
    rg('sun', [[0, '#f6ffd9', 0.95], [0.15, '#d8f2b4', 0.6], [0.45, '#8fd4a6', 0.22], [1, '#8fd4a6', 0]], 0.5, 0.5, 0.5),
    lg('mist', [[0, '#d8f0d4', 0], [0.5, '#c2e6c6', 0.35], [1, '#a8d8b6', 0.08]]),
    lg('shaft', [[0, '#fff7cc', 0.5], [0.55, '#d8f5b8', 0.16], [1, '#d8f5b8', 0]]),
    lg('ground', [[0, '#2a5c4b'], [0.4, '#123a30'], [1, '#051a15']]),
    rg('firefly', [[0, '#fff9c4', 0.95], [0.3, '#eaffb0', 0.4], [1, '#eaffb0', 0]], 0.5, 0.5, 0.5),
    blur('b1', 26, 50), blur('b2', 12, 45), blur('b3', 4, 40), blur('b4', 30, 55),
    vignette('vg', 0.6), lg('bs', [[0, '#020d09', 0], [1, '#020d09', 0.7]]),
  ];
  let b = '';
  b += `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  b += `<circle cx="880" cy="400" r="430" fill="url(#sun)"/>`;
  // misty far tree line
  b += `<g filter="url(#b2)" opacity="0.55">${firs(5, { base: 590, count: 44, hMin: 60, hMax: 170, color: '#1c4a42', opacity: 0.7 })}</g>`;
  b += `<rect x="0" y="470" width="${W}" height="170" fill="url(#mist)" filter="url(#b1)"/>`;
  b += `<g filter="url(#b1)" opacity="0.6">${firs(9, { base: 630, count: 28, hMin: 100, hMax: 230, color: '#103a33', opacity: 0.8 })}</g>`;
  b += `<rect x="0" y="540" width="${W}" height="200" fill="url(#mist)" filter="url(#b1)" opacity="0.7"/>`;
  // light shafts from upper right
  b += `<g filter="url(#b3)" opacity="0.55" style="mix-blend-mode:screen">`;
  const shaft = (x1, x2, w1, w2, op) => `<path d="M${x1},0 L${x2},0 L${x2 + w2},640 L${x1 + w1},640 Z" fill="url(#shaft)" opacity="${op}"/>`;
  b += shaft(700, 800, 280, 150, 0.8) + shaft(900, 1000, 360, 200, 0.65) + shaft(1060, 1120, 420, 180, 0.5) + shaft(520, 580, 190, 90, 0.4);
  b += `</g>`;
  // Ground
  b += `<path d="M0,690 C260,650 420,690 660,660 C900,634 1160,680 1600,640 L1600,900 L0,900 Z" fill="url(#ground)"/>`;
  // stream with glow
  b += `<path d="M760,660 C700,700 860,730 760,770 C660,812 760,850 640,900 L1000,900 C880,844 980,800 880,762 C800,730 940,696 850,660 Z" fill="#a8dccf" opacity="0.28"/>`;
  b += `<g filter="url(#b2)" opacity="0.55"><ellipse cx="830" cy="770" rx="120" ry="20" fill="#e9ffd9"/><ellipse cx="800" cy="850" rx="150" ry="24" fill="#e9ffd9"/></g>`;
  // Near trees (silhouettes) both sides
  b += firs(21, { base: 830, count: 7, hMin: 250, hMax: 470, color: '#051712', opacity: 0.96, x0: -40, x1: 420 });
  b += firs(23, { base: 850, count: 6, hMin: 260, hMax: 480, color: '#04130f', opacity: 0.97, x0: 1160, x1: 1640 });
  // pines gently lit rims
  b += `<path d="M1240,430 L1300,600 L1256,600 L1330,760 L1210,760 L1196,620 L1268,600 Z" fill="#0a2a22" opacity="0.7"/>`;
  // Grass blades foreground
  const r = mulberry32(303); let grass = '';
  for (let i = 0; i < 70; i++) {
    const x = r() * W, y = 850 + r() * 70, h = 16 + r() * 54, w = 2 + r() * 2.5;
    grass += `<path d="M${f(x)},${f(y)} Q${f(x + (r() - 0.5) * 30)},${f(y - h * 0.6)} ${f(x + (r() - 0.5) * 54)},${f(y - h)}" fill="none" stroke="${r() < 0.4 ? '#37a57d' : '#08251d'}" stroke-width="${f(w)}" stroke-linecap="round" opacity="${(0.35 + r() * 0.5).toFixed(2)}"/>`;
  }
  b += grass;
  // ferns both sides
  for (let i = 0; i < 8; i++) {
    const x = i < 4 ? 30 + r() * 260 : 1280 + r() * 280, y = 890 - r() * 40, len = 80 + r() * 90;
    for (let k = 0; k < 8; k++) {
      const t = k / 8, dir = i % 2 ? 1 : -1;
      const px = x + dir * len * t, py = y - Math.sin(t * 1.6) * len * 0.55;
      b += `<ellipse cx="${f(px)}" cy="${f(py)}" rx="${f((1 - t) * 15 + 4)}" ry="4" transform="rotate(${dir * (-50 + t * 20)} ${f(px)} ${f(py)})" fill="#1c6a52" opacity="${(0.6 - t * 0.25).toFixed(2)}"/>`;
    }
  }
  // fireflies
  const fr = mulberry32(409);
  for (let i = 0; i < 26; i++) {
    const x = f(fr() * W), y = f(480 + fr() * 400), rad = f(10 + fr() * 28);
    b += `<circle cx="${x}" cy="${y}" r="${rad}" fill="url(#firefly)" opacity="${(0.25 + fr() * 0.45).toFixed(2)}"/><circle cx="${x}" cy="${y}" r="${f(1.6 + fr() * 1.8)}" fill="#fbffd0" opacity="0.95"/>`;
  }
  // sun disc masked by light
  b += `<circle cx="880" cy="400" r="46" fill="#fffbe0" opacity="0.55" filter="url(#b3)"/>`;
  b += `<rect width="${W}" height="${H}" fill="url(#vg)"/><rect y="600" width="${W}" height="300" fill="url(#bs)"/>`;
  return svg(defs.join(''), b, 'Enchanted forest morning');
}

/* ================================================================ GALAXY */
function sceneGalaxy() {
  const defs = [
    lg('sky', [[0, '#02030c'], [0.4, '#070b22'], [0.75, '#0d1433'], [1, '#050814']]),
    rg('neb1', [[0, '#58e0d0', 0.5], [0.4, '#1d8fa8', 0.22], [1, '#1d8fa8', 0]], 0.5, 0.5, 0.5),
    rg('neb2', [[0, '#f3b36b', 0.45], [0.45, '#c45e7a', 0.2], [1, '#c45e7a', 0]], 0.5, 0.5, 0.5),
    rg('neb3', [[0, '#5c79ff', 0.38], [0.5, '#333fb0', 0.14], [1, '#333fb0', 0]], 0.5, 0.5, 0.5),
    lg('milky', [[0, '#ffffff', 0], [0.25, '#bcd6ff', 0.35], [0.5, '#fff3da', 0.55], [0.75, '#bcd6ff', 0.3], [1, '#ffffff', 0]], 0, 0, 1, 1),
    lg('shore', [[0, '#1b2a5b'], [1, '#02040d']]),
    radialPlanet('planet', [[0, '#9fe7e3'], [0.5, '#3a7fa1'], [0.82, '#1a3158'], [1, '#071026']], 0.36, 0.32, 0.75),
    lg('ring', [[0, '#e7c795', 0.1], [0.4, '#ffe3b0', 0.7], [0.6, '#b48e6a', 0.45], [1, '#ffe3b0', 0.1]]),
    blur('b1', 40, 55), blur('b2', 3, 60), blur('b3', 1.5, 60),
    vignette('vg', 0.6), lg('bs', [[0, '#01020a', 0], [1, '#01020a', 0.7]]),
  ];
  let b = '';
  b += `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  // Nebula clouds
  b += `<g filter="url(#b1)"><ellipse cx="420" cy="300" rx="430" ry="210" fill="url(#neb1)" transform="rotate(-24 420 300)"/><ellipse cx="1180" cy="380" rx="380" ry="230" fill="url(#neb3)" transform="rotate(-18 1180 380)" opacity="0.7"/><ellipse cx="960" cy="610" rx="360" ry="160" fill="url(#neb2)" transform="rotate(-22 960 610)" opacity="0.8"/><ellipse cx="250" cy="650" rx="300" ry="150" fill="url(#neb1)" opacity="0.45"/></g>`;
  // Milky way band diagonal
  b += `<g transform="rotate(-22 800 420)"><rect x="-260" y="330" width="2120" height="190" fill="url(#milky)" filter="url(#b1)" opacity="0.8"/>`;
  const r = mulberry32(909);
  for (let i = 0; i < 185; i++) {
    const x = r() * 2100 - 250, y = 330 + (r() + r() + r() - 1.5) / 1.5 * 95;
    b += `<circle cx="${f(x)}" cy="${f(y)}" r="${f(0.4 + Math.pow(r(), 3) * 1.7)}" fill="${r() < 0.4 ? '#cfe2ff' : r() < 0.7 ? '#fff1d0' : '#e6f7ff'}" opacity="${(0.3 + r() * 0.65).toFixed(2)}"/>`;
  }
  b += `</g>`;
  // Dense field stars with cross glints for the brightest
  b += stars(911, 205, { y1: H, maxR: 1.9, glow: 0.03 });
  const gr = mulberry32(913);
  for (let i = 0; i < 10; i++) {
    const x = f(gr() * W), y = f(gr() * 620), s = f(5 + gr() * 9);
    b += `<g opacity="${(0.55 + gr() * 0.4).toFixed(2)}"><path d="M${x - s},${y} L${x + s},${y} M${x},${y - s} L${x},${y + s}" stroke="#e8f4ff" stroke-width="1"/><circle cx="${x}" cy="${y}" r="1.8" fill="#fff"/></g>`;
  }
  // shooting stars
  b += `<g filter="url(#b2)" opacity="0.85"><path d="M1180,140 C1090,170 1020,190 960,200" stroke="url(#milky)" stroke-width="2.4" fill="none" stroke-linecap="round"/><circle cx="960" cy="200" r="3" fill="#fff"/></g>`;
  b += `<path d="M430,180 L520,205" stroke="#d8e8ff" stroke-width="1.2" opacity="0.45" stroke-linecap="round"/>`;
  // Planet
  b += `<g transform="translate(1180 600)">`;
  b += `<ellipse cx="0" cy="10" rx="330" ry="66" transform="rotate(-22)" fill="none" stroke="url(#ring)" stroke-width="22" opacity="0.75"/>`;
  b += `<circle cx="0" cy="0" r="150" fill="url(#planet)"/>`;
  b += `<path d="M-150,0 A150,150 0 0,1 150,0 A150,36 0 0,0 -150,0 Z" fill="#03060f" opacity="0.55"/>`;
  b += `<path d="M-120,-62 Q-20,-86 70,-52" stroke="#dffcff" stroke-width="7" fill="none" opacity="0.25" stroke-linecap="round"/>`;
  b += `<ellipse cx="0" cy="10" rx="330" ry="66" transform="rotate(-22)" fill="none" stroke="url(#ring)" stroke-width="10" opacity="0.95" stroke-dasharray="820 80 520 40"/>`;
  b += `<circle cx="0" cy="0" r="150" fill="none" stroke="#bff6ff" stroke-width="1.5" opacity="0.35"/>`;
  b += `</g>`;
  // tiny moon
  b += `<circle cx="420" cy="420" r="22" fill="#cad9e8" opacity="0.8"/><circle cx="413" cy="414" r="6" fill="#8da3ba" opacity="0.6"/><circle cx="428" cy="428" r="4" fill="#8da3ba" opacity="0.55"/>`;
  // silhouette mountains & observer
  b += `<path d="${ridge(919, { base: 820, amp: 170, bias: 20, steps: 16, offset: 2 })}" fill="url(#shore)"/>`;
  b += `<path d="${ridge(923, { base: 862, amp: 90, bias: 20, steps: 14, offset: 8 })}" fill="#01030a"/>`;
  // little ridge watcher & tent
  b += `<g fill="#01020a" transform="translate(734 780)"><path d="M64,52 L84,10 Q92,2 100,10 L122,52 Z"/><rect x="86" y="42" width="14" height="12" fill="#ffd78c" opacity="0.9"/><circle cx="93" cy="48" r="26" fill="#ffd78c" opacity="0.12" filter="url(#b1)"/></g>`;
  b += `<g fill="#01020a" transform="translate(1236 796)"><circle cx="10" cy="6" r="7"/><path d="M3,14 Q10,10 18,14 L22,44 L16,44 L14,26 L10,44 L4,44 L0,24 Z"/></g>`;
  b += `<rect width="${W}" height="${H}" fill="url(#vg)"/><rect y="580" width="${W}" height="320" fill="url(#bs)"/>`;
  return svg(defs.join(''), b, 'Galaxy over silent mountains');
}
function radialPlanet(id, stops, cx, cy, r) {
  return `<radialGradient id="${id}" cx="${cx}" cy="${cy}" r="${r}">${stops.map(([o, c, a = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${a}"/>`).join('')}</radialGradient>`;
}

/* ================================================================ DAWN */
function sceneDawn() {
  const defs = [
    lg('sky', [[0, '#0a1430'], [0.24, '#1d2f5c'], [0.42, '#4a4c82'], [0.58, '#a36a8f'], [0.72, '#e79a94'], [0.84, '#ffc58f'], [0.95, '#ffe7b3'], [1, '#fff1cc']]),
    rg('sun', [[0, '#fffbe9', 1], [0.14, '#ffeab4', 0.8], [0.36, '#ffb78a', 0.38], [0.7, '#f08fa0', 0.14], [1, '#f08fa0', 0]], 0.5, 0.5, 0.5),
    lg('cloud', [[0, '#26346a', 0.85], [0.6, '#9d6d98', 0.7], [1, '#ffc9a2', 0.6]]),
    lg('m1', [[0, '#6a527f'], [1, '#bd859b']]),
    lg('m2', [[0, '#3a3764'], [1, '#232247']]),
    lg('m3', [[0, '#1b1d3c'], [1, '#0a0d20']]),
    lg('water', [[0, '#ffd39a'], [0.14, '#e7a18f'], [0.4, '#80618f'], [0.75, '#30315e'], [1, '#0c1230']]),
    lg('glint', [[0, '#fff5d8', 0.95], [0.5, '#ffd8a0', 0.4], [1, '#ffd8a0', 0]]),
    lg('mist', [[0, '#ffd9be', 0], [0.55, '#ffd4bd', 0.35], [1, '#f4b9c2', 0.05]]),
    blur('b1', 28, 50), blur('b2', 10, 45), blur('b3', 3), blur('b4', 16, 45),
    vignette('vg', 0.42), lg('bs', [[0, '#060a1c', 0], [1, '#060a1c', 0.66]]),
  ];
  let b = '';
  b += `<rect width="${W}" height="${H}" fill="url(#sky)"/>`;
  b += `<g opacity="0.75">${stars(131, 190, { y1: 380, color: '#fff2e8' })}</g>`;
  b += `<circle cx="800" cy="612" r="600" fill="url(#sun)"/>`;
  b += `<circle cx="800" cy="612" r="62" fill="#fff9e3"/>`;
  // clouds
  const cl = (x, y, w, h, op) => `<g opacity="${op}"><ellipse cx="${x}" cy="${y}" rx="${w}" ry="${h}" fill="url(#cloud)" filter="url(#b4)"/><ellipse cx="${f(x + w * 0.15)}" cy="${f(y + h * 0.6)}" rx="${f(w * 0.68)}" ry="${f(h * 0.5)}" fill="#ffd2ae" opacity="0.45" filter="url(#b4)"/></g>`;
  b += cl(300, 240, 340, 26, 0.55) + cl(1200, 200, 330, 22, 0.5) + cl(600, 380, 300, 20, 0.55) + cl(1180, 420, 340, 22, 0.6) + cl(250, 480, 280, 18, 0.5) + cl(1440, 500, 220, 16, 0.5) + cl(820, 510, 260, 14, 0.5);
  b += birds(13, 1080, 360, 6, '#3a2a52', 1);
  // mountains
  b += `<path d="${ridge(137, { base: 630, amp: 180, bias: -50, steps: 18 })}" fill="url(#m1)" opacity="0.82"/>`;
  b += `<path d="${ridge(139, { base: 656, amp: 120, bias: -28, steps: 22, offset: 5 })}" fill="url(#m2)"/>`;
  b += `<rect x="0" y="560" width="${W}" height="140" fill="url(#mist)" filter="url(#b1)" opacity="0.85"/>`;
  // lake
  b += `<rect x="0" y="676" width="${W}" height="${H - 676}" fill="url(#water)"/>`;
  b += `<g filter="url(#b3)" opacity="0.9"><path d="M720,676 L880,676 L1030,900 L570,900 Z" fill="url(#glint)" opacity="0.75"/></g>`;
  const rr = mulberry32(151);
  for (let i = 0; i < 28; i++) {
    const y = 684 + i * 7.4, w = 140 - i * 2.4 + rr() * 40;
    b += `<rect x="${f(800 - w / 2 + (rr() - 0.5) * 24)}" y="${f(y)}" width="${f(Math.max(22, w))}" height="${f(2 + rr() * 2)}" rx="2" fill="#fff3d2" opacity="${(0.85 - i * 0.022).toFixed(2)}"/>`;
  }
  b += waves(157, 688, 14, 2.4, 260, '#ffe8c0', 0.32);
  b += waves(163, 724, 14, 3, 320, '#241d44', 0.32);
  // foreground shore
  b += `<path d="${ridge(167, { base: 800, amp: 120, bias: 28, steps: 16, offset: 1 })}" fill="url(#m3)"/>`;
  b += firs(173, { base: 838, count: 16, hMin: 34, hMax: 90, color: '#070b1c', opacity: 0.9, x0: 0, x1: 430 });
  b += firs(179, { base: 846, count: 14, hMin: 34, hMax: 96, color: '#070b1c', opacity: 0.92, x0: 1170, x1: 1620 });
  // birds far
  b += birds(181, 880, 560, 4, '#ffe9d0', 0.7);
  b += `<rect width="${W}" height="${H}" fill="url(#vg)"/><rect y="620" width="${W}" height="280" fill="url(#bs)"/>`;
  return svg(defs.join(''), b, 'First light of dawn');
}

/* ================================================================ ICON */
function brandIcon() {
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" width="256" height="256">
<defs>
<linearGradient id="bg" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#1b3c5a"/><stop offset="0.5" stop-color="#0e1f36"/><stop offset="1" stop-color="#071220"/></linearGradient>
<linearGradient id="crystalA" x1="0.1" y1="0" x2="0.9" y2="1"><stop offset="0" stop-color="#b9fff0"/><stop offset="0.45" stop-color="#57d9c4"/><stop offset="1" stop-color="#1f7fa8"/></linearGradient>
<linearGradient id="crystalB" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#ffe7b5"/><stop offset="0.5" stop-color="#f4b77d"/><stop offset="1" stop-color="#c67369"/></linearGradient>
<linearGradient id="edge" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#ffffff" stop-opacity="0.9"/><stop offset="1" stop-color="#ffffff" stop-opacity="0.05"/></linearGradient>
<radialGradient id="glow" cx="0.5" cy="0.5" r="0.5"><stop offset="0" stop-color="#77ffe6" stop-opacity="0.6"/><stop offset="1" stop-color="#77ffe6" stop-opacity="0"/></radialGradient>
<radialGradient id="glow2" cx="0.5" cy="0.5" r="0.5"><stop offset="0" stop-color="#ffcb8a" stop-opacity="0.5"/><stop offset="1" stop-color="#ffcb8a" stop-opacity="0"/></radialGradient>
<filter id="soft" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="8"/></filter>
</defs>
<rect width="256" height="256" rx="60" fill="url(#bg)"/>
<circle cx="70" cy="80" r="100" fill="url(#glow)"/>
<circle cx="200" cy="190" r="110" fill="url(#glow2)"/>
<g opacity="0.5" fill="#e6fbff"><circle cx="48" cy="54" r="2"/><circle cx="206" cy="48" r="1.6"/><circle cx="216" cy="98" r="1.2"/><circle cx="36" cy="150" r="1.4"/><circle cx="70" cy="214" r="1.6"/><circle cx="188" cy="222" r="1.4"/></g>
<g filter="url(#soft)" opacity="0.55"><path d="M128 46 L204 132 L176 206 L80 178 L58 104 Z" fill="#3bd5c0"/></g>
<g stroke-linejoin="round">
<path d="M128 42 L200 94 L176 202 L82 222 L54 112 Z" fill="url(#crystalA)" opacity="0.96"/>
<path d="M128 42 L136 126 L200 94 Z" fill="#c9fff4" opacity="0.85"/>
<path d="M128 42 L136 126 L54 112 Z" fill="#2e9fb0" opacity="0.85"/>
<path d="M136 126 L200 94 L176 202 Z" fill="#1c7b9f" opacity="0.92"/>
<path d="M136 126 L82 222 L54 112 Z" fill="#0f5a80" opacity="0.9"/>
<path d="M136 126 L176 202 L82 222 Z" fill="url(#crystalB)" opacity="0.93"/>
<path d="M128 42 L200 94 L176 202 L82 222 L54 112 Z" fill="none" stroke="url(#edge)" stroke-width="3"/>
<path d="M128 42 L136 126 L200 94 M136 126 L176 202 M136 126 L82 222 M136 126 L54 112" fill="none" stroke="#ffffff" stroke-opacity="0.28" stroke-width="2"/>
</g>
<g transform="translate(0 2)" fill="none" stroke="#fff8e6" stroke-width="12" stroke-linecap="round" stroke-linejoin="round">
<path d="M91 128 L91 94 M91 128 L91 162 M91 128 L119 128"/>
<path d="M140 128 L140 96 M140 128 L140 162 M140 128 L168 128"/>
</g>
<g fill="#fffdf5"><path d="M128 70 L131 82 L143 85 L131 88 L128 100 L125 88 L113 85 L125 82 Z"/></g>
<rect x="4" y="4" width="248" height="248" rx="56" fill="none" stroke="#ffffff" stroke-opacity="0.12" stroke-width="2"/>
</svg>`;
}

/* ================================================================ WRITE SVGs */
const scenes = {
  aurora: sceneAurora, sakura: sceneSakura, ocean: sceneOcean, dusk: sceneDusk,
  forest: sceneForest, galaxy: sceneGalaxy, dawn: sceneDawn,
};
let report = [];
for (const [name, fn] of Object.entries(scenes)) {
  const out = fn();
  const file = join(BG, `${name}.svg`);
  writeFileSync(file, out, 'utf8');
  report.push(`${name}.svg: ${(statSync(file).size / 1024).toFixed(1)} KB`);
}
writeFileSync(join(WEB, 'icon.svg'), brandIcon(), 'utf8');
report.push(`icon.svg: ${(statSync(join(WEB, 'icon.svg')).size / 1024).toFixed(1)} KB`);

/* ================================================================ AUDIO */
function makeWav() {
  const sr = 22050, seconds = 48, total = sr * seconds;
  const buf = new Float64Array(total);
  const TAU = Math.PI * 2;
  // Four lush, overlapping 12-second chords (Am9 / Fmaj9 / Cmaj9 / G6-9).
  const chords = [
    [110.0, 164.81, 246.94, 261.63, 329.63, 440.0],
    [87.31, 130.81, 220.0, 329.63, 392.0, 523.25],
    [130.81, 196.0, 293.66, 329.63, 392.0, 493.88],
    [98.0, 146.83, 246.94, 329.63, 369.99, 440.0],
  ];
  const seg = seconds / chords.length;
  const fadeIn = (t, start, dur) => Math.max(0, Math.min(1, (t - start) / dur));
  const smooth = (x) => x * x * (3 - 2 * x);
  // Pads: each chord spans seg + overlap; equal-power-ish cross fade.
  chords.forEach((notes, ci) => {
    const start = ci * seg, end = Math.min(seconds, (ci + 1) * seg + 2.0);
    notes.forEach((freq, ni) => {
      const amp = (ni === 0 ? 0.115 : 0.08) * (ci === 3 && ni === 5 ? 0.8 : 1);
      // slight detune pair for width/chorus
      const detunes = [-0.0016, 0.0016];
      detunes.forEach((det, di) => {
        const ph0 = (ci * 1.7 + ni * 0.9 + di * 0.5) % TAU;
        for (let i = Math.floor(start * sr); i < Math.floor(end * sr) && i < total; i++) {
          const t = i / sr, lt = t - start;
          let env = smooth(fadeIn(t, start, 3.0));
          // fade out over the final 3.2 s of the chord's extended window
          const rel = Math.max(0, Math.min(1, (end - t) / 3.2));
          env *= smooth(rel);
          const fr = freq * (1 + det);
          const a = TAU * fr * t + ph0;
          const slow = 1 + 0.16 * Math.sin(TAU * (0.07 + ci * 0.013) * t + ni);
          const sample = Math.sin(a) + 0.22 * Math.sin(2 * a + 0.4) + 0.07 * Math.sin(3 * a + 0.9) + 0.035 * Math.sin(4 * a);
          buf[i] += sample * env * slow * amp * (di === 0 ? 0.62 : 0.5);
        }
      });
    });
    // soft sub bass
    const bass = notes[0] / 2;
    for (let i = Math.floor(start * sr); i < Math.floor(end * sr) && i < total; i++) {
      const t = i / sr, lt = t - start, env = smooth(fadeIn(t, start, 2.6)) * smooth(Math.max(0, Math.min(1, (end - t) / 3.0)));
      buf[i] += (Math.sin(TAU * bass * t) * 0.12 + Math.sin(TAU * bass * 2 * t) * 0.03) * env;
    }
  });
  // Gentle airy noise bed (seamless: fade in/out at loop ends)
  const nrng = mulberry32(4242);
  let lp = 0, lp2 = 0;
  for (let i = 0; i < total; i++) {
    const t = i / sr;
    const n = nrng() * 2 - 1;
    lp += (n - lp) * 0.035; lp2 += (lp - lp2) * 0.08;
    const env = smooth(Math.min(1, t / 3)) * smooth(Math.min(1, (seconds - t) / 3)) * (0.55 + 0.45 * Math.sin(TAU * t / 16 - 1.2));
    buf[i] += lp2 * 0.2 * env;
  }
  // Shimmering pentatonic bells; decay before the loop boundary.
  const bellScale = [220, 261.63, 293.66, 329.63, 392, 440, 523.25, 587.33, 659.25, 783.99];
  const brng = mulberry32(808);
  const notesAt = [];
  for (let t = 2.2; t < seconds - 5.2; t += 1.5 + (brng() - 0.5) * 0.55) notesAt.push(t);
  notesAt.forEach((t0, idx) => {
    const ci = Math.min(3, Math.floor(t0 / seg));
    const chord = chords[ci];
    const cands = chord.flatMap((f) => [f * 2, f * 3, f * 4]).filter((f) => f > 210 && f < 1050);
    const freq = cands[Math.floor(brng() * cands.length)] || bellScale[idx % bellScale.length];
    const amp = 0.085 + brng() * 0.06;
    const start = Math.floor(t0 * sr), n = Math.floor(4.2 * sr);
    for (let k = 0; k < n && start + k < total; k++) {
      const tt = k / sr;
      const att = Math.min(1, tt / 0.018);
      const env = att * Math.exp(-tt / 1.35) * smooth(Math.min(1, (4.2 - tt) / 0.8));
      const a = TAU * freq * tt;
      const s = Math.sin(a) + 0.26 * Math.sin(2.006 * a) * Math.exp(-tt / 0.5) + 0.08 * Math.sin(3.01 * a) * Math.exp(-tt / 0.28);
      buf[start + k] += s * env * amp;
    }
  });
  // slow warm lead swells at chord starts
  chords.forEach((notes, ci) => {
    const t0 = ci * seg + 0.8, freq = notes[notes.length - 1] * 2;
    const start = Math.floor(t0 * sr), n = Math.floor(5 * sr);
    for (let k = 0; k < n && start + k < total; k++) {
      const tt = k / sr, env = smooth(Math.min(1, tt / 2.2)) * smooth(Math.min(1, (5 - tt) / 2.4));
      buf[start + k] += (Math.sin(TAU * freq * tt + 0.2) + 0.3 * Math.sin(TAU * freq * 2 * tt)) * env * 0.032 * (1 + 0.12 * Math.sin(TAU * 0.25 * tt));
    }
  });
  // Normalise & limit
  let peak = 0, sumSq = 0;
  for (let i = 0; i < total; i++) { const v = buf[i]; if (Math.abs(v) > peak) peak = Math.abs(v); sumSq += v * v; }
  const gain = 0.84 / (peak || 1);
  // final edge fades (tiny, preserve loopability)
  const edge = Math.floor(sr * 0.08);
  for (let i = 0; i < total; i++) {
    let g = gain;
    if (i < edge) g *= smooth(i / edge);
    if (i > total - edge) g *= smooth((total - i) / edge);
    buf[i] = Math.tanh(buf[i] * g * 1.04) * 0.95;
  }
  // PCM 16-bit mono
  const dataBytes = total * 2;
  const out = Buffer.alloc(44 + dataBytes);
  out.write('RIFF', 0); out.writeUInt32LE(36 + dataBytes, 4); out.write('WAVE', 8);
  out.write('fmt ', 12); out.writeUInt32LE(16, 16); out.writeUInt16LE(1, 20); out.writeUInt16LE(1, 22);
  out.writeUInt32LE(sr, 24); out.writeUInt32LE(sr * 2, 28); out.writeUInt16LE(2, 32); out.writeUInt16LE(16, 34);
  out.write('data', 36); out.writeUInt32LE(dataBytes, 40);
  for (let i = 0; i < total; i++) {
    let v = buf[i]; v = Math.max(-1, Math.min(1, v));
    out.writeInt16LE(Math.round(v * 32767), 44 + i * 2);
  }
  return { out, peak, rms: Math.sqrt(sumSq / total) * gain };
}
const wav = makeWav();
const wavFile = join(AUDIO, 'daybreak.wav');
writeFileSync(wavFile, wav.out);
report.push(`daybreak.wav: ${(statSync(wavFile).size / 1024 / 1024).toFixed(2)} MB, 48s, 22050Hz mono, RMS≈${wav.rms.toFixed(3)}`);
writeFileSync(join(WEB, 'ASSETS.md'), [
  '# Frontend media assets', '',
  'All artwork and audio below are original works generated procedurally by `scripts/make-web-assets.mjs`.',
  'Re-run that script from the repository root to regenerate them.', '',
  ...report.map((l) => `- ${l}`), '',
].join('\n'), 'utf8');
console.log(report.join('\n'));
