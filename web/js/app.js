// Hite Birth Craft Launcher — frontend entry point.
// Owns boot, shell rendering, routing, events, global layers (tasks, confirm,
// command palette), audio playback and settings application.

import { api } from './api.js';
import { state, ui, bootSettingsDefaults, normalizeInstance } from './store.js';
import { t, setLang, LANGS } from './i18n.js';
import * as U from './ui.js';
import { ACTIONS, LAYERS, INPUT_HANDLERS, CHANGE_HANDLERS, registerActions, registerPage } from './actions.js';
import pageModules, { PAGES } from './pages/index.js';

const appEl = document.getElementById('app');
const layerRoot = document.getElementById('layer-root');
const toastRoot = document.getElementById('toast-root');
const bgAudio = document.getElementById('bgm-audio');
const root = document.documentElement;
const cssEscape = (s) => (window.CSS && CSS.escape ? CSS.escape(String(s)) : String(s).replace(/["\\]/g, '\\$&'));
const clampN = (n, a, b) => Math.max(a, Math.min(b, n));

let mainScroller = null;
let booting = false;

/* ======================================================================= */
/*  small helpers                                                          */
/* ======================================================================= */
function detectInitialLang() {
  const list = String(navigator.language || 'zh-CN');
  if (/^zh-(TW|HK|MO|Hant)/i.test(list)) return 'zh-TW';
  if (/^ja/i.test(list)) return 'ja-JP';
  if (/^en/i.test(list)) return 'en-US';
  return 'zh-CN';
}

function hexToRgb(hex) {
  let h = String(hex || '').replace('#', '').trim();
  if (h.length === 3) h = h.split('').map((c) => c + c).join('');
  if (!/^[0-9a-f]{6}$/i.test(h)) return [98, 227, 197];
  return [parseInt(h.slice(0, 2), 16), parseInt(h.slice(2, 4), 16), parseInt(h.slice(4, 6), 16)];
}

function currentTrack() {
  const tracks = state.boot.musicTracks || [];
  if (!tracks.length) return null;
  return tracks.find((tr) => tr.id === state.settings.musicTrack) || tracks[0];
}

function backgroundUrlFor(s) {
  const e = state.boot.backgrounds || [];
  if (s.backgroundType === 'custom') {
    const hit = e.find((b) => b.kind === 'custom' && (b.id === s.backgroundFile || b.url === s.backgroundFile));
    if (hit) return hit.url;
    if (s.backgroundFile) return hit?.url || `https://data.hbc.local/backgrounds/${encodeURIComponent(s.backgroundFile)}`;
  }
  const preset = s.backgroundPreset || 'aurora';
  const hit = e.find((b) => b.kind === 'preset' && b.id === preset);
  return hit?.url || `assets/backgrounds/${preset}.svg`;
}

function resolvedTheme(s) {
  if (s.theme === 'system') {
    try { return window.matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light'; }
    catch { return 'dark'; }
  }
  return ['light', 'fresh'].includes(s.theme) ? 'light' : 'dark';
}

function applyAppearance() {
  const s = state.settings || bootSettingsDefaults();
  const theme = resolvedTheme(s);
  root.dataset.theme = theme;
  root.dataset.preset = s.theme || 'dark';
  root.dataset.layout = ['sidebar', 'rail', 'top'].includes(s.layout) ? s.layout : 'sidebar';
  root.dataset.density = s.density === 'compact' ? 'compact' : 'comfortable';
  const accent = /^#[0-9a-f]{6}$/i.test(s.accent || '') ? s.accent : '#62e3c5';
  let [r, g, b] = hexToRgb(accent);
  if (theme === 'light') {
    // Darken the accent slightly on light surfaces so coloured text and outlines stay readable.
    r = Math.round(r * 0.68); g = Math.round(g * 0.68); b = Math.round(b * 0.68);
  }
  const accentCss = `#${[r, g, b].map((v) => Math.max(0, Math.min(255, v)).toString(16).padStart(2, '0')).join('')}`;
  root.style.setProperty('--accent', accentCss);
  root.style.setProperty('--accent-rgb', `${r}, ${g}, ${b}`);
  const lum = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255;
  root.style.setProperty('--accent-ink', theme === 'light' ? '#f7fcff' : (lum > 0.56 ? '#05201b' : '#f5fbff'));
  root.style.setProperty('--glass-a', String(clampN(Number(s.glassOpacity ?? 56), 20, 90) / 100));
  root.style.setProperty('--glass-blur', `${clampN(Number(s.glassBlur ?? 18), 0, 40)}px`);
  root.style.setProperty('--bg-dim', String(clampN(Number(s.backgroundDim ?? 46), 0, 80)));
  root.style.setProperty('--bg-blur', `${clampN(Number(s.backgroundBlur ?? 0), 0, 24)}px`);
  root.classList.toggle('no-anim', s.animations === false);
  root.style.setProperty('--bg-image', `url("${String(backgroundUrlFor(s)).replace(/"/g, '%22')}")`);
}

function ensureActiveInstance() {
  const b = state.boot;
  const ids = (b.instances || []).map((i) => i.id);
  if (!b.activeInstanceId || !ids.includes(b.activeInstanceId)) b.activeInstanceId = ids[0] || '';
  return b.activeInstanceId;
}

function setInstances(list) {
  state.boot.instances = (Array.isArray(list) ? list : []).map(normalizeInstance);
  ensureActiveInstance();
  if (state.ui.home && state.ui.home.instanceId && !state.boot.instances.some((i) => i.id === state.ui.home.instanceId)) state.ui.home.instanceId = '';
  for (const key of ['instances', 'mods', 'resources', 'friends', 'diagnostics', 'home']) {
    const slice = state.ui[key];
    if (slice && slice.instanceId && !state.boot.instances.some((i) => i.id === slice.instanceId)) slice.instanceId = '';
  }
}

/** Returns a valid instance id for selection UIs and caches it on the slice. */
function pickInstance(slice, key = 'instanceId') {
  const list = state.boot.instances || [];
  if (!list.length) { if (slice) slice[key] = ''; return ''; }
  if (slice && slice[key] && list.some((i) => i.id === slice[key])) return slice[key];
  const active = ensureActiveInstance();
  const id = active || list[0].id;
  if (slice) slice[key] = id;
  return id;
}

let confirmReturn = null;

/* ================================= layers: confirm / tasks / command ===== */
function confirmBox(opts = {}) {
  return new Promise((resolve) => {
    if (state.pendingConfirm) { state.pendingConfirm.resolve(false); state.pendingConfirm = null; }
    if (state.layer && state.layer.name !== 'confirm') confirmReturn = state.layer;
    state.pendingConfirm = { resolve };
    state.layer = { name: 'confirm', data: {
      title: opts.title || t('confirm.title'),
      message: opts.message || '',
      confirmLabel: opts.confirmLabel || t('common.confirm'),
      cancelLabel: opts.cancelLabel || t('common.cancel'),
      danger: !!opts.danger,
      icon: opts.icon || (opts.danger ? 'alert' : 'help'),
    } };
    renderLayer();
  });
}

function finishConfirm(result) {
  const p = state.pendingConfirm;
  state.pendingConfirm = null;
  if (p) p.resolve(!!result);
}

LAYERS.confirm = {
  render(ctx, data) {
    return `<div class="modal narrow" role="alertdialog" aria-modal="true">
      <div class="layer-body" style="padding-top:24px">
        <div class="row top gap-12">
          <span class="task-ico" style="width:42px;height:42px;border-radius:13px;${data.danger ? 'color:var(--red);background:rgba(244,123,123,.13);border-color:rgba(244,123,123,.3)' : 'color:var(--accent);background:rgba(var(--accent-rgb),.13)'}">${U.icon(data.icon || 'help', 'lg')}</span>
          <div class="grow">
            <h2 style="font-size:18px;font-weight:670;letter-spacing:-.02em">${U.esc(data.title)}</h2>
            <div class="muted small mt-8" style="line-height:1.65;white-space:pre-wrap;overflow-wrap:anywhere">${U.esc(data.message || '')}</div>
          </div>
        </div>
      </div>
      <div class="layer-foot">
        <button class="btn ghost" data-action="confirm.cancel">${U.esc(data.cancelLabel || t('common.cancel'))}</button>
        <button class="btn ${data.danger ? 'danger solid' : 'primary'}" data-action="confirm.ok" data-focus="confirm-ok">${U.esc(data.confirmLabel || t('common.confirm'))}</button>
      </div>
    </div>`;
  },
  afterRender(ctx) { setTimeout(() => document.querySelector('[data-focus="confirm-ok"]')?.focus(), 30); },
};

function activeTasks() {
  return (state.boot.tasks || []).filter((x) => ['running', 'queued', 'paused'].includes(x.status));
}

function taskMetaHtml(task) {
  const p = U.percent(task.progress);
  const speed = U.fmtSpeed(task.speedBps);
  const eta = U.fmtEta(task.etaSec);
  const bytes = task.bytesTotal ? `${U.fmtBytes(task.bytesDone || 0)} / ${U.fmtBytes(task.bytesTotal)}` : '';
  return `${task.indeterminate ? `<span>${U.esc(t('tasks.working'))}</span>` : `<span class="num">${p}%</span>`}${bytes ? `<span class="num">${bytes}</span>` : ''}${speed ? `<span class="num">${speed}</span>` : ''}${eta ? `<span class="num">${U.esc(t('tasks.eta'))} ${eta}</span>` : ''}`;
}

function taskItemHtml(task) {
  const status = task.status || 'queued';
  const running = ['running', 'queued', 'paused'].includes(status);
  const p = U.percent(task.progress);
  const resultPath = task.result && typeof task.result === 'object' ? (task.result.path || '') : '';
  return `<div class="task-item ${U.esc(status)}" data-task-id="${U.esc(task.id)}">
    <div class="ti-head">
      <span class="task-ico">${U.icon(U.taskIcon(task.type))}</span>
      <div class="grow">
        <div class="ti-title">${U.esc(task.title || task.type || t('tasks.unnamed'))}</div>
        ${task.detail ? `<div class="ti-detail" data-task-detail>${U.esc(task.detail)}</div>` : ''}
        ${running ? `<div class="mt-8"><div class="progress thin ${task.indeterminate ? 'indeterminate' : ''}"><i style="${task.indeterminate ? '' : `width:${p}%`}"></i></div></div>
          <div class="ti-meta" data-task-meta>${taskMetaHtml(task)}</div>` : ''}
        ${status === 'failed' && task.error ? `<div class="ti-error">${U.esc(task.error)}</div>` : ''}
        ${resultPath ? `<div class="ti-result">${U.esc(resultPath)}</div>` : ''}
        ${Array.isArray(task.logs) && task.logs.length ? `<details data-task-logs ${status === 'failed' ? 'open' : ''}><summary>${U.esc(t('tasks.logs'))} (${task.logs.length})</summary><pre class="task-logs">${U.esc(task.logs.slice(-40).join('\n'))}</pre></details>` : ''}
      </div>
      <div class="col gap-6" style="align-items:flex-end;flex:none">
        ${running ? `<button class="btn sm" data-action="tasks.cancel" data-id="${U.esc(task.id)}">${U.icon('x')}${U.esc(t('tasks.cancel'))}</button>` : `<span class="badge ${status === 'completed' ? 'green' : status === 'failed' ? 'red' : ''}">${U.esc(U.taskStatusLabel(status))}</span>`}
        ${!running && resultPath ? `<button class="btn sm ghost" data-action="tasks.openPath" data-path="${U.esc(resultPath)}">${U.icon('folder')}${U.esc(t('tasks.open'))}</button>` : ''}
        ${!running ? `<button class="icon-btn sm" data-action="tasks.dismiss" data-id="${U.esc(task.id)}" title="${U.esc(t('tasks.dismiss'))}">${U.icon('trash')}</button>` : ''}
      </div>
    </div>
  </div>`;
}

function tasksPanelBodyHtml() {
  const tasks = state.boot.tasks || [];
  const live = tasks.filter((x) => ['running', 'queued', 'paused'].includes(x.status));
  const done = tasks.filter((x) => !['running', 'queued', 'paused'].includes(x.status))
    .sort((a, b) => new Date(b.updatedAt || b.createdAt || 0) - new Date(a.updatedAt || a.createdAt || 0));
  let body = '';
  if (!tasks.length) {
    body = U.emptyState({ iconName: 'inbox', title: t('tasks.empty'), text: t('tasks.emptyText') });
  } else {
    if (live.length) body += `<div class="task-section-title">${U.esc(t('tasks.inProgress'))} · ${live.length}</div>${live.map(taskItemHtml).join('')}`;
    if (done.length) body += `<div class="task-section-title">${U.esc(t('tasks.finished'))}</div>${done.slice(0, 20).map(taskItemHtml).join('')}`;
  }
  return body;
}

function findTaskNode(panel, id) {
  for (const el of panel.querySelectorAll('.task-item')) {
    if (el.dataset.taskId === id) return el;
  }
  return null;
}

function syncTaskClearButton() {
  const clearBtn = layerRoot?.querySelector('[data-task-clear]');
  if (!clearBtn) return;
  const hasDone = (state.boot.tasks || []).some((x) => !['running', 'queued', 'paused'].includes(x.status));
  clearBtn.classList.toggle('hidden', !hasDone);
}

// Rebuild only the list area (never the drawer/backdrop). Used when a task is added,
// changes phase, or its log section appears/disappears. Keeps scroll position, and
// crucially does not restart the drawer slide-in animation.
function refreshTasksPanelBody() {
  const panel = layerRoot?.querySelector('.tasks-panel');
  if (!panel) return false;
  const scrollTop = panel.scrollTop;
  panel.innerHTML = tasksPanelBodyHtml();
  panel.scrollTop = scrollTop;
  syncTaskClearButton();
  return true;
}

// High-frequency task.updated events only arrive for progress/speed/ETA changes.
// Patch those values in place so the drawer chrome, item nodes and CSS animations
// (indeterminate bar, progress flow) stay alive instead of being recreated every tick.
function updateTasksLayer(task, prev) {
  const panel = layerRoot?.querySelector('.tasks-panel');
  if (!panel) return false;
  const status = task.status || 'queued';
  const prevStatus = prev ? (prev.status || 'queued') : '';
  const item = findTaskNode(panel, task.id);
  const prevLogs = !!(prev && Array.isArray(prev.logs) && prev.logs.length);
  const nowLogs = Array.isArray(task.logs) && task.logs.length > 0;
  const structural = !item || !prev || prevStatus !== status ||
    !!prev.indeterminate !== !!task.indeterminate || prevLogs !== nowLogs;
  if (structural) return refreshTasksPanelBody();
  const titleEl = item.querySelector('.ti-title');
  const titleText = task.title || task.type || t('tasks.unnamed');
  if (titleEl && titleEl.textContent !== titleText) titleEl.textContent = titleText;
  const detailText = task.detail || '';
  let detailEl = item.querySelector('[data-task-detail]');
  if (detailText) {
    if (!detailEl && titleEl) {
      detailEl = document.createElement('div');
      detailEl.className = 'ti-detail';
      detailEl.setAttribute('data-task-detail', '');
      titleEl.insertAdjacentElement('afterend', detailEl);
    }
    if (detailEl && detailEl.textContent !== detailText) detailEl.textContent = detailText;
  } else if (detailEl) detailEl.remove();
  const metaEl = item.querySelector('[data-task-meta]');
  if (metaEl) {
    const html = taskMetaHtml(task);
    if (metaEl.innerHTML !== html) metaEl.innerHTML = html;
  }
  const bar = item.querySelector('.progress > i');
  if (bar && !task.indeterminate) bar.style.width = `${U.percent(task.progress)}%`;
  if (nowLogs) {
    const logsEl = item.querySelector('[data-task-logs]');
    if (logsEl) {
      const summary = logsEl.querySelector('summary');
      if (summary) {
        const summaryText = `${t('tasks.logs')} (${task.logs.length})`;
        if (summary.textContent !== summaryText) summary.textContent = summaryText;
      }
      const pre = logsEl.querySelector('pre');
      if (pre) {
        const logText = task.logs.slice(-40).join('\n');
        if (pre.textContent !== logText) pre.textContent = logText;
      }
    }
  }
  return true;
}

LAYERS.tasks = {
  render() {
    const tasks = state.boot.tasks || [];
    const done = tasks.filter((x) => !['running', 'queued', 'paused'].includes(x.status))
      .sort((a, b) => new Date(b.updatedAt || b.createdAt || 0) - new Date(a.updatedAt || a.createdAt || 0));
    const body = tasksPanelBodyHtml();
    return `<div class="drawer wide" role="dialog" aria-modal="true" aria-label="${U.esc(t('tasks.title'))}">
      <div class="layer-head">
        <div class="layer-titles"><h2>${U.icon('download')} ${U.esc(t('tasks.title'))}</h2><div class="layer-sub">${U.esc(t('tasks.sub'))}</div></div>
        <button class="btn sm ghost ${done.length ? '' : 'hidden'}" data-action="tasks.clearDone" data-task-clear>${U.icon('trash')}${U.esc(t('tasks.clearDone'))}</button>
        <button class="icon-btn layer-x" data-action="layer.close" aria-label="${U.esc(t('common.close'))}">${U.icon('x')}</button>
      </div>
      <div class="layer-body tasks-panel" style="padding:0 0 12px">${body}</div>
    </div>`;
  },
};

function commandList() {
  const pages = Object.entries(PAGES).map(([id, p]) => ({ icon: p.icon || 'arrow-right', label: p.title ? t(p.title) : t('nav.' + id), keywords: `${id} ${t('nav.' + id)}`, nav: id }));
  const items = [
    { icon: 'plus', label: t('cmd.newInstance'), act: 'instance.newWizard', keywords: 'new create instance wizard' },
    { icon: 'user', label: t('cmd.addAccount'), act: 'account.openAdd', keywords: 'add account login' },
    { icon: 'play', label: t('cmd.toggleMusic'), act: 'bgm.toggle', keywords: 'music bgm play pause' },
    { icon: 'refresh', label: t('cmd.reloadBootstrap'), act: 'app.reloadBootstrap', keywords: 'reload refresh bootstrap' },
    ...pages,
    ...(state.boot.instances || []).map((inst) => ({ icon: 'play', label: `${t('cmd.launch')} · ${inst.name}`, keywords: `launch ${inst.name} ${inst.versionId}`, act: 'home.launchInstance', attrs: `data-id="${U.esc(inst.id)}"`, sub: `${inst.icon} ${inst.versionId} · ${U.loaderText(inst.loader)}` })),
  ];
  return items;
}

LAYERS.command = {
  render(ctx, data) {
    const q = String(data.query || '').trim().toLowerCase();
    const all = commandList();
    const filtered = !q ? all.slice(0, 12) : all.filter((c) => `${c.label} ${c.keywords || ''}`.toLowerCase().includes(q)).slice(0, 14);
    const rows = filtered.map((c, i) => `<button type="button" class="pick-row" ${c.nav ? `data-action="command.run" data-nav="${U.esc(c.nav)}"` : `data-action="command.run" data-act="${U.esc(c.act)}"`} ${c.attrs || ''}>
      <span class="task-ico" style="width:30px;height:30px;border-radius:9px">${U.icon(c.icon)}</span>
      <span class="pr-main"><span class="pr-title">${U.esc(c.label)}</span>${c.sub ? `<span class="pr-sub">${U.esc(c.sub)}</span>` : ''}</span>
      ${i === 0 ? `<span class="kbd">Enter</span>` : ''}
    </button>`).join('');
    return `<div class="modal" role="dialog" aria-modal="true" aria-label="${U.esc(t('cmd.title'))}" style="width:min(620px,100%);align-self:flex-start;margin-top:8vh">
      <div class="layer-body" style="padding:14px">
        <div class="searchbox" style="margin-bottom:10px">${U.icon('search')}<input class="input" type="text" autocomplete="off" spellcheck="false" data-focus="command-input" data-input="command.query" placeholder="${U.esc(t('cmd.placeholder'))}" value="${U.esc(data.query || '')}"></div>
        <div class="pick-list" style="max-height:min(54vh,460px)">${rows || `<div class="rel-empty-group" style="padding:20px;text-align:center">${U.esc(t('cmd.noResults'))}</div>`}</div>
        <div class="row between mt-12 faint tiny" style="padding:4px 4px 0"><span>${U.esc(t('cmd.hintNav'))}</span><span><span class="kbd">Esc</span> ${U.esc(t('common.close'))}</span></div>
      </div>
    </div>`;
  },
  afterRender() { setTimeout(() => { const el = document.querySelector('[data-focus="command-input"]'); if (el) { el.focus(); const n = el.value.length; try { el.setSelectionRange(n, n); } catch {} } }, 30); },
};

/* ========================================================== shell rendering */
function navGroups() {
  return [
    { label: t('nav.group.play'), items: [['home', 'home'], ['instances', 'box'], ['versions', 'layers'], ['resources', 'grid'], ['mods', 'puzzle']] },
    { label: t('nav.group.social'), items: [['accounts', 'user'], ['friends', 'users'], ['servers', 'server']] },
    { label: t('nav.group.system'), items: [['diagnostics', 'activity'], ['appearance', 'palette'], ['settings', 'settings']] },
  ];
}

function bgmCardHtml() {
  const tr = currentTrack();
  const vol = Math.round(clampN(Number(state.settings.musicVolume ?? 0.7), 0, 1) * 100);
  const playing = state.audio.playing;
  return `<div class="bgm-card" aria-label="${U.esc(t('bgm.player'))}">
    <div class="bgm-head">
      <div class="bgm-cover" data-bgm-cover>${U.icon('music')}</div>
      <div class="bgm-meta"><div class="bgm-title" data-bgm-title>${U.esc(tr ? tr.name : t('bgm.noTrack'))}</div><div class="bgm-sub" data-bgm-sub>${U.esc(t('bgm.nowPlaying'))}</div></div>
    </div>
    <div class="bgm-btns">
      <button class="bgm-btn" data-action="bgm.prev" title="${U.esc(t('bgm.prev'))}" aria-label="${U.esc(t('bgm.prev'))}">${U.icon('skip-back')}</button>
      <button class="bgm-btn main" data-action="bgm.toggle" data-bgm-main title="${U.esc(playing ? t('bgm.pause') : t('bgm.play'))}" aria-label="${U.esc(t('bgm.play'))}">${U.icon(playing ? 'pause' : 'play')}</button>
      <button class="bgm-btn" data-action="bgm.next" title="${U.esc(t('bgm.next'))}" aria-label="${U.esc(t('bgm.next'))}">${U.icon('skip-forward')}</button>
    </div>
    <div class="bgm-progress"><i data-bgm-progress></i></div>
    <div class="bgm-vol">${U.icon('volume')}<input type="range" min="0" max="100" step="1" value="${vol}" style="--val:${vol}%" data-input="bgm.volume" data-focus="bgm-vol-side" aria-label="${U.esc(t('bgm.volume'))}"></div>
  </div>`;
}

function tasksWideHtml(count, progress) {
  return `<button class="tasks-wide" data-action="tasks.open" title="${U.esc(t('tasks.title'))}">
    <span data-task-pulse class="${count ? '' : 'hidden'}" style="display:inline-flex">${U.icon('download')}</span>
    <span data-task-pulse-static class="${count ? 'hidden' : ''}" style="display:inline-flex">${U.icon('download')}</span>
    <span>${U.esc(t('tasks.title'))}</span>
    <span class="mini-meter"><i style="width:${Math.round(progress || 0)}%"></i></span>
    <span class="count ${count ? '' : 'zero'}" data-task-count>${count}</span>
  </button>`;
}

function renderShell() {
  if (!state.ready) return;
  const titlebar = document.getElementById('titlebar');
  const sidebar = document.getElementById('sidebar');
  if (!titlebar || !sidebar) return;
  const active = activeTasks();
  const count = active.length;
  const progress = count ? (active.reduce((a, x) => a + (x.indeterminate ? 0.3 : U.percent(x.progress) / 100), 0) / count) * 100 : 0;
  const account = (state.boot.accounts || []).find((a) => a.id === state.boot.activeAccountId) || (state.boot.accounts || [])[0];
  const accName = account ? account.name : t('win.noAccount');
  titlebar.innerHTML = `
    <div class="tb-brand"><img src="./assets/icon.svg" alt=""><span class="tb-name">Hite Birth Craft</span><span class="tb-tag">Launcher</span></div>
    <div class="tb-drag" data-window-drag title="${U.esc(t('win.drag'))}"></div>
    <div class="tb-right">
      <button class="tb-acct" data-action="nav" data-route="accounts" title="${U.esc(t('win.account'))}">${U.avatarHtml(accName, 'sm')}<span class="tb-acct-name">${U.esc(accName)}</span></button>
      <button class="tasks-pill" data-action="tasks.open" title="${U.esc(t('tasks.title'))}">
        <span class="pulse-dot ${count ? '' : 'hidden'}" data-task-pulse></span>${U.icon('download')}<span>${U.esc(t('win.tasks'))}</span><span class="count ${count ? '' : 'zero'}" data-task-count>${count}</span>
      </button>
      <div class="win-controls">
        <button class="win-btn" data-action="window.min" title="${U.esc(t('win.min'))}" aria-label="${U.esc(t('win.min'))}">${U.icon('minus')}</button>
        <button class="win-btn" data-action="window.max" title="${U.esc(t('win.max'))}" aria-label="${U.esc(t('win.max'))}">${U.icon(state.maximized ? 'restore' : 'maximize')}</button>
        <button class="win-btn close" data-action="window.close" title="${U.esc(t('win.close'))}" aria-label="${U.esc(t('win.close'))}">${U.icon('x')}</button>
      </div>
    </div>`;
  const cur = state.route;
  const nav = navGroups().map((g) => `<div class="nav-section">${U.esc(g.label)}</div>` + g.items.map(([id, ic]) => {
    const label = t('nav.' + id);
    return `<button class="nav-item ${cur === id ? 'active' : ''}" data-action="nav" data-route="${id}" title="${U.esc(label)}" ${cur === id ? 'aria-current="page"' : ''}>${U.icon(ic)}<span class="nav-label">${U.esc(label)}</span>${id === 'instances' && (state.boot.instances || []).length ? `<span class="nav-badge">${state.boot.instances.length}</span>` : ''}</button>`;
  }).join('')).join('');
  sidebar.innerHTML = `<nav class="nav" aria-label="${U.esc(t('nav.primary'))}">${nav}</nav><div class="side-foot">${bgmCardHtml()}${tasksWideHtml(count, progress)}</div>`;
  syncAudioUI();
  const pageTitle = t('nav.' + cur);
  document.title = `${state.ready ? pageTitle + ' · ' : ''}Hite Birth Craft`;
  document.documentElement.lang = state.lang;
}

function updateTaskBadges() {
  const active = activeTasks();
  const count = active.length;
  const progress = count ? (active.reduce((a, x) => a + (x.indeterminate ? 0.3 : U.percent(x.progress) / 100), 0) / count) * 100 : 0;
  document.querySelectorAll('[data-task-count]').forEach((el) => { el.textContent = String(count); el.classList.toggle('zero', count === 0); });
  document.querySelectorAll('[data-task-pulse]').forEach((el) => el.classList.toggle('hidden', count === 0));
  document.querySelectorAll('[data-task-pulse-static]').forEach((el) => el.classList.toggle('hidden', count !== 0));
  document.querySelectorAll('.tasks-wide .mini-meter i').forEach((el) => { el.style.width = `${Math.round(progress)}%`; });
}

function captureFocus(container) {
  const a = document.activeElement;
  if (!a || !container.contains(a) || !a.dataset || !a.dataset.focus) return null;
  let s0 = null, s1 = null;
  try { s0 = a.selectionStart; s1 = a.selectionEnd; } catch { /* not a text input */ }
  return { key: a.dataset.focus, s0, s1 };
}

function restoreFocus(container, snap) {
  if (!snap) return;
  const el = container.querySelector(`[data-focus="${cssEscape(snap.key)}"]`);
  if (!el) return;
  try { el.focus({ preventScroll: true }); if (snap.s0 != null && typeof snap.s0 === 'number' && typeof el.setSelectionRange === 'function') el.setSelectionRange(snap.s0, snap.s1); } catch { /* ignore */ }
}

function renderMain() {
  if (!mainScroller || !state.ready) return;
  const page = PAGES[state.route] || PAGES.home;
  const snap = captureFocus(mainScroller);
  const scrollTop = mainScroller.scrollTop;
  let inner;
  try { inner = page.render(ctx); }
  catch (err) {
    console.error('[render]', state.route, err);
    inner = `<div class="error-box"><svg class="ico"><use href="#i-alert"></use></svg><div><div class="strong">${U.esc(t('common.renderError'))}</div><div class="small mt-4 break">${U.esc(String(err?.message || err))}</div></div></div>`;
  }
  mainScroller.innerHTML = `<div class="page" id="page" data-page="${U.esc(state.route)}">${inner}</div>`;
  mainScroller.scrollTop = scrollTop;
  restoreFocus(mainScroller, snap);
  try { page.afterRender?.(ctx); } catch (err) { console.error('[afterRender]', state.route, err); }
  if (state.focusAfter) {
    const sel = state.focusAfter; state.focusAfter = null;
    try {
      const el = mainScroller.querySelector(sel);
      if (el) {
        el.scrollIntoView({ block: 'center', behavior: state.settings.animations === false ? 'auto' : 'smooth' });
        el.focus({ preventScroll: true });
        el.classList.add('flash-field');
        setTimeout(() => el.classList.remove('flash-field'), 1800);
      }
    } catch (err) { console.warn('[focusAfter]', err); }
  }
}

function renderLayer() {
  if (!layerRoot) return;
  if (!state.layer) { layerRoot.innerHTML = ''; document.body.classList.remove('has-layer'); return; }
  const def = LAYERS[state.layer.name];
  if (!def) { console.warn('[layer] unknown layer', state.layer.name); state.layer = null; layerRoot.innerHTML = ''; return; }
  const prevBody = layerRoot.querySelector('.layer-body');
  const scrollTop = prevBody ? prevBody.scrollTop : 0;
  const snap = captureFocus(layerRoot);
  let panel;
  try { panel = def.render(ctx, state.layer.data || {}); }
  catch (err) {
    console.error('[layer render]', state.layer.name, err);
    panel = `<div class="modal"><div class="layer-head"><div class="layer-titles"><h2>${U.esc(t('common.error'))}</h2></div><button class="icon-btn layer-x" data-action="layer.close">${U.icon('x')}</button></div><div class="layer-body">${U.errorState(String(err?.message || err))}</div></div>`;
  }
  layerRoot.innerHTML = `<div class="layer-root-inner"><div class="layer-backdrop" data-action="layer.close"></div>${panel}</div>`;
  document.body.classList.add('has-layer');
  const body = layerRoot.querySelector('.layer-body');
  if (body && scrollTop) body.scrollTop = scrollTop;
  restoreFocus(layerRoot, snap);
  try { def.afterRender?.(ctx, state.layer.data || {}); } catch (err) { console.error(err); }
}

function openLayer(name, data = {}) {
  if (state.pendingConfirm && name !== 'confirm') { finishConfirm(false); }
  if (name !== 'confirm') confirmReturn = null;
  if (state.layer && state.layer.name !== name) { try { LAYERS[state.layer.name]?.onClose?.(ctx, state.layer.data || {}); } catch (err) { console.error('[layer onClose]', state.layer.name, err); } }
  state.layer = { name, data: data || {} };
  renderLayer();
}

function closeLayer() {
  if (state.layer?.name === 'confirm' && confirmReturn) {
    finishConfirm(false);
    state.layer = confirmReturn; confirmReturn = null;
    renderLayer();
    return;
  }
  if (state.pendingConfirm) finishConfirm(false);
  const cur = state.layer;
  if (cur) { try { LAYERS[cur.name]?.onClose?.(ctx, cur.data || {}); } catch (err) { console.error('[layer onClose]', cur.name, err); } }
  state.layer = null;
  renderLayer();
}

function toast(level, message, opts = {}) {
  const item = { id: U.uid('t'), level: ['info', 'success', 'warning', 'error'].includes(level) ? level : 'info', message: String(message ?? '') };
  if (!item.message) return;
  state.toasts.push(item);
  renderToasts();
  const ttl = opts.duration || (item.level === 'error' ? 6500 : 4600);
  setTimeout(() => dismissToast(item.id), ttl);
}

function dismissToast(id) {
  const el = toastRoot.querySelector(`[data-toast-id="${cssEscape(id)}"]`);
  if (!el) { state.toasts = state.toasts.filter((x) => x.id !== id); renderToasts(); return; }
  el.classList.add('out');
  setTimeout(() => { state.toasts = state.toasts.filter((x) => x.id !== id); renderToasts(); }, 210);
}

function renderToasts() {
  const items = state.toasts.slice(-5);
  toastRoot.innerHTML = items.map((x) => `<div class="toast ${x.level}" data-toast-id="${U.esc(x.id)}" role="${x.level === 'error' ? 'alert' : 'status'}">
    <span class="t-ico">${U.icon({ success: 'check-circle', error: 'x-circle', warning: 'alert', info: 'info' }[x.level] || 'info')}</span>
    <div class="t-msg">${U.esc(x.message)}</div>
    <button class="icon-btn sm t-close" data-action="toast.dismiss" data-id="${U.esc(x.id)}" aria-label="${U.esc(t('common.close'))}">${U.icon('x')}</button>
  </div>`).join('');
}

/* ============================================================== audio/BGM */
function loadTrackSrc(track) {
  if (!track || !bgAudio) return;
  if (state.audio.trackId === track.id && bgAudio.getAttribute('src')) return;
  state.audio.trackId = track.id;
  state.audio.currentTime = 0; state.audio.duration = 0;
  bgAudio.src = track.url;
  try { bgAudio.load(); } catch { /* ignore */ }
}

function playAudio() {
  const tr = currentTrack();
  if (!tr) { toast('warning', t('toast.noTracks')); return; }
  loadTrackSrc(tr);
  const p = bgAudio.play();
  if (p && typeof p.catch === 'function') p.catch(() => { state.audio.playing = false; syncAudioUI(); });
}

function selectTrack(id, { autoplay = true, persist = true } = {}) {
  const tracks = state.boot.musicTracks || [];
  const tr = tracks.find((x) => x.id === id);
  if (!tr) return;
  state.settings.musicTrack = id;
  if (state.boot.settings) state.boot.settings.musicTrack = id;
  loadTrackSrc(tr);
  if (persist) api.call('settings.update', { patch: { musicTrack: id } }).catch(() => {});
  if (autoplay) playAudio(); else if (bgAudio) bgAudio.pause();
  syncAudioUI();
}

function stepTrack(dir, autoplay = true) {
  const tracks = state.boot.musicTracks || [];
  if (!tracks.length) { toast('warning', t('toast.noTracks')); return; }
  let i = tracks.findIndex((x) => x.id === (currentTrack()?.id));
  if (i < 0) i = 0;
  const next = tracks[(i + dir + tracks.length) % tracks.length];
  if (next) selectTrack(next.id, { autoplay });
}

function toggleAudio() {
  if (!currentTrack()) { toast('warning', t('toast.noTracks')); return; }
  if (bgAudio.paused) playAudio(); else bgAudio.pause();
}

function syncAudioUI() {
  const tr = currentTrack();
  const playing = !!state.audio.playing;
  const pct = state.audio.duration > 0 ? clampN((state.audio.currentTime / state.audio.duration) * 100, 0, 100) : 0;
  document.querySelectorAll('[data-bgm-title]').forEach((el) => { el.textContent = tr ? tr.name : t('bgm.noTrack'); });
  document.querySelectorAll('[data-bgm-sub]').forEach((el) => { el.textContent = playing ? t('bgm.playingNow') : t('bgm.nowPlaying'); });
  document.querySelectorAll('[data-bgm-cover]').forEach((el) => el.classList.toggle('playing', playing));
  document.querySelectorAll('[data-bgm-main]').forEach((btn) => {
    const use = btn.querySelector('use'); if (use) use.setAttribute('href', playing ? '#i-pause' : '#i-play');
    btn.title = playing ? t('bgm.pause') : t('bgm.play'); btn.setAttribute('aria-label', btn.title);
  });
  document.querySelectorAll('[data-bgm-progress]').forEach((el) => { el.style.width = `${pct}%`; });
  const vol = Math.round(clampN(Number(state.settings.musicVolume ?? 0.7), 0, 1) * 100);
  document.querySelectorAll('input[data-input="bgm.volume"]').forEach((inp) => { if (document.activeElement !== inp) inp.value = String(vol); inp.style.setProperty('--val', `${vol}%`); });
  document.querySelectorAll('[data-bgm-clock]').forEach((el) => { el.textContent = `${U.fmtClock(state.audio.currentTime)} / ${U.fmtClock(state.audio.duration)}`; });
  document.querySelectorAll('[data-bgm-tracks] .track-row').forEach((row) => row.classList.toggle('active', row.dataset.trackId === (tr?.id || '')));
}

function initAudio() {
  if (!bgAudio) return;
  bgAudio.volume = clampN(Number(state.settings.musicVolume ?? 0.7), 0, 1);
  state.audio.volume = bgAudio.volume;
  const tr = currentTrack();
  if (tr) { loadTrackSrc(tr); state.audio.ready = true; if (state.settings.musicEnabled) playAudio(); }
  updateMediaSession();
  syncAudioUI();
  lastSmtcEnabled = state.settings.smtcEnabled !== false; lastSmtcSig = '';
  pushSmtc(true);
}

let lastSmtcSig = '';
let lastSmtcEnabled = null;
function pushSmtc(force = false) {
  if (!state.ready) return;
  const tr = currentTrack();
  const enabled = state.settings.smtcEnabled !== false;
  const status = !enabled ? 'stopped' : (state.audio.playing ? 'playing' : ((state.audio.currentTime || 0) > 0.2 ? 'paused' : 'stopped'));
  const payload = {
    title: tr ? tr.name : '', artist: 'Hite Birth Craft', album: 'Hite Birth Craft · 背景音乐', status,
    duration: Math.round((Number(state.audio.duration) || 0) * 100) / 100,
    position: Math.round((Number(state.audio.currentTime) || 0) * 100) / 100,
  };
  const sig = `${payload.title}|${status}|${Math.round(payload.duration)}`;
  if (!force && sig === lastSmtcSig) return;
  lastSmtcSig = sig;
  try { api.mediaSmtcUpdate(payload); } catch { /* SMTC is an optional host capability */ }
}

function updateMediaSession() {
  try {
    if (!('mediaSession' in navigator)) return;
    const tr = currentTrack();
    if (tr && window.MediaMetadata) navigator.mediaSession.metadata = new MediaMetadata({ title: tr.name, artist: 'Hite Birth Craft', album: t('bgm.album') });
    if (navigator.mediaSession.setActionHandler) {
      navigator.mediaSession.setActionHandler('play', () => playAudio());
      navigator.mediaSession.setActionHandler('pause', () => bgAudio.pause());
      navigator.mediaSession.setActionHandler('nexttrack', () => stepTrack(1, true));
      navigator.mediaSession.setActionHandler('previoustrack', () => stepTrack(-1, true));
    }
  } catch { /* media session is optional */ }
}

function bindAudio() {
  if (!bgAudio) return;
  bgAudio.addEventListener('play', () => { state.audio.playing = true; syncAudioUI(); pushSmtc(); });
  bgAudio.addEventListener('pause', () => { state.audio.playing = false; syncAudioUI(); pushSmtc(); });
  bgAudio.addEventListener('seeked', () => { state.audio.currentTime = bgAudio.currentTime || 0; pushSmtc(true); });
  bgAudio.addEventListener('timeupdate', () => { state.audio.currentTime = bgAudio.currentTime || 0; state.audio.duration = Number.isFinite(bgAudio.duration) ? bgAudio.duration : 0; syncAudioUI(); });
  bgAudio.addEventListener('durationchange', () => { state.audio.duration = Number.isFinite(bgAudio.duration) ? bgAudio.duration : 0; syncAudioUI(); });
  bgAudio.addEventListener('ended', () => { state.audio.playing = false; if (state.settings.musicEnabled) stepTrack(1, true); else pushSmtc(true); });
  bgAudio.addEventListener('error', () => { if (bgAudio.getAttribute('src')) { state.audio.playing = false; syncAudioUI(); } });
  bgAudio.volume = clampN(Number(state.settings.musicVolume ?? 0.7), 0, 1);
}

function handleSmtcButton(button) {
  if (button === 'play') playAudio();
  else if (button === 'pause') bgAudio.pause();
  else if (button === 'next') stepTrack(1, true);
  else if (button === 'previous') stepTrack(-1, true);
}

/* =========================================================== settings sync */
let pendingPatch = null;
let patchTimer = null;
function queueSettingsPatch(patch, opts = {}) {
  pendingPatch = { ...(pendingPatch || {}), ...patch };
  clearTimeout(patchTimer);
  patchTimer = setTimeout(async () => {
    const p = pendingPatch; pendingPatch = null; if (!p) return;
    try {
      const res = await api.call('settings.update', { patch: p });
      applySettingsResult(res);
      if (opts.rerender) renderMain();
    } catch (err) {
      toast('error', err?.message || String(err));
    }
  }, opts.delay ?? 260);
}

function applySettingsResult(res) {
  if (!res || typeof res !== 'object') return;
  if (res.settings) { state.boot.settings = bootSettingsDefaults(res.settings); state.settings = state.boot.settings; }
  if (Array.isArray(res.backgrounds)) state.boot.backgrounds = res.backgrounds;
  if (Array.isArray(res.musicTracks)) state.boot.musicTracks = res.musicTracks;
  const nextLang = state.settings.language || 'zh-CN';
  if (state.lang !== nextLang) { state.lang = nextLang; setLang(nextLang); }
  // If the current track disappeared or settings.musicTrack points to nothing new, fall back gracefully.
  const tr = currentTrack();
  if (tr) {
    if (tr.id !== state.settings.musicTrack) { state.settings.musicTrack = tr.id; if (state.boot.settings) state.boot.settings.musicTrack = tr.id; }
    if (state.audio.trackId !== tr.id) {
      loadTrackSrc(tr);
      if (state.settings.musicEnabled) playAudio();
    }
  } else if (bgAudio.getAttribute('src')) {
    bgAudio.pause(); bgAudio.removeAttribute('src'); state.audio.trackId = ''; state.audio.playing = false; state.audio.duration = 0;
  }
  if (bgAudio) bgAudio.volume = clampN(Number(state.settings.musicVolume ?? 0.7), 0, 1);
  applyAppearance();
  updateMediaSession();
  if (lastSmtcEnabled !== (state.settings.smtcEnabled !== false)) {
    lastSmtcEnabled = state.settings.smtcEnabled !== false; lastSmtcSig = '';
    pushSmtc(true);
  }
  renderShell();
  syncAudioUI();
}

async function persistSettings(patch, { rerender = true, silent = false } = {}) {
  try {
    const res = await api.call('settings.update', { patch });
    applySettingsResult(res);
    if ('musicEnabled' in patch && patch.musicEnabled) playAudio();
    if ('musicEnabled' in patch && patch.musicEnabled === false) bgAudio.pause();
    if (rerender) renderMain();
    return res;
  } catch (err) {
    if (!silent) { toast('error', err?.message || String(err)); err.__toasted = true; }
    throw err;
  }
}

/* ============================================================ bootstrapping */
function normalizeBootstrap(raw) {
  const b = raw && typeof raw === 'object' ? raw : {};
  return {
    settings: bootSettingsDefaults(b.settings || {}),
    instances: (Array.isArray(b.instances) ? b.instances : []).map(normalizeInstance),
    accounts: Array.isArray(b.accounts) ? b.accounts : [],
    activeInstanceId: b.activeInstanceId || '',
    activeAccountId: b.activeAccountId || '',
    favorites: Array.isArray(b.favorites) ? b.favorites : [],
    friends: Array.isArray(b.friends) ? b.friends : [],
    tasks: Array.isArray(b.tasks) ? b.tasks : [],
    javas: Array.isArray(b.javas) ? b.javas : [],
    system: b.system || {},
    manifest: b.manifest || {},
    backgrounds: Array.isArray(b.backgrounds) ? b.backgrounds : [],
    musicTracks: Array.isArray(b.musicTracks) ? b.musicTracks : [],
    availableLoaders: Array.isArray(b.availableLoaders) && b.availableLoaders.length ? b.availableLoaders : ['vanilla', 'fabric', 'forge', 'neoforge', 'quilt'],
  };
}

function ingestBootstrap(raw) {
  const b = normalizeBootstrap(raw);
  state.boot = b;
  state.settings = b.settings;
  state.lang = b.settings.language || 'zh-CN';
  setLang(state.lang);
  state.knownResources = {};
  ensureActiveInstance();
  applyAppearance();
}

async function refreshBootstrap({ keepLayer = true } = {}) {
  try {
    const raw = await api.call('app.bootstrap', {});
    const curLayer = keepLayer ? state.layer : null;
    const prevTracks = state.boot.musicTracks || [];
    ingestBootstrap(raw);
    if (curLayer && LAYERS[curLayer.name]) { state.layer = curLayer; renderLayer(); } else if (!keepLayer) closeLayer();
    renderShell(); renderMain();
    initAudio();
    if (prevTracks.length && !(state.boot.musicTracks || []).length) syncAudioUI();
  } catch (err) { toast('error', err?.message || String(err)); }
}

/* ================================================================ routing */
let navToken = 0;
async function navigate(route, params = {}, opts = {}) {
  if (!PAGES[route]) route = 'home';
  const token = ++navToken;
  state.prevRoute = state.route;
  state.route = route;
  state.params = params || {};
  if (state.layer && !opts.keepLayer) closeLayer();
  state.focusAfter = null;
  renderShell();
  if (mainScroller) mainScroller.scrollTop = 0;
  renderMain();
  const page = PAGES[route];
  if (page && page.onEnter) { try { await page.onEnter(ctx, state.params); } catch (err) { console.error('[onEnter]', route, err); } }
  if (token !== navToken) return;
  if (page && page.load) {
    try { await page.load(ctx, { force: false, token }); }
    catch (err) { console.error('[load]', route, err); if (!err?.__toasted) toast('error', err?.message || String(err)); }
  }
  if (token !== navToken || state.route !== route) return;
  renderShell();
  renderMain();
}

/* ============================================================== events */
let refreshInstancesTimer = null;
function refreshInstancesSoon(delay = 350) {
  clearTimeout(refreshInstancesTimer);
  refreshInstancesTimer = setTimeout(async () => {
    try {
      const list = await api.call('instances.list', {});
      setInstances(list);
      renderShell();
      if (!['settings', 'appearance'].includes(state.route)) renderMain();
      const ln = state.layer?.name;
      if (ln === 'tasks') refreshTasksPanelBody();
      else if (ln && ln !== 'instance-detail') renderLayer();
    } catch (err) { console.warn('[instances.list]', err); }
  }, delay);
}

function onTaskUpdated(task) {
  if (!task || !task.id) return;
  const tasks = state.boot.tasks;
  const i = tasks.findIndex((x) => x.id === task.id);
  const prev = i >= 0 ? tasks[i] : null;
  let current;
  if (i >= 0) { tasks[i] = { ...prev, ...task }; current = tasks[i]; }
  else { tasks.unshift(task); current = tasks[0]; }
  updateTaskBadges();
  if (state.layer) {
    const n = state.layer.name;
    if (n === 'tasks') updateTasksLayer(current, prev);
    else if (n === 'create-progress' && state.layer.data.taskId === task.id) renderLayer();
    else if (n === 'instance-detail' && state.layer.data.tab === 'components' && state.layer.data.compTaskId === task.id) renderLayer();
    else if (n === 'modpack-export' && state.layer.data.taskId === task.id) renderLayer();
  }
  const terminal = ['completed', 'failed', 'cancelled'].includes(task.status);
  const wasTerminal = prev && ['completed', 'failed', 'cancelled'].includes(prev.status);
  if (terminal && !wasTerminal) onTaskFinished(current);
}

function onTaskFinished(task) {
  if (task.status === 'completed') toast('success', `${t('toast.taskCompleted')} · ${task.title || ''}`.trim());
  else if (task.status === 'failed') toast('error', task.error ? `${task.title ? task.title + ': ' : ''}${task.error}` : `${t('toast.taskFailed')} · ${task.title || ''}`);
  else if (task.status === 'cancelled') toast('info', `${t('toast.taskCancelled')} · ${task.title || ''}`);
  refreshInstancesSoon(400);
  try { PAGES[state.route]?.onTaskFinished?.(ctx, task); } catch (err) { console.error('[onTaskFinished]', err); }
}

function handleEvent(ev, data) {
  try {
    for (const mod of pageModules) { if (typeof mod.onEvent === 'function') mod.onEvent(ctx, ev, data); }
    switch (ev) {
      case 'task.updated': onTaskUpdated(data); break;
      case 'instances.changed': {
        setInstances(data?.instances || []);
        renderShell();
        if (!['settings', 'appearance'].includes(state.route)) renderMain();
        const ln = state.layer?.name;
        if (ln === 'tasks') refreshTasksPanelBody();
        else if (ln && !['instance-detail', 'settings-draft'].includes(ln)) renderLayer();
        break;
      }
      case 'game.started': {
        const inst = state.boot.instances.find((x) => x.id === data?.instanceId);
        if (inst) { inst.playing = true; if (data.startedAt) inst.lastPlayed = new Date(data.startedAt).toISOString(); }
        if (state.ui.home) { state.ui.home.launching = ''; }
        state.lastExit = null;
        renderShell();
        if (!['settings', 'appearance'].includes(state.route)) renderMain();
        break;
      }
      case 'game.log': {
        const id = data?.instanceId || ''; const line = String(data?.line ?? '');
        if (!id || !line) break;
        const arr = state.logs[id] || (state.logs[id] = []);
        arr.push(line); if (arr.length > 400) arr.splice(0, arr.length - 400);
        state.logsRev++;
        if (state.route === 'home') {
          const body = document.getElementById('home-log-body');
          if (body && body.dataset.instanceId === id) {
            if (body.querySelector('.empty-line')) body.innerHTML = '';
            const span = document.createElement('div'); span.textContent = line; body.appendChild(span);
            while (body.children.length > 200) body.removeChild(body.firstChild);
            body.scrollTop = body.scrollHeight;
          }
        }
        break;
      }
      case 'game.exit': {
        const id = data?.instanceId || '';
        const inst = state.boot.instances.find((x) => x.id === id);
        if (inst) inst.playing = false;
        if (state.ui.home) state.ui.home.launching = '';
        state.lastExit = { instanceId: id, code: data?.code, abnormal: !!data?.abnormal, diagnosis: data?.diagnosis || [], at: Date.now() };
        if (state.moduleOnGameExit) state.moduleOnGameExit(ctx, data);
        const name = inst ? inst.name : id;
        if (data?.abnormal) toast('warning', t('toast.gameExitAbnormal', { name, code: data?.code ?? '?' }));
        else toast('info', t('toast.gameExit', { name, code: data?.code ?? 0 }));
        renderShell();
        if (!['settings', 'appearance'].includes(state.route)) renderMain();
        refreshInstancesSoon(250);
        break;
      }
      case 'versions.updated': {
        state.boot.manifest = { ...(state.boot.manifest || {}), latest: data?.latest, count: data?.count, fetchedAt: data?.fetchedAt };
        const mod = PAGES[state.route];
        if (state.route === 'versions' && mod?.onManifestUpdated) { try { mod.onManifestUpdated(ctx, data); } catch (err) { console.error(err); } }
        else if (state.route === 'home') renderMain();
        break;
      }
      case 'toast': if (data?.message) toast(data.level || 'info', data.message); break;
      case 'java.installed': {
        const j = data?.java;
        if (!j?.path) break;
        const next = (state.boot.javas || []).filter((x) => x.path !== j.path);
        next.push(j);
        state.boot.javas = next;
        if (data.instanceId) {
          const inst = (state.boot.instances || []).find((x) => x.id === data.instanceId);
          if (inst) inst.javaPath = j.path;
        }
        renderShell();
        if (!['settings', 'appearance'].includes(state.route)) renderMain();
        break;
      }
      case 'smtc.button': handleSmtcButton(data?.button); break;
      case 'smtc.state': state.smtc = { ok: !!data?.ok, enabled: !!data?.enabled }; if (state.route === 'appearance') renderMain(); break;
      default: break;
    }
  } catch (err) { console.error('[event]', ev, err); }
}

/* ============================================================== dispatch */
function dispatchAction(action, el, ev) {
  const fn = ACTIONS[action];
  if (!fn) { console.warn('[action] missing handler:', action); return; }
  if (el.disabled || el.getAttribute('aria-disabled') === 'true') return;
  Promise.resolve().then(() => fn(ctx, el, ev)).catch((err) => {
    console.error('[action]', action, err);
    if (!err?.__toasted) toast('error', err?.message || String(err));
  });
}

let dragDepth = 0;
function bindGlobalListeners() {
  document.addEventListener('click', (ev) => {
    const target = ev.target.closest?.('[data-action]');
    if (!target) return;
    if (target.disabled || target.getAttribute('aria-disabled') === 'true') { if (target.dataset.action) ev.preventDefault(); return; }
    ev.preventDefault();
    dispatchAction(target.dataset.action, target, ev);
  });
  document.addEventListener('input', (ev) => {
    const el = ev.target.closest?.('[data-input]');
    if (!el) return;
    const fn = INPUT_HANDLERS[el.dataset.input];
    if (fn) { try { fn(ctx, el, ev); } catch (err) { console.error('[input]', el.dataset.input, err); } }
  });
  document.addEventListener('change', (ev) => {
    const el = ev.target.closest?.('[data-change]');
    if (!el) return;
    const fn = CHANGE_HANDLERS[el.dataset.change];
    if (fn) { try { Promise.resolve(fn(ctx, el, ev)).catch((err) => { console.error('[change]', el.dataset.change, err); if (!err?.__toasted) toast('error', err?.message || String(err)); }); } catch (err) { console.error('[change]', el.dataset.change, err); } }
  });
  document.addEventListener('keydown', (ev) => {
    if ((ev.ctrlKey || ev.metaKey) && (ev.key === 'k' || ev.key === 'K' || ev.key === 'p' || ev.key === 'P') && !ev.shiftKey && !ev.altKey) {
      if (state.ready) { ev.preventDefault(); if (state.layer?.name !== 'command') openLayer('command', { query: '' }); }
      return;
    }
    if (ev.key === 'Escape' && state.layer) { ev.preventDefault(); closeLayer(); }
    if (ev.key === 'Enter' && ev.target?.matches?.('[role="button"][data-action]')) {
      ev.preventDefault();
      ev.target.click();
      return;
    }
    if (ev.key === 'Enter' && state.layer?.name === 'command') {
      ev.preventDefault();
      const first = document.querySelector('#layer-root .pick-row');
      if (first) dispatchAction(first.dataset.action, first, ev);
    }
  });
  // window dragging / double-click maximise
  document.addEventListener('pointerdown', (ev) => {
    const zone = ev.target.closest?.('[data-window-drag]');
    if (zone && ev.button === 0) { api.call('window.control', { action: 'drag' }).catch(() => {}); }
  });
  document.addEventListener('dblclick', (ev) => {
    if (ev.target.closest?.('[data-window-drag]')) api.call('window.control', { action: 'maximize' }).then((r) => { if (r && typeof r.maximized === 'boolean') { state.maximized = r.maximized; renderShell(); } }).catch(() => {});
  });
  // fallback images: hide broken remote icons (letter placeholder stays underneath)
  document.addEventListener('error', (ev) => {
    const img = ev.target;
    if (img && img.tagName === 'IMG' && img.classList?.contains('fallback-img')) img.classList.add('is-broken');
  }, true);
  // file drag & drop over a dropzone
  const hasFiles = (ev) => Array.from(ev.dataTransfer?.types || []).includes('Files');
  document.addEventListener('dragover', (ev) => {
    const zone = ev.target.closest?.('[data-dropzone]');
    if (!zone) return;
    if (!hasFiles(ev)) return;
    ev.preventDefault();
    if (ev.dataTransfer) ev.dataTransfer.dropEffect = 'copy';
    zone.classList.add('drag');
  });
  document.addEventListener('dragleave', (ev) => {
    const zone = ev.target.closest?.('[data-dropzone]');
    if (zone && !zone.contains(ev.relatedTarget)) zone.classList.remove('drag');
  });
  document.addEventListener('drop', (ev) => {
    const zone = ev.target.closest?.('[data-dropzone]');
    if (!zone) return;
    ev.preventDefault();
    zone.classList.remove('drag');
    const files = Array.from(ev.dataTransfer?.files || []);
    if (!files.length) return;
    const page = PAGES[state.route];
    if (page?.onFilesDropped) { try { Promise.resolve(page.onFilesDropped(ctx, files)).catch((err) => { console.error(err); toast('error', err?.message || String(err)); }); } catch (err) { console.error(err); } }
  });
  window.addEventListener('dragover', (ev) => { if (hasFiles(ev) && !ev.target.closest?.('[data-dropzone]')) ev.preventDefault(); });
  window.addEventListener('drop', (ev) => { if (!ev.target.closest?.('[data-dropzone]')) { if (hasFiles(ev)) ev.preventDefault(); } });
  window.addEventListener('beforeunload', () => { try { if (state.settings.musicEnabled) bgAudio.pause(); } catch { /* ignore */ } });
  try {
    const mq = window.matchMedia('(prefers-color-scheme: dark)');
    mq.addEventListener('change', () => { if (state.settings.theme === 'system') { applyAppearance(); } });
  } catch { /* ignore */ }
}

/* ================================================================ ctx API */
const ctx = {
  api, state, ui: (page, initial) => ui(page, initial), t,
  esc: U.esc, icon: U.icon, uiHelpers: U,
  toast, confirm: confirmBox,
  openLayer, closeLayer, renderLayer, renderMain, renderShell,
  navigate: (route, params = {}) => navigate(route, params),
  rerender: () => { renderShell(); renderMain(); },
  applyAppearance, backgroundUrlFor, resolvedTheme,
  persistSettings, queueSettingsPatch, applySettingsResult,
  refreshBootstrap: () => refreshBootstrap({ keepLayer: true }),
  pickInstance,
  instanceById: (id) => (state.boot.instances || []).find((i) => i.id === id) || null,
  rememberResource: (res) => { if (res?.key) state.knownResources[res.key] = res; else if (res?.source && res?.projectId) state.knownResources[`${res.source}:${res.projectId}`] = res; },
  isFavorite: (key) => (state.boot.favorites || []).includes(key),
  setFavorites: (list) => { state.boot.favorites = Array.isArray(list) ? list : []; },
  selectTrack, stepTrack, playAudio, toggleAudio, syncAudioUI,
  reloadAudioUI: () => { initAudio(); },
  onGameExitFromPage: null,
  // shortcuts for page modules that need to reload after async events
  refreshInstancesSoon,
};

/* ===================================================== global shell actions */
registerActions({
  'nav': (ctx, el) => { ctx.navigate(el.dataset.route || 'home'); },
  'toast.dismiss': (ctx, el) => dismissToast(el.dataset.id),
  'layer.close': () => closeLayer(),
  'confirm.cancel': () => { finishConfirm(false); closeLayer(); },
  'confirm.ok': () => { finishConfirm(true); closeLayer(); },
  'window.min': () => api.call('window.control', { action: 'minimize' }).catch(() => {}),
  'window.max': () => api.call('window.control', { action: 'maximize' }).then((r) => { if (r && typeof r.maximized === 'boolean') { state.maximized = r.maximized; renderShell(); } }).catch((err) => toast('error', err?.message || String(err))),
  'window.close': () => api.call('window.control', { action: 'close' }).catch(() => {}),
  'tasks.open': () => openLayer('tasks', {}),
  'tasks.cancel': async (ctx, el) => {
    const id = el.dataset.id; el.disabled = true;
    try { await api.call('tasks.cancel', { id }); } catch (err) { el.disabled = false; throw err; }
  },
  'tasks.dismiss': (ctx, el) => { state.boot.tasks = state.boot.tasks.filter((x) => x.id !== el.dataset.id); updateTaskBadges(); refreshTasksPanelBody(); },
  'tasks.clearDone': () => { state.boot.tasks = state.boot.tasks.filter((x) => ['running', 'queued', 'paused'].includes(x.status)); updateTaskBadges(); refreshTasksPanelBody(); },
  'tasks.openPath': async (ctx, el) => { await api.call('app.openExternal', { target: el.dataset.path }); },
  'bgm.toggle': () => toggleAudio(),
  'bgm.next': () => stepTrack(1, true),
  'bgm.prev': () => stepTrack(-1, true),
  'bgm.pick': async (ctx, el) => {
    const id = el.dataset.id; if (!id) return;
    selectTrack(id, { autoplay: true });
    try { await api.call('settings.update', { patch: { musicTrack: id } }); } catch (err) { console.warn(err); }
    if (state.route === 'appearance') renderMain();
  },
  'app.reloadBootstrap': async () => { await refreshBootstrap({ keepLayer: false }); toast('success', t('toast.reloaded')); },
  'command.run': (ctx, el) => {
    const nav = el.dataset.nav, act = el.dataset.act;
    closeLayer();
    if (nav) { ctx.navigate(nav); return; }
    if (act) {
      const fn = ACTIONS[act];
      if (fn) Promise.resolve().then(() => fn(ctx, el, {})).catch((err) => { console.error(err); if (!err?.__toasted) toast('error', err?.message || String(err)); });
      else console.warn('[command] missing action', act);
    }
  },
  'open.url': async (ctx, el) => { if (el.dataset.url) await api.call('app.openExternal', { target: el.dataset.url }); },
});

INPUT_HANDLERS['bgm.volume'] = (ctx, el) => {
  const vol = clampN(Number(el.value) / 100, 0, 1);
  if (bgAudio) bgAudio.volume = vol;
  state.audio.volume = vol;
  el.style.setProperty('--val', `${Math.round(vol * 100)}%`);
  document.querySelectorAll('input[data-input="bgm.volume"]').forEach((inp) => { if (inp !== el) { inp.value = String(Math.round(vol * 100)); inp.style.setProperty('--val', `${Math.round(vol * 100)}%`); } });
  document.querySelectorAll('[data-bgm-vol-label]').forEach((x) => { x.textContent = `${Math.round(vol * 100)}%`; });
  state.settings.musicVolume = vol; if (state.boot.settings) state.boot.settings.musicVolume = vol;
  queueSettingsPatch({ musicVolume: vol }, { delay: 320 });
};

INPUT_HANDLERS['command.query'] = (ctx, el) => {
  if (state.layer?.name === 'command') { state.layer.data.query = el.value; renderLayer(); }
};

/* ================================================================ screens */
function detectAndSetInitialLang() { try { setLang(detectInitialLang()); } catch { setLang('zh-CN'); } }

function renderWaiting() {
  state.hasHost = false;
  appEl.innerHTML = `<div class="bg-scene" aria-hidden="true" style="background-image:url('assets/backgrounds/aurora.svg')"></div><div class="bg-shade" aria-hidden="true"></div><div class="bg-vignette" aria-hidden="true"></div>
  <div class="waiting-screen">
    <div class="waiting-card">
      <div class="waiting-orbit"><img src="./assets/icon.svg" alt="Hite Birth Craft"></div>
      <div class="eyebrow" style="font-size:11px;font-weight:700;letter-spacing:.18em;text-transform:uppercase;color:var(--accent);margin-bottom:10px">${U.esc(t('host.eyebrow'))}</div>
      <h1>${U.esc(t('host.title'))}</h1>
      <p>${U.esc(t('host.desc'))}</p>
      <div class="waiting-steps">
        <div class="waiting-step"><span class="n">1</span><span>${U.esc(t('host.step1'))}</span></div>
        <div class="waiting-step"><span class="n">2</span><span>${U.esc(t('host.step2'))}</span></div>
        <div class="waiting-step"><span class="n">3</span><span>${U.esc(t('host.step3'))}</span></div>
      </div>
      <div class="w-actions">
        <button class="btn primary" data-action="host.retry">${U.icon('refresh')}${U.esc(t('host.retry'))}</button>
        <button class="btn ghost" data-action="host.copyInfo">${U.icon('copy')}${U.esc(t('host.copyInfo'))}</button>
      </div>
      <div class="waiting-code">host: window.chrome.webview = ${U.esc(String(typeof window.chrome?.webview))} · origin: ${U.esc(location.origin)} · ${U.esc(t('host.expected'))}</div>
      <div class="waiting-brand">${U.icon('sparkles')} Hite Birth Craft Launcher</div>
    </div>
  </div>`;
}

function renderFatal(err) {
  const msg = err?.message || String(err);
  appEl.innerHTML = `<div class="bg-scene" aria-hidden="true" style="background-image:url('assets/backgrounds/aurora.svg')"></div><div class="bg-shade" aria-hidden="true"></div>
  <div class="waiting-screen"><div class="waiting-card">
    <div class="waiting-orbit"><img src="./assets/icon.svg" alt=""></div>
    <h1>${U.esc(t('host.bootErrorTitle'))}</h1>
    <p>${U.esc(t('host.bootErrorDesc'))}</p>
    <div class="error-box mt-16"><svg class="ico"><use href="#i-alert"></use></svg><div class="break">${U.esc(msg)}</div></div>
    <div class="w-actions mt-16"><button class="btn primary" data-action="host.retry">${U.icon('refresh')}${U.esc(t('host.retry'))}</button></div>
  </div></div>`;
}

registerActions({
  'host.retry': () => { if (api.hasHost) { boot(); } else { location.reload(); } },
  'host.copyInfo': async () => {
    const info = `Hite Birth Craft Launcher WebView\norigin: ${location.origin}\nuserAgent: ${navigator.userAgent}\nwindow.chrome.webview: ${typeof window.chrome?.webview}\nhost: ${state.hasHost}`;
    try { await navigator.clipboard?.writeText(info); toast('success', t('host.copied')); } catch { toast('warning', t('host.copyFailed')); }
  },
});

/* ================================================================== boot */
async function boot() {
  if (booting) return;
  booting = true;
  try {
    if (!api.hasHost) { renderWaiting(); return; }
    state.hasHost = true;
    let raw;
    try { raw = await api.call('app.bootstrap', {}); }
    catch (err) { console.error('[bootstrap]', err); renderFatal(err); return; }
    ingestBootstrap(raw);
    state.ready = true;
    booting = false;
    buildShellDom();
    renderShell();
    renderMain();
    await navigate('home', {}, { initial: true });
    initAudio();
    if (!state.audio.playing && state.settings.musicEnabled) syncAudioUI();
  } catch (err) {
    console.error('[boot]', err);
    renderFatal(err);
  } finally {
    booting = false;
  }
}

function buildShellDom() {
  appEl.innerHTML = `
    <div class="bg-scene" aria-hidden="true"></div>
    <div class="bg-shade" aria-hidden="true"></div>
    <div class="bg-vignette" aria-hidden="true"></div>
    <div class="aurora-blob b1" aria-hidden="true"></div>
    <div class="aurora-blob b2" aria-hidden="true"></div>
    <div class="shell">
      <header class="titlebar" id="titlebar"></header>
      <aside class="sidebar" id="sidebar"></aside>
      <main class="main-scroll" id="main-scroll" tabindex="-1"></main>
    </div>`;
  mainScroller = document.getElementById('main-scroll');
  applyAppearance();
}

function init() {
  detectAndSetInitialLang();
  for (const mod of pageModules) registerPage(mod);
  bindAudio();
  bindGlobalListeners();
  for (const mod of pageModules) { if (typeof mod.init === 'function') { try { mod.init(ctx); } catch (err) { console.error('[init]', err); } } }
  ['task.updated', 'instances.changed', 'game.started', 'game.log', 'game.exit', 'auth.status', 'auth.complete', 'versions.updated', 'java.installed', 'toast', 'smtc.button', 'smtc.state']
    .forEach((ev) => api.on(ev, (data) => handleEvent(ev, data)));
  setInterval(() => { if (state.ready && state.settings.smtcEnabled !== false) pushSmtc(true); }, 4000);
  boot();
}

init();

// Expose a small debugging surface (also used by the static smoke tests).
window.__HBC__ = { ctx, state, api, ACTIONS, LAYERS, INPUT_HANDLERS, CHANGE_HANDLERS };
