// Pure presentation helpers shared by every page. Nothing here mutates app
// state; layout-visible strings go through t() from i18n.js.
import { t } from './i18n.js';

const ESC_MAP = { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' };
export function esc(v) {
  return String(v ?? '').replace(/[&<>"']/g, (c) => ESC_MAP[c]);
}

export function icon(name, cls = '') {
  return `<svg class="ico ${cls}" aria-hidden="true" focusable="false"><use href="#i-${name}"></use></svg>`;
}

export function safeArr(v) { return Array.isArray(v) ? v : []; }
export function clamp(n, min, max) { return Math.max(min, Math.min(max, n)); }
export function toInt(v, fallback = 0) {
  if (v === '' || v == null) return fallback;
  const n = Number(v);
  return Number.isFinite(n) ? Math.trunc(n) : fallback;
}
export function uid(prefix = 'id') {
  return `${prefix}-${Date.now().toString(36)}-${Math.random().toString(36).slice(2, 8)}`;
}
export function debounce(fn, wait = 300) {
  let timer = null;
  const wrapped = (...args) => {
    clearTimeout(timer);
    timer = setTimeout(() => { timer = null; fn(...args); }, wait);
  };
  wrapped.cancel = () => { clearTimeout(timer); timer = null; };
  wrapped.pending = () => timer != null;
  return wrapped;
}
export function sortBy(arr, keyFn, dir = 1) {
  return [...arr].sort((a, b) => {
    const ka = keyFn(a), kb = keyFn(b);
    if (ka == null && kb == null) return 0;
    if (ka == null) return 1; if (kb == null) return -1;
    if (typeof ka === 'number' && typeof kb === 'number') return (ka - kb) * dir;
    return String(ka).localeCompare(String(kb), undefined, { numeric: true, sensitivity: 'base' }) * dir;
  });
}

/* ------------------------------------------------------------- formatting */
export function fmtNum(n) {
  if (n == null || Number.isNaN(Number(n))) return '—';
  const v = Number(n);
  if (Math.abs(v) >= 1e9) return (v / 1e9).toFixed(v >= 1e10 ? 0 : 1) + 'B';
  if (Math.abs(v) >= 1e6) return (v / 1e6).toFixed(v >= 1e7 ? 0 : 1) + 'M';
  if (Math.abs(v) >= 1e4) return (v / 1e3).toFixed(0) + 'K';
  if (Math.abs(v) >= 1e3) return (v / 1e3).toFixed(1) + 'K';
  return String(Math.round(v));
}
export function fmtBytes(n) {
  if (n == null || Number.isNaN(Number(n))) return '—';
  let v = Number(n);
  if (v < 1024) return `${Math.round(v)} B`;
  const units = ['KB', 'MB', 'GB', 'TB'];
  let i = -1;
  do { v /= 1024; i++; } while (v >= 1024 && i < units.length - 1);
  return `${v.toFixed(v >= 100 ? 0 : v >= 10 ? 1 : 2)} ${units[i]}`;
}
export function fmtSpeed(bps) {
  if (!bps || bps <= 0) return '';
  return `${fmtBytes(bps)}/s`;
}
export function fmtEta(sec) {
  if (sec == null || !Number.isFinite(sec) || sec <= 0) return '';
  if (sec < 60) return `${Math.ceil(sec)}s`;
  if (sec < 3600) { const m = Math.floor(sec / 60); return `${m}m ${Math.round(sec % 60)}s`; }
  return `${Math.floor(sec / 3600)}h ${Math.round((sec % 3600) / 60)}m`;
}
export function fmtClock(sec) {
  if (!Number.isFinite(sec) || sec < 0) sec = 0;
  const m = Math.floor(sec / 60), s = Math.floor(sec % 60);
  return `${String(m).padStart(2, '0')}:${String(s).padStart(2, '0')}`;
}
export function fmtMegabytes(mb) {
  const v = Number(mb) || 0;
  if (v >= 1024) return `${(v / 1024).toFixed(v >= 10240 ? 0 : 1)} GB`;
  return `${Math.round(v)} MB`;
}
function validDate(iso) {
  if (!iso) return null;
  const d = new Date(iso);
  return Number.isNaN(d.getTime()) ? null : d;
}
export function fmtDate(iso, lang = 'en-US') {
  const d = validDate(iso);
  if (!d) return '—';
  try { return new Intl.DateTimeFormat(lang, { year: 'numeric', month: 'short', day: 'numeric' }).format(d); }
  catch { return d.toISOString().slice(0, 10); }
}
export function fmtDateTime(iso, lang = 'en-US') {
  const d = validDate(iso);
  if (!d) return '—';
  try { return new Intl.DateTimeFormat(lang, { year: 'numeric', month: 'short', day: 'numeric', hour: '2-digit', minute: '2-digit' }).format(d); }
  catch { return d.toISOString().replace('T', ' ').slice(0, 16); }
}
export function fmtRelative(iso, lang = 'en-US') {
  const d = validDate(iso);
  if (!d) return t('common.never');
  const diff = (d.getTime() - Date.now()) / 1000;
  const abs = Math.abs(diff);
  let unit = 'second', value = Math.round(diff);
  if (abs >= 86400 * 30) { unit = 'month'; value = Math.round(diff / (86400 * 30)); }
  else if (abs >= 86400) { unit = 'day'; value = Math.round(diff / 86400); }
  else if (abs >= 3600) { unit = 'hour'; value = Math.round(diff / 3600); }
  else if (abs >= 60) { unit = 'minute'; value = Math.round(diff / 60); }
  try { return new Intl.RelativeTimeFormat(lang, { numeric: 'auto' }).format(value, unit); }
  catch { return d.toISOString().slice(0, 10); }
}
export function fmtTime(iso, lang = 'en-US') {
  const d = validDate(iso);
  if (!d) return '—';
  try { return new Intl.DateTimeFormat(lang, { hour: '2-digit', minute: '2-digit' }).format(d); }
  catch { return d.toISOString().slice(11, 16); }
}
export function fileSize(n) { return fmtBytes(n); }
export function shortUuid(uuid) {
  const s = String(uuid || '').replace(/-/g, '');
  return s.length > 12 ? `${s.slice(0, 8)}…${s.slice(-4)}` : (uuid || '—');
}

/* -------------------------------------------------------------- identities */
export function hashString(str) {
  let h = 5381;
  for (let i = 0; i < String(str).length; i++) h = ((h << 5) + h + String(str).charCodeAt(i)) >>> 0;
  return h;
}
const AVATAR_PAIRS = [
  ['#41c7b0', '#1c6e91'], ['#f2a57a', '#c25f7a'], ['#7ba7f7', '#4256b8'], ['#f0c36b', '#b9783f'],
  ['#63c6e8', '#3d6fb0'], ['#f18da5', '#a14a7b'], ['#86d48a', '#2f7f68'], ['#b0a0f2', '#6151ac'],
  ['#f2936c', '#9b4e4a'], ['#5ad2c8', '#2a868c'], ['#e2b45f', '#a26848'], ['#7fb0d8', '#3a5c94'],
];
export function initials(name) {
  const s = String(name || '').trim();
  if (!s) return '?';
  if (/^[\x20-\x7e]+$/.test(s)) {
    const parts = s.split(/[\s_.-]+/).filter(Boolean);
    return (parts.length > 1 ? parts[0][0] + parts[1][0] : s.slice(0, 2)).toUpperCase();
  }
  return Array.from(s).slice(0, 2).join('');
}
export function avatarHtml(name, cls = '') {
  const [a, b] = AVATAR_PAIRS[hashString(name || '?') % AVATAR_PAIRS.length];
  return `<span class="avatar ${cls}" style="--av-a:${a};--av-b:${b}" aria-hidden="true">${esc(initials(name))}</span>`;
}
export function letterOf(name) {
  const s = String(name || '?').trim();
  if (!s) return '?';
  if (/^[\x20-\x7e]+$/.test(s)) return s[0].toUpperCase();
  return Array.from(s)[0];
}
/** Resource-like icon: letter placeholder underneath, remote image fades in over it. */
export function resIcon(item, cls = '') {
  const src = item?.iconUrl || item?.icon || '';
  const letter = esc(letterOf(item?.name || item?.title || '?'));
  return `<span class="res-ico ${cls}"><span>${letter}</span>${src ? `<img class="fallback-img" src="${esc(src)}" alt="" loading="lazy" referrerpolicy="no-referrer">` : ''}</span>`;
}
export function planIcon(item) {
  const src = item?.iconUrl || '';
  return `<span class="pi-ico">${esc(letterOf(item?.title || '?'))}${src ? `<img class="fallback-img" src="${esc(src)}" alt="" loading="lazy" referrerpolicy="no-referrer">` : ''}</span>`;
}
export function modIcon(mod) {
  const name = mod?.name || mod?.filename || '?';
  if (mod?.icon) return `<span class="mod-icon"><img class="fallback-img" src="${esc(mod.icon)}" alt="" loading="lazy"></span>`;
  const emoji = /[\u{1F000}-\u{1FAFF}\u{2600}-\u{27BF}]/u.test(name) ? Array.from(name)[0] : esc(letterOf(name));
  return `<span class="mod-icon">${emoji}</span>`;
}

/* ----------------------------------------------------------- domain labels */
const LOADER_LABELS = { vanilla: 'Vanilla', fabric: 'Fabric', forge: 'Forge', neoforge: 'NeoForge', quilt: 'Quilt', cleanroom: 'Cleanroom', labymod: 'LabyMod' };
export function loaderLabel(type) {
  if (!type) return 'Vanilla';
  return LOADER_LABELS[type] || (String(type).charAt(0).toUpperCase() + String(type).slice(1));
}
export function loaderClass(type) {
  return `lc-${type || 'vanilla'}`;
}
export function loaderText(loader) {
  if (!loader || !loader.type || loader.type === 'vanilla') return 'Vanilla';
  return `${loaderLabel(loader.type)}${loader.version ? ' ' + loader.version : ''}`;
}
const LOADER_STYLES = {
  vanilla: ['rgba(130,160,190,.22)', '#cfe0f2'],
  fabric: ['rgba(227,196,137,.2)', '#f0d196'],
  forge: ['rgba(238,136,88,.2)', '#ffb98f'],
  neoforge: ['rgba(249,163,90,.2)', '#ffc391'],
  quilt: ['rgba(196,139,246,.2)', '#d7b1fb'],
  cleanroom: ['rgba(98,219,160,.2)', '#8ceabb'],
  labymod: ['rgba(126,200,245,.2)', '#9ed7fb'],
};
export function loaderStyle(type) {
  const [lc, lcT] = LOADER_STYLES[type] || LOADER_STYLES.vanilla;
  return `--lc:${lc};--lc-t:${lcT}`;
}
export function loaderDesc(type) {
  const key = `loader.${type}.desc`;
  const val = t(key);
  return val === key ? '' : val;
}
export function loaderAbbr(type) {
  return { vanilla: 'VL', fabric: 'FB', forge: 'FG', neoforge: 'NF', quilt: 'QT', cleanroom: 'CR', labymod: 'LM' }[type] || '??';
}
export function versionTypeBadge(type) {
  const map = { release: 'green', snapshot: 'amber', old_beta: 'violet', old_alpha: 'sky', old: 'sky' };
  const key = `vtype.${type}`;
  let label = t(key);
  if (label === key) label = type || 'release';
  return `<span class="badge ${map[type] || ''}">${esc(label)}</span>`;
}
export function instanceTypeLabel(type) { return t(`vtype.${type || 'release'}`); }
export function versionBadgeSimple(type) {
  const map = { release: '', beta: 'amber', alpha: 'rose' };
  const key = `vtype.${type}`;
  let label = t(key);
  if (label === key) label = type || '';
  return `<span class="badge ${map[type] || ''}">${esc(label)}</span>`;
}
export function sourceLabel(source) {
  return source === 'curseforge' ? 'CurseForge' : 'Modrinth';
}
export function projectTypeLabel(type) {
  const key = `ptype.${type}`;
  const val = t(key);
  return val === key ? (type || '') : val;
}
export function severityLabel(sev) {
  const key = `sev.${sev}`;
  const val = t(key);
  return val === key ? sev : val;
}
export function severityIcon(sev) {
  return { critical: 'zap', error: 'x-circle', warning: 'alert', info: 'info' }[sev] || 'info';
}
export function coverStyle(inst) {
  const palettes = {
    vanilla: ['#1e5a62', '#0a2334'], fabric: ['#6a5630', '#1f2626'], forge: ['#7a3f26', '#2a1418'],
    neoforge: ['#8a4a22', '#2d1a1a'], quilt: ['#4a3474', '#1a1838'], cleanroom: ['#1f5a48', '#082821'], labymod: ['#1f4c76', '#0f1c38'],
  };
  const p = palettes[inst?.loader?.type] || palettes.vanilla;
  return `--c1:${p[0]};--c2:${p[1]}`;
}
export function accountTypeLabel(type) {
  const key = `acct.type.${type}`;
  const val = t(key);
  return val === key ? type : val;
}
export function accountStatusBadge(acc) {
  const status = acc?.status || 'ok';
  if (status === 'ok') return `<span class="badge green"><i class="dot green"></i>${esc(t('acct.status.ok'))}</span>`;
  if (status === 'expired') return `<span class="badge amber"><i class="dot amber"></i>${esc(t('acct.status.expired'))}</span>`;
  return `<span class="badge red"><i class="dot red"></i>${esc(t('acct.status.needsLogin'))}</span>`;
}
export function taskStatusLabel(status) {
  const key = `task.${status}`;
  const val = t(key);
  return val === key ? status : val;
}
export function taskIcon(type = '') {
  const s = String(type || '').toLowerCase();
  if (s.includes('install') || s.includes('create') || s.includes('version') || s.includes('loader') || s.includes('download')) return 'download';
  if (s.includes('pack') || s.includes('upload')) return 'box';
  if (s.includes('repair') || s.includes('diag')) return 'wrench';
  if (s.includes('update')) return 'zap';
  if (s.includes('export')) return 'save';
  if (s.includes('launch') || s.includes('game')) return 'play';
  return 'activity';
}
export function percent(progress) {
  const p = Number(progress);
  if (!Number.isFinite(p)) return 0;
  return clamp(Math.round(p <= 1 ? p * 100 : p), 0, 100);
}

/* ----------------------------------------------------- reusable html pieces */
export function badge(text, cls = '', iconName = '') {
  return `<span class="badge ${cls}">${iconName ? icon(iconName) : ''}${esc(text)}</span>`;
}
export function toggleHtml({ checked, action, change, attrs = '', label = '', disabled = false, small = false, title = '' }) {
  const dataAction = action ? ` data-action="${esc(action)}"` : '';
  const dataChange = change ? ` data-change="${esc(change)}"` : '';
  return `<label class="switch ${small ? 'sm' : ''}" ${title ? `title="${esc(title)}"` : ''}><input type="checkbox" role="switch" ${checked ? 'checked' : ''} ${disabled ? 'disabled' : ''} ${dataAction}${dataChange} ${attrs} aria-label="${esc(label)}"><span class="sr-only">${esc(label)}</span></label>`;
}
export function segmented(items, activeValue, action, { extra = '', small = false, accent = false, focusPrefix = 'seg' } = {}) {
  return `<div class="segmented ${small ? 'sm' : ''} ${accent ? 'accent' : ''}" role="tablist">${items.map((it) => {
    const val = it.value ?? it.v;
    const active = String(val) === String(activeValue);
    const ico = it.icon ? icon(it.icon) : '';
    return `<button type="button" role="tab" aria-selected="${active}" class="${active ? 'active' : ''}" data-action="${esc(action)}" data-value="${esc(val)}" ${extra} ${it.title ? `title="${esc(it.title)}"` : ''}>${ico}${it.label != null ? `<span>${esc(it.label)}</span>` : ''}</button>`;
  }).join('')}</div>`;
}
export function skeletonCards(n = 6, height = 190) {
  let out = '';
  for (let i = 0; i < n; i++) out += `<div class="sk-card"><div class="skeleton sk-line" style="width:38%;height:18px"></div><div class="skeleton sk-line" style="width:78%"></div><div class="skeleton sk-line" style="width:92%"></div><div class="skeleton sk-line" style="width:64%"></div><div class="skeleton" style="height:${Math.max(40, height - 118)}px;margin-top:12px;border-radius:12px"></div></div>`;
  return `<div class="sk-grid">${out}</div>`;
}
export function errorState(message, retryAction, retryLabel) {
  return `<div class="error-box"><svg class="ico" aria-hidden="true"><use href="#i-alert"></use></svg><div class="grow"><div class="break">${esc(message || t('common.error'))}</div>${retryAction ? `<div class="mt-8"><button type="button" class="btn sm" data-action="${esc(retryAction)}">${icon('refresh')}${esc(retryLabel || t('common.retry'))}</button></div>` : ''}</div></div>`;
}
export function emptyState({ iconName = 'inbox', title = '', text = '', actions = '', compact = false }) {
  return `<div class="empty ${compact ? 'compact' : ''}"><div class="empty-ico">${icon(iconName)}</div><h3>${esc(title)}</h3>${text ? `<p>${esc(text)}</p>` : ''}${actions ? `<div class="empty-actions">${actions}</div>` : ''}</div>`;
}
export function pageHead(eyebrow, title, sub, actions = '') {
  return `<div class="page-head"><div><div class="eyebrow">${esc(eyebrow)}</div><h1>${esc(title)}</h1>${sub ? `<p class="sub">${esc(sub)}</p>` : ''}</div>${actions ? `<div class="head-actions">${actions}</div>` : ''}</div>`;
}
export function sectionHead(title, right = '', iconName = '') {
  return `<div class="section-head"><h2>${iconName ? icon(iconName) : ''}${esc(title)}</h2>${right || ''}</div>`;
}
export function tagList(items, cls = '', max = 6) {
  const arr = safeArr(items).filter(Boolean).slice(0, max);
  return arr.map((x) => `<span class="badge ${cls}">${esc(x)}</span>`).join('');
}
/** Replace "<use href>" for a button's icon after a state flip without re-render. */
export function setButtonIcon(btn, iconName) {
  if (!btn) return;
  const use = btn.querySelector('use');
  if (use) use.setAttribute('href', `#i-${iconName}`);
}
