// Mods & modpacks — per-instance mod manager with bulk actions, reorder,
// relations view, update checks, chunked drag-drop upload and pack export.
import { api } from '../api.js';
import { state, ui } from '../store.js';
import { t } from '../i18n.js';
import * as U from '../ui.js';

const CHUNK = 256 * 1024;
const DEFAULTS = {
  instanceId: '', loading: false, loaded: false, error: '', data: null,
  selected: [], order: [], orderDirty: false, view: 'list', listStyle: 'cards', search: '',
  relations: null, relLoading: false, relError: '',
  updates: null, updatesChecked: false, updatesChecking: false, updatesError: '', updatesInfo: '',
  uploading: [], uploadBusy: false, lastImport: null,
};

function getM() {
  const m = ui('mods');
  for (const k of Object.keys(DEFAULTS)) {
    if (m[k] === undefined) m[k] = Array.isArray(DEFAULTS[k]) ? [] : (DEFAULTS[k] && typeof DEFAULTS[k] === 'object' ? null : DEFAULTS[k]);
  }
  return m;
}

function resetForInstance(m, id) {
  if (m.instanceId === id) return;
  m.instanceId = id; m.loaded = false; m.data = null; m.error = ''; m.selected = []; m.order = []; m.orderDirty = false;
  m.relations = null; m.relError = ''; m.updates = null; m.updatesChecked = false; m.updatesError = ''; m.updatesInfo = '';
  m.uploading = []; m.lastImport = null; m.search = '';
}

let ctxRef = null;
let modsReq = 0;
let relReq = 0;

async function loadMods(ctx, { quiet = false } = {}) {
  const m = getM(); const id = m.instanceId; if (!id) return;
  const my = ++modsReq;
  if (!quiet) { m.loading = true; m.error = ''; if (state.route === 'mods') ctx.rerender(); }
  try {
    const res = await api.call('mods.list', { instanceId: id });
    if (my !== modsReq || getM().instanceId !== id) return;
    const list = Array.isArray(res?.mods) ? res.mods : [];
    m.data = { mods: list, counts: res?.counts || {}, modsDir: res?.modsDir || '' };
    m.loaded = true; m.loading = false; m.error = '';
    if (!m.orderDirty) m.order = list.map((x) => x.filename);
    m.selected = m.selected.filter((f) => list.some((x) => x.filename === f));
    const inst = ctx.instanceById(id);
    if (inst) { inst.modCount = list.length; inst.enabledModCount = list.filter((x) => x.enabled).length; }
    if (state.route === 'mods') ctx.rerender();
    if (m.view === 'relations') loadRelations(ctx, { quiet: true });
  } catch (err) {
    if (my !== modsReq) return;
    m.loading = false; m.loaded = false; m.error = err?.message || String(err);
    if (state.route === 'mods') ctx.rerender();
  }
}

async function loadRelations(ctx, { quiet = false } = {}) {
  const m = getM(); const id = m.instanceId; if (!id) return;
  const my = ++relReq;
  m.relLoading = true; m.relError = '';
  if (!quiet && state.route === 'mods') ctx.rerender();
  try {
    const res = await api.call('mods.relations', { instanceId: id });
    if (my !== relReq || getM().instanceId !== id) return;
    m.relations = { nodes: res?.nodes || [], edges: res?.edges || [], issues: res?.issues || [], summary: res?.summary || {} };
    m.relLoading = false;
    if (state.route === 'mods' && getM().view === 'relations') ctx.rerender();
  } catch (err) {
    if (my !== relReq) return;
    m.relLoading = false; m.relError = err?.message || String(err);
    if (state.route === 'mods' && getM().view === 'relations') ctx.rerender();
  }
}

/** Mods in current display order (after local reordering, before apply). */
function orderedMods(m) {
  if (!m.data) return [];
  const list = m.data.mods;
  if (!m.orderDirty || !m.order.length) return list.slice();
  const byName = new Map(list.map((x) => [x.filename, x]));
  const out = [];
  for (const f of m.order) { const x = byName.get(f); if (x) { out.push(x); byName.delete(f); } }
  for (const x of byName.values()) out.push(x);
  return out;
}

function filteredMods(ctx) {
  const m = getM();
  const q = m.search.trim().toLowerCase();
  return orderedMods(m).filter((x) => {
    if (!q) return true;
    const hay = `${x.name || ''} ${x.filename || ''} ${x.version || ''} ${(x.authors || []).join(' ')} ${x.primaryId || ''} ${(x.mods || []).map((mm) => mm.name).join(' ')}`.toLowerCase();
    return hay.includes(q);
  });
}

/* ------------------------------------------------------- upload helpers */
function uploadPhaseLabel(entry) {
  return t(`upload.${entry.phase || 'preparing'}`);
}

function updateUploadDom(entry) {
  const pct = document.querySelector(`[data-upload-pct="${entry.id}"]`); if (pct) pct.textContent = entry.phase === 'error' ? '' : `${entry.pct || 0}%`;
  const bar = document.querySelector(`[data-upload-bar="${entry.id}"]`); if (bar) bar.style.width = `${entry.phase === 'error' ? 100 : entry.pct || 0}%`;
  const st = document.querySelector(`[data-upload-state="${entry.id}"]`); if (st) st.textContent = uploadPhaseLabel(entry);
}

function readAsBase64(blob) {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => { const s = String(reader.result || ''); const i = s.indexOf(','); resolve(i >= 0 ? s.slice(i + 1) : s); };
    reader.onerror = () => reject(reader.error || new Error('FileReader failed'));
    reader.readAsDataURL(blob);
  });
}

function extOf(name) { const s = String(name || '').toLowerCase(); return s.includes('.') ? s.slice(s.lastIndexOf('.') + 1) : ''; }

async function handleFiles(ctx, files) {
  const m = getM();
  const list = Array.from(files || []).filter(Boolean);
  if (!list.length) return;
  const valid = []; const invalid = [];
  for (const f of list) { const ext = extOf(f.name); if (ext === 'jar' || ext === 'zip' || ext === 'mrpack') valid.push({ file: f, ext }); else invalid.push(f.name); }
  if (invalid.length) ctx.toast('warning', t('toast.uploadUnsupported', { names: invalid.join(', ') }));
  const jars = valid.filter((x) => x.ext === 'jar');
  if (jars.length && !m.instanceId) { ctx.toast('warning', t('toast.uploadNeedInstance')); }
  const queue = valid.filter((x) => x.ext !== 'jar' || m.instanceId);
  if (!queue.length) return;
  if (m.uploadBusy) { ctx.toast('warning', t('toast.uploadBusy')); return; }
  m.uploadBusy = true;
  if (state.route === 'mods') ctx.rerender();
  for (const { file, ext } of queue) {
    const target = ext === 'jar' ? 'mods' : 'modpack';
    const entry = { id: U.uid('up'), name: file.name, size: file.size, sent: 0, pct: 0, phase: 'preparing', target, error: '' };
    m.uploading.push(entry);
    if (state.route === 'mods') ctx.rerender();
    let uploadId = '';
    try {
      const begin = await api.call('uploads.begin', { name: file.name, size: file.size });
      uploadId = begin?.uploadId || '';
      if (!uploadId) throw new Error(t('upload.noId'));
      entry.phase = 'uploading'; entry.pct = 0; updateUploadDom(entry);
      let offset = 0;
      while (offset < file.size) {
        const blob = file.slice(offset, Math.min(file.size, offset + CHUNK));
        const data = await readAsBase64(blob);
        await api.call('uploads.chunk', { uploadId, data });
        offset += blob.size; entry.sent = offset; entry.pct = Math.min(99, Math.round((offset / Math.max(1, file.size)) * 100));
        updateUploadDom(entry);
      }
      entry.phase = 'finishing'; updateUploadDom(entry);
      const params = { uploadId, target };
      if (target === 'mods') params.instanceId = m.instanceId;
      const res = await api.call('uploads.finish', params);
      entry.phase = 'done'; entry.pct = 100;
      if (target === 'mods') {
        if (Array.isArray(res?.mods)) {
          m.data = { mods: res.mods, counts: res.counts || {}, modsDir: m.data?.modsDir || '' };
          m.order = res.mods.map((x) => x.filename); m.orderDirty = false; m.loaded = true;
          const inst = ctx.instanceById(m.instanceId); if (inst) { inst.modCount = res.mods.length; inst.enabledModCount = res.mods.filter((x) => x.enabled).length; }
        }
        ctx.toast('success', t('toast.uploadMods', { n: res?.added ?? 1, name: file.name }));
        if (m.view === 'relations') loadRelations(ctx, { quiet: true });
        ctx.renderShell();
      } else {
        m.lastImport = { taskId: res?.taskId || '', name: file.name, format: res?.format || ext, tempName: res?.tempName || '' };
        ctx.toast('success', t('toast.packImporting') + (res?.format ? ` · ${res.format}` : ''));
        const taskId = res?.taskId || '';
        if (taskId && !(state.boot.tasks || []).some((x) => x.id === taskId)) state.boot.tasks.unshift({ id: taskId, type: 'modpack', title: `${file.name} · ${res?.format || ext}`, status: 'queued', progress: 0, indeterminate: true });
        ctx.renderShell(); ctx.updateTaskBadges?.();
        ctx.openLayer('tasks', {});
      }
      if (state.route === 'mods') ctx.rerender();
    } catch (err) {
      entry.phase = 'error'; entry.error = err?.message || String(err);
      if (uploadId) api.call('uploads.cancel', { uploadId }).catch(() => {});
      ctx.toast('error', `${file.name}: ${entry.error}`);
      if (state.route === 'mods') ctx.rerender();
    }
    updateUploadDom(entry);
  }
  m.uploadBusy = false;
  if (state.route === 'mods') ctx.rerender();
}

/* ============================================================ fragments */
function dropzoneHtml() {
  return `<div class="dropzone" data-dropzone>
    <span class="dz-ico">${U.icon('upload')}</span>
    <div class="grow" style="min-width:180px"><div class="dz-title">${U.esc(t('mods.dropTitle'))}</div><div class="dz-sub">${U.esc(t('mods.dropSub'))}</div></div>
    <div class="dz-actions">
      <button class="btn soft" data-action="mods.pickFiles" data-focus="mods-pick">${U.icon('file')}${U.esc(t('mods.chooseFiles'))}</button>
      <button class="btn" data-action="nav" data-route="resources">${U.icon('grid')}${U.esc(t('mods.browseMods'))}</button>
    </div>
  </div>`;
}

function uploadBannerHtml(ctx) {
  const m = getM(); if (!m.uploading.length) return '';
  return `<div class="upload-banner">${m.uploading.map((e) => `<div class="upload-line">
      ${e.phase === 'done' ? `<span class="badge green">${U.icon('check')}</span>` : e.phase === 'error' ? `<span class="badge red">${U.icon('x')}</span>` : '<span class="spinner"></span>'}
      <span class="ul-name ellipsis" style="max-width:34%">${U.esc(e.name)}</span>
      <span class="badge ${e.target === 'modpack' ? 'gold' : 'sky'}">${U.esc(t(e.target === 'modpack' ? 'upload.toModpack' : 'upload.toMods'))}</span>
      <span class="ul-progress"><span class="progress thin ${e.phase === 'error' ? 'red' : ''}"><i data-upload-bar="${U.esc(e.id)}" style="width:${e.phase === 'error' ? 100 : e.pct}%"></i></span></span>
      <span class="tiny faint num" data-upload-pct="${U.esc(e.id)}" style="min-width:34px;text-align:right">${e.phase === 'error' ? '' : e.pct + '%'}</span>
      <span class="tiny ${e.phase === 'error' ? 'hint err break' : 'faint'}" data-upload-state="${U.esc(e.id)}" style="${e.phase === 'error' ? 'max-width:40%;' : ''}">${e.phase === 'error' ? U.esc(e.error || uploadPhaseLabel(e)) : U.esc(uploadPhaseLabel(e))}</span>
      ${(e.phase === 'done' || e.phase === 'error') ? `<button class="icon-btn sm" data-action="mods.uploadDismiss" data-id="${U.esc(e.id)}" aria-label="${U.esc(t('common.close'))}">${U.icon('x')}</button>` : ''}
    </div>`).join('')}</div>`;
}

function updatesHtml(ctx, m) {
  if (m.updatesError) return `<div class="mb-12">${U.errorState(m.updatesError, 'mods.checkUpdates')}</div>`;
  let html = '';
  if (m.updatesInfo) html += `<div class="card mods-banner"><span class="badge ${m.updates && m.updates.length ? 'gold' : 'green'}">${U.icon(m.updates && m.updates.length ? 'zap' : 'check-circle')}</span><div class="grow small">${U.esc(m.updatesInfo)}</div>${m.updates ? `<button class="btn sm ghost" data-action="mods.dismissUpdates">${U.esc(t('common.close'))}</button>` : ''}</div>`;
  if (m.updates && m.updates.length) {
    const applicable = m.updates.filter((u) => !u.locked);
    html += `<div class="card updates-panel">
      <div class="up-head"><div class="card-title">${U.icon('zap')}${U.esc(t('mods.updatesFound', { n: m.updates.length }))}${m.lockedSkipped ? `<span class="badge amber">${U.esc(t('mods.lockedSkipped', { n: m.lockedSkipped }))}</span>` : ''}</div>
        <div class="row gap-6"><button class="btn sm ghost" data-action="mods.dismissUpdates">${U.esc(t('common.close'))}</button><button class="btn sm primary" data-action="mods.applyUpdates" ${applicable.length ? '' : 'disabled title="' + U.esc(t('mods.allLocked')) + '"'}>${U.icon('download')}${U.esc(t('mods.applyUpdates', { n: applicable.length }))}</button></div></div>
      ${m.updates.map((u) => `<div class="update-row">
        <span class="grow ellipsis"><span class="ur-name">${U.esc(u.name || u.filename)}</span>${u.locked ? ` <span class="badge amber">${U.icon('lock')}${U.esc(t('mods.lockedSkip'))}</span>` : ''}</span>
        <span class="ur-ver">${U.esc(u.currentVersion || '?')} → ${U.esc(u.newVersion || '?')}</span>
      </div>`).join('')}
    </div>`;
  }
  return html;
}

function relationsHtml(ctx, m) {
  if (m.relLoading && !m.relations) return `<div class="sk-grid">${Array.from({ length: 4 }).map(() => `<div class="sk-card"><div class="skeleton sk-line" style="width:50%;height:16px"></div><div class="skeleton sk-line" style="width:92%"></div><div class="skeleton sk-line" style="width:74%"></div></div>`).join('')}</div>`;
  if (m.relError) return U.errorState(m.relError, 'mods.retryRelations');
  const rel = m.relations; if (!rel) return '';
  const nodeMap = new Map((rel.nodes || []).map((n) => [n.id, n]));
  const label = (id) => nodeMap.get(id)?.label || id || '?';
  const sum = rel.summary || {};
  const stat = (ic, cls, val, labelText) => `<div class="rel-stat card ${cls}"><span class="rs-ico">${U.icon(ic)}</span><div><div class="rs-val">${val ?? 0}</div><div class="rs-label">${U.esc(labelText)}</div></div></div>`;
  const summary = `<div class="rel-summary stagger">
    ${stat('puzzle', 'info', sum.mods ?? (rel.nodes || []).filter((n) => n.kind === 'mod').length, t('rel.stat.mods'))}
    ${stat('box', 'good', sum.satisfied ?? 0, t('rel.stat.satisfied'))}
    ${stat('inbox', 'warn', sum.embedded ?? 0, t('rel.stat.embedded'))}
    ${stat('alert', 'bad', sum.missing ?? 0, t('rel.stat.missing'))}
    ${stat('x-circle', 'bad', sum.conflicts ?? 0, t('rel.stat.conflicts'))}
  </div>`;
  const issueClass = { error: 'error', warning: 'warning', info: 'info' };
  const issueIcon = { error: 'x-circle', warning: 'alert', info: 'info' };
  const issues = (rel.issues || []).length ? rel.issues.map((it) => `<div class="issue-card ${issueClass[it.severity] || 'info'}">
      <span class="is-ico">${U.icon(issueIcon[it.severity] || 'info')}</span>
      <div class="grow"><div class="is-title">${U.esc(it.title || it.code)} <span class="is-code">${U.esc(it.code || '')}</span>${it.modId ? `<span class="badge">${U.esc(it.modId)}</span>` : ''}</div>
        <div class="is-detail">${U.esc(it.detail || '')}</div>
        ${U.safeArr(it.relatedIds).length ? `<div class="is-chips">${it.relatedIds.map((id) => `<span class="chip">${U.esc(label(id))}</span>`).join('')}</div>` : ''}</div>
    </div>`).join('') : `<div class="info-box accent">${U.icon('check-circle')}<div>${U.esc(t('rel.noIssues'))}</div></div>`;
  const edgeGroups = [
    ['required', t('rel.type.required')], ['optional', t('rel.type.optional')], ['incompatible', t('rel.type.incompatible')], ['embedded', t('rel.type.embedded')],
  ];
  const edges = rel.edges || [];
  const edgesHtml = edgeGroups.map(([type, typeLabel]) => {
    const list = edges.filter((e) => e.type === type);
    if (!list.length) return '';
    return `<div class="mb-12"><div class="rel-group-title">${U.icon(type === 'embedded' ? 'box' : type === 'incompatible' ? 'x-circle' : 'link')}${U.esc(typeLabel)} <span class="badge">${list.length}</span></div>
      ${list.map((e) => `<div class="rel-edge edge-${U.esc(e.status || type)} ${e.type === 'required' && e.status === 'missing' ? 'edge-missing' : ''}" title="${U.esc(e.range || '')}">
        <span class="re-node">${U.esc(label(e.from))}</span>
        <span class="re-arrow">${U.icon(e.type === 'incompatible' ? 'x' : 'arrow-right')}${U.esc(e.range || typeLabel)}</span>
        <span class="re-node">${U.esc(label(e.to))}</span>
        <span class="badge ${e.status === 'satisfied' ? 'green' : e.status === 'missing' || e.status === 'conflict' ? 'red' : e.status === 'disabled' ? 'amber' : 'gold'}">${U.esc(t('rel.status.' + (e.status || 'satisfied')))}</span>
      </div>`).join('')}</div>`;
  }).join('');
  return `${summary}
    <div class="rel-cols">
      <div class="card pad"><div class="card-title mb-12">${U.icon('activity')}${U.esc(t('rel.issuesTitle'))} <span class="badge ${(rel.issues || []).length ? 'amber' : 'green'}">${(rel.issues || []).length}</span></div>${issues}</div>
      <div class="card pad"><div class="card-title mb-12">${U.icon('link')}${U.esc(t('rel.edgesTitle'))} <span class="badge">${edges.length}</span></div>${edgesHtml || `<div class="rel-empty-group">${U.esc(t('rel.noEdges'))}</div>`}</div>
    </div>`;
}

function modBadges(mod) {
  const out = [];
  if (mod.error) out.push(`<span class="badge red">${U.icon('alert')}${U.esc(t('mods.parseError'))}</span>`);
  if (mod.locked) out.push(`<span class="badge amber">${U.icon('lock')}${U.esc(t('mods.locked'))}</span>`);
  if ((mod.nested || []).length) out.push(`<span class="badge gold">${U.icon('box')}${U.esc(t('mods.nestedCount', { n: mod.nested.length }))}</span>`);
  const deps = mod.dependencies || [];
  if (deps.length) out.push(`<span class="badge sky">${U.icon('link')}${U.esc(t('mods.depsCount', { n: deps.length }))}</span>`);
  if (mod.source?.source) out.push(`<span class="badge">${U.esc(U.sourceLabel(mod.source.source))}</span>`);
  if (!mod.enabled) out.push(`<span class="badge amber">${U.esc(t('mods.disabled'))}</span>`);
  return out.join('');
}

function modActionsHtml(mod, index, total, m) {
  const fn = U.esc(mod.filename); const locked = !!mod.locked;
  return `<div class="mod-head-actions">
    <button class="icon-btn sm ${locked ? 'active' : ''}" data-action="mods.toggleLock" data-filename="${fn}" title="${U.esc(locked ? t('mods.unlock') : t('mods.lock'))}" aria-pressed="${locked}">${U.icon(locked ? 'lock' : 'unlock')}</button>
    <label class="switch sm" title="${U.esc(mod.enabled ? t('mods.disable') : t('mods.enable'))}"><input type="checkbox" data-change="mods.toggleEnabled" data-filename="${fn}" ${mod.enabled ? 'checked' : ''} aria-label="${U.esc(t('mods.enable'))}"></label>
  </div>`;
}

function modMoveHtml(mod, index, total) {
  return `<div class="mod-arrow-group">
    <button class="icon-btn sm" data-action="mods.move" data-dir="-1" data-filename="${U.esc(mod.filename)}" ${index <= 0 ? 'disabled' : ''} title="${U.esc(t('mods.moveUp'))}" aria-label="${U.esc(t('mods.moveUp'))}">${U.icon('chevron-up')}</button>
    <button class="icon-btn sm" data-action="mods.move" data-dir="1" data-filename="${U.esc(mod.filename)}" ${index >= total - 1 ? 'disabled' : ''} title="${U.esc(t('mods.moveDown'))}" aria-label="${U.esc(t('mods.moveDown'))}">${U.icon('chevron-down')}</button>
  </div>`;
}

function modsListHtml(ctx, m, list, totalCount) {
  if (!m.data) return '';
  const all = orderedMods(m);
  if (!all.length) return U.emptyState({ iconName: 'puzzle', title: t('mods.emptyTitle'), text: t('mods.emptyText'), actions: `<button class="btn primary" data-action="mods.pickFiles">${U.icon('upload')}${U.esc(t('mods.chooseFiles'))}</button><button class="btn" data-action="mods.pickFiles" data-kind="archive">${U.icon('box')}${U.esc(t('mods.importPackFile'))}</button>` });
  const visible = list; const selectedSet = new Set(m.selected);
  const allVisibleSelected = visible.length > 0 && visible.every((x) => selectedSet.has(x.filename));
  const bulkBtn = (op, ic, label, cls = '') => `<button class="btn sm ${cls}" data-action="mods.bulk" data-op="${op}" ${m.selected.length ? '' : 'disabled title="' + U.esc(t('mods.selectFirst')) + '"'}>${U.icon(ic)}${U.esc(label)}</button>`;
  const bulk = `<div class="bulk-bar card">
      <label class="check"><input type="checkbox" data-change="mods.selectAll" ${allVisibleSelected ? 'checked' : ''} ${visible.length ? '' : 'disabled'}><span>${U.esc(t('mods.selectAll'))}</span></label>
      <span class="bb-selected">${U.esc(t('mods.selectedCount', { n: m.selected.length }))}</span>
      ${bulkBtn('enable', 'check-circle', t('mods.enable'))}
      ${bulkBtn('disable', 'x-circle', t('mods.disable'))}
      ${bulkBtn('lock', 'lock', t('mods.lock'))}
      ${bulkBtn('unlock', 'unlock', t('mods.unlock'))}
      ${bulkBtn('delete', 'trash', t('mods.delete'), 'danger')}
      <span class="bb-spacer"></span>
      ${m.orderDirty ? `<span class="order-note">${U.icon('info')}${U.esc(t('mods.orderDirty'))}</span><button class="btn sm ghost" data-action="mods.resetOrder">${U.esc(t('common.reset'))}</button>` : ''}
      <button class="btn sm ${m.orderDirty ? 'primary' : ''}" data-action="mods.applyOrder" ${m.orderDirty ? '' : 'disabled title="' + U.esc(t('mods.noOrderChange')) + '"'}>${U.icon('save')}${U.esc(t('mods.applyOrder'))}</button>
    </div>`;
  if (!visible.length) {
    return `${bulk}${U.emptyState({ iconName: 'search', title: t('mods.noMatchTitle'), text: t('mods.noMatchText', { q: m.search }), compact: true, actions: `<button class="btn" data-action="mods.clearSearch">${U.icon('x')}${U.esc(t('mods.clearSearch'))}</button>` })}`;
  }
  const canDrag = !m.search.trim();
  let listHtml;
  if (m.listStyle === 'table') {
    listHtml = `<div class="card mod-table">
      <div class="mod-row mod-table-head"><span></span><span></span><span>${U.esc(t('mods.col.mod'))}</span><span>${U.esc(t('mods.col.version'))}</span><span>${U.esc(t('mods.col.status'))}</span><span></span></div>
      ${visible.map((mod) => { const idx = all.indexOf(mod); return `<div class="mod-row ${selectedSet.has(mod.filename) ? 'selected' : ''} ${!mod.enabled ? 'disabled-mod' : ''}" data-mod-card data-filename="${U.esc(mod.filename)}" draggable="${canDrag}">
        <button class="mod-drag" ${canDrag ? '' : 'disabled'} title="${U.esc(t('mods.dragHint'))}" tabindex="-1">${U.icon('grip')}</button>
        <label class="check mod-check"><input type="checkbox" data-change="mods.select" data-filename="${U.esc(mod.filename)}" ${selectedSet.has(mod.filename) ? 'checked' : ''} aria-label="${U.esc(mod.name || mod.filename)}"></label>
        <span class="mr-mod">${U.modIcon(mod)}<span class="grow" style="min-width:0"><span class="mod-name ellipsis" style="display:block">${U.esc(mod.name || mod.filename)}</span><span class="mod-by ellipsis" style="display:block">${U.esc((mod.authors || []).join(', ') || t('mods.unknownAuthor'))}</span></span></span>
        <span class="mr-ver">${U.esc(mod.version || '—')}</span>
        <span class="mod-tags">${modBadges(mod)}</span>
        <span class="mr-actions">${modActionsHtml(mod, idx, all.length, m)}${modMoveHtml(mod, idx, all.length)}</span>
      </div>`; }).join('')}
    </div>`;
  } else {
    listHtml = `<div class="mod-grid stagger">${visible.map((mod) => {
      const idx = all.indexOf(mod); const sel = selectedSet.has(mod.filename);
      const authors = (mod.authors || []).join(', ') || t('mods.unknownAuthor');
      const deps = mod.dependencies || [];
      const depReq = deps.filter((d) => d.mandatory || d.type === 'required').length;
      const depOther = deps.length - depReq;
      return `<article class="card mod-card ${sel ? 'selected' : ''} ${!mod.enabled ? 'disabled-mod' : ''}" data-mod-card data-filename="${U.esc(mod.filename)}" draggable="${canDrag}">
        <div class="mod-head">
          <button class="mod-drag" ${canDrag ? '' : 'disabled'} title="${U.esc(t('mods.dragHint'))}" tabindex="-1" aria-label="${U.esc(t('mods.dragHint'))}">${U.icon('grip')}</button>
          <label class="check mod-check"><input type="checkbox" data-change="mods.select" data-filename="${U.esc(mod.filename)}" ${sel ? 'checked' : ''} aria-label="${U.esc(mod.name || mod.filename)}"></label>
          ${U.modIcon(mod)}
          <div class="mod-head-main"><div class="mod-name">${U.esc(mod.name || mod.filename)}${mod.version ? `<span class="badge">${U.esc(mod.version)}</span>` : ''}</div><div class="mod-by ellipsis">${U.esc(authors)}</div></div>
          ${modActionsHtml(mod, idx, all.length, m)}
        </div>
        ${mod.description ? `<div class="mod-desc clamp-2">${U.esc(mod.description)}</div>` : ''}
        <div class="mod-tags">${modBadges(mod)}</div>
        ${deps.length ? `<div class="tiny faint">${U.esc(t('mods.depsLine', { req: depReq, opt: depOther }))}${(mod.nested || []).length ? ` · ${U.esc(t('mods.embeddedLine', { names: mod.nested.slice(0, 2).map((n) => n.name || n.id).join(', ') }))}` : ''}</div>` : ''}
        <div class="mod-foot"><div class="mf-names"><div class="mod-file ellipsis" title="${U.esc(mod.filename)}">${U.esc(mod.filename)}</div>${mod.error ? `<span class="mod-errors">${U.icon('alert')}${U.esc(mod.error)}</span>` : ''}</div>${modMoveHtml(mod, idx, all.length)}</div>
      </article>`;
    }).join('')}</div>`;
  }
  const note = canDrag ? `<div class="meta-line mt-12">${U.icon('grip')} ${U.esc(t('mods.orderHint'))}</div>` : `<div class="meta-line mt-12">${U.icon('info')} ${U.esc(t('mods.orderHintFiltered'))}</div>`;
  return `${bulk}${listHtml}${note}`;
}

/* ============================================================== export layer */
const EXPORT_LAYER = {
  render(ctx, data) {
    const formats = [
      ['mrpack', 'MR', t('export.mrpack'), t('export.mrpackDesc')],
      ['mmc', 'MMC', t('export.mmc'), t('export.mmcDesc')],
      ['hbcpack', 'HBC', t('export.hbcpack'), t('export.hbcpackDesc')],
    ];
    const res = data.result;
    return `<div class="modal wide" role="dialog" aria-modal="true" aria-label="${U.esc(t('export.title'))}">
      <div class="layer-head"><div class="layer-titles"><h2>${U.icon('save')} ${U.esc(t('export.title'))}</h2><div class="layer-sub">${U.esc(t('export.sub'))}</div></div><button class="icon-btn layer-x" data-action="layer.close">${U.icon('x')}</button></div>
      <div class="layer-body">
        ${res && !res.cancelled ? `<div class="success-box mb-16">${U.icon('check-circle')}<div class="grow"><div class="strong">${U.esc(t('export.success'))}</div><div class="path-box mt-8" style="background:rgba(0,0,0,.16)"><span class="grow">${U.esc(res.path || '')}</span><button class="icon-btn sm" data-action="export.copyPath" data-path="${U.esc(res.path || '')}" title="${U.esc(t('common.copy'))}">${U.icon('copy')}</button></div>
          <div class="tiny faint mt-8">${U.esc(t('export.summary', { files: res.fileCount ?? '—', size: U.fmtBytes(res.bytes ?? 0) }))}</div>
          <div class="row gap-8 mt-12"><button class="btn sm" data-action="export.openFolder">${U.icon('folder')}${U.esc(t('export.openFolder'))}</button><button class="btn sm primary" data-action="export.done">${U.esc(t('common.done'))}</button></div></div></div>` : ''}
        ${data.cancelled ? `<div class="info-box mb-12">${U.icon('info')}<div>${U.esc(t('export.cancelled'))}</div></div>` : ''}
        <div class="export-formats">
          ${formats.map(([id, abbr, name, desc]) => `<button type="button" class="export-fmt ${data.format === id ? 'active' : ''}" data-action="export.pick" data-format="${id}"><span class="ef-ico">${abbr}</span><span class="ef-name">${U.esc(name)}</span><span class="ef-desc">${U.esc(desc)}</span></button>`).join('')}
        </div>
        <div class="info-box accent">${U.icon('info')}<div><div class="strong">${U.esc(t('export.supportedTitle'))}</div><div class="mt-4">${U.esc(t('export.supportedText'))}</div></div></div>
        <div class="hint mt-12">${U.esc(t('export.note'))}</div>
      </div>
      <div class="layer-foot">
        <div class="foot-left">${U.icon('folder')}<span>${U.esc(t('export.pathHint'))}</span></div>
        <button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button>
        <button class="btn primary ${data.busy ? 'loading' : ''}" data-action="export.run" ${data.busy ? 'disabled' : ''} data-focus="export-run">${data.busy ? '<span class="spinner"></span>' : U.icon('save')}${U.esc(data.busy ? t('export.exporting') : t('export.run'))}</button>
      </div>
    </div>`;
  },
};

/* ============================================================== page */
const PAGE = {
  title: 'nav.mods', icon: 'puzzle',

  init(ctx) { ctxRef = ctx; },

  async load(ctx, { force = false } = {}) {
    ctxRef = ctx;
    const m = getM();
    const id = ctx.pickInstance(m);
    resetForInstance(m, id);
    if (!id) { m.loaded = true; return; }
    if (!force && m.loaded && m.data) return;
    await loadMods(ctx);
  },

  async onFilesDropped(ctx, files) {
    ctxRef = ctx; getM(); await handleFiles(ctx, files);
  },

  onTaskFinished(ctx, task) {
    if (state.route !== 'mods') return;
    const m = getM(); if (!m.instanceId) return;
    const sameInstance = !task.instanceId || task.instanceId === m.instanceId;
    if (!sameInstance) return;
    const ty = String(task.type || '').toLowerCase();
    if (ty.includes('export') || ty.includes('launch')) return;
    setTimeout(() => { if (state.route === 'mods' && getM().instanceId === m.instanceId) loadMods(ctx, { quiet: true }); }, 500);
  },

  render(ctx) {
    ctxRef = ctx;
    const m = getM();
    const instances = state.boot.instances || [];
    const head = U.pageHead(t('mods.eyebrow'), t('mods.title'), t('mods.sub'), `
      <button class="btn" data-action="mods.checkUpdates" ${instances.length ? '' : 'disabled title="' + U.esc(t('mods.needInstance')) + '"'}>${m.updatesChecking ? '<span class="spinner"></span>' : U.icon('refresh')}${U.esc(t('mods.checkUpdates'))}</button>
      <button class="btn" data-action="mods.exportOpen" ${instances.length ? '' : 'disabled title="' + U.esc(t('mods.needInstance')) + '"'}>${U.icon('save')}${U.esc(t('mods.export'))}</button>`);

    if (!instances.length) {
      return `${head}${U.emptyState({ iconName: 'puzzle', title: t('mods.noInstanceTitle'), text: t('mods.noInstanceText'), actions: `<button class="btn primary lg" data-action="instance.newWizard">${U.icon('plus')}${U.esc(t('mods.createInstance'))}</button>` })}
        <div class="mt-16">${dropzoneHtml()}</div>
        <div class="hint mt-8 center">${U.esc(t('mods.noInstanceDropHint'))}</div>`;
    }

    const id = ctx.pickInstance(m); resetForInstance(m, id);
    if (m.loading && !m.data) {
      return `${head}<div class="card mods-toolbar"><span class="spinner"></span><span class="small muted">${U.esc(t('common.loading'))}</span></div>${U.skeletonCards(6, 170)}`;
    }
    const inst = ctx.instanceById(id);
    const counts = m.data?.counts || {};
    const modsTotal = m.data?.mods?.length ?? counts.total ?? 0;

    const toolbar = `<div class="card mods-toolbar">
      <span class="badge accent">${U.icon('box')}</span>
      <select class="select" data-change="mods.instance" aria-label="${U.esc(t('mods.chooseInstance'))}">${instances.map((x) => `<option value="${U.esc(x.id)}" ${x.id === id ? 'selected' : ''}>${U.esc(x.icon || '📦')} ${U.esc(x.name)} · ${U.esc(x.versionId)} · ${U.esc(U.loaderText(x.loader))}</option>`).join('')}</select>
      ${U.segmented([{ value: 'list', label: t('mods.view.list'), icon: 'grid' }, { value: 'relations', label: t('mods.view.relations'), icon: 'activity' }], m.view, 'mods.view', { small: true })}
      ${m.view === 'list' ? U.segmented([{ value: 'cards', label: '', icon: 'grid', title: t('mods.style.cards') }, { value: 'table', label: '', icon: 'list', title: t('mods.style.table') }], m.listStyle, 'mods.listStyle', { small: true, extra: '' }) : ''}
      <div class="searchbox" style="max-width:240px;min-width:150px">${U.icon('search')}<input class="input" type="search" autocomplete="off" spellcheck="false" data-focus="mods-search" data-input="mods.search" placeholder="${U.esc(t('mods.searchPlaceholder'))}" value="${U.esc(m.search)}">${m.search ? `<button class="icon-btn sm clear" data-action="mods.clearSearch" aria-label="${U.esc(t('common.clear'))}">${U.icon('x')}</button>` : ''}</div>
      <span class="grow"></span>
      <span class="badge green">${U.esc(t('mods.countEnabled', { n: counts.enabled ?? (m.data?.mods || []).filter((x) => x.enabled).length }))}</span>
      <span class="badge">${U.esc(t('mods.countDisabled', { n: counts.disabled ?? (m.data?.mods || []).filter((x) => !x.enabled).length }))}</span>
      <span class="badge amber">${U.icon('lock')}${counts.locked ?? (m.data?.mods || []).filter((x) => x.locked).length}</span>
      <button class="icon-btn sm" data-action="mods.refresh" title="${U.esc(t('common.refresh'))}">${U.icon('refresh')}</button>
    </div>`;

    let body;
    if (m.error && !m.data) body = U.errorState(m.error, 'mods.retry');
    else if (m.view === 'relations') body = relationsHtml(ctx, m);
    else body = modsListHtml(ctx, m, filteredMods(ctx), modsTotal);

    return `${head}${toolbar}${dropzoneHtml()}${uploadBannerHtml(ctx)}${m.error && m.data ? `<div class="mb-12">${U.errorState(m.error, 'mods.retry')}</div>` : ''}${updatesHtml(ctx, m)}${body}
      <div class="meta-line mt-16">${U.icon('folder')} ${U.esc(t('mods.dirLine', { dir: m.data?.modsDir || '—' }))} ${inst?.loader?.type === 'vanilla' ? `· <span class="hint warn">${U.esc(t('mods.vanillaWarning'))}</span>` : ''}</div>`;
  },

  actions: {
    'mods.refresh': async (ctx) => { const m = getM(); m.orderDirty = false; await loadMods(ctx); if (m.view === 'relations') await loadRelations(ctx); ctx.toast('success', t('toast.refreshed')); },
    'mods.retry': async (ctx) => { await loadMods(ctx); },
    'mods.retryRelations': async (ctx) => { await loadRelations(ctx); },
    'mods.instance': async (ctx, el) => {
      const m = getM(); const id = el.value || ''; resetForInstance(m, id); state.ui.mods.instanceId = id;
      if (id) { m.loaded = false; await loadMods(ctx); } else ctx.rerender();
    },
    'mods.view': (ctx, el) => {
      const m = getM(); const v = el.dataset.value || 'list'; if (m.view === v) return; m.view = v; ctx.renderMain();
      if (v === 'relations' && (!m.relations || m.relError)) loadRelations(ctx);
    },
    'mods.listStyle': (ctx, el) => { const m = getM(); m.listStyle = el.dataset.value === 'table' ? 'table' : 'cards'; ctx.renderMain(); },
    'mods.clearSearch': (ctx) => { const m = getM(); m.search = ''; state.focusAfter = '[data-focus="mods-search"]'; ctx.renderMain(); },
    'mods.pickFiles': (ctx) => {
      const inp = document.getElementById('ghost-file-input'); if (!inp) return;
      inp.value = ''; inp.accept = '.jar,.zip,.mrpack'; inp.multiple = true;
      inp.onchange = () => { const files = Array.from(inp.files || []); inp.value = ''; if (files.length) handleFiles(ctx, files).catch((err) => { ctx.toast('error', err?.message || String(err)); }); };
      inp.click();
    },
    'mods.uploadDismiss': (ctx, el) => { const m = getM(); m.uploading = m.uploading.filter((x) => x.id !== el.dataset.id); ctx.renderMain(); },
    'mods.select': () => { /* handled via change */ },
    'mods.selectAll': () => { /* handled via change */ },
    'mods.bulk': async (ctx, el) => {
      const m = getM(); const op = el.dataset.op || ''; const files = m.selected.slice();
      if (!files.length || !m.instanceId) { ctx.toast('warning', t('mods.selectFirst')); return; }
      if (op === 'delete') {
        const ok = await ctx.confirm({ title: t('mods.deleteTitle'), message: t('mods.deleteMsg', { n: files.length }), confirmLabel: t('mods.delete'), danger: true, icon: 'trash' });
        if (!ok) return;
      }
      el.disabled = true;
      try {
        const res = await api.call('mods.bulk', { instanceId: m.instanceId, action: op, filenames: files });
        if (Array.isArray(res?.mods)) { m.data = { mods: res.mods, counts: res.counts || m.data?.counts || {}, modsDir: m.data?.modsDir || '' }; m.order = res.mods.map((x) => x.filename); m.orderDirty = false; }
        m.selected = []; m.loaded = true;
        const inst = ctx.instanceById(m.instanceId); if (inst && res?.mods) { inst.modCount = res.mods.length; inst.enabledModCount = res.mods.filter((x) => x.enabled).length; }
        ctx.toast('success', t('toast.bulkDone', { n: files.length }));
        if (m.view === 'relations') loadRelations(ctx, { quiet: true });
        ctx.renderShell(); ctx.renderMain();
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
    },
    'mods.toggleLock': async (ctx, el) => {
      const m = getM(); const fn = el.dataset.filename; const mod = m.data?.mods.find((x) => x.filename === fn); if (!mod) return;
      try { const res = await api.call('mods.bulk', { instanceId: m.instanceId, action: mod.locked ? 'unlock' : 'lock', filenames: [fn] }); if (Array.isArray(res?.mods)) { m.data = { ...m.data, mods: res.mods, counts: res.counts || m.data.counts }; } ctx.renderMain(); if (m.view === 'relations') loadRelations(ctx, { quiet: true }); }
      catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'mods.move': (ctx, el) => {
      const m = getM(); if (!m.data) return; const fn = el.dataset.filename; const dir = Number(el.dataset.dir) || 0;
      const base = (m.order && m.order.length ? m.order : m.data.mods.map((x) => x.filename)).slice();
      for (const x of m.data.mods) if (!base.includes(x.filename)) base.push(x.filename);
      const i = base.indexOf(fn), j = i + dir; if (i < 0 || j < 0 || j >= base.length) return;
      [base[i], base[j]] = [base[j], base[i]];
      m.order = base; m.orderDirty = base.some((f, idx) => f !== m.data.mods[idx]?.filename);
      ctx.renderMain();
    },
    'mods.resetOrder': (ctx) => { const m = getM(); m.order = (m.data?.mods || []).map((x) => x.filename); m.orderDirty = false; ctx.renderMain(); },
    'mods.applyOrder': async (ctx, el) => {
      const m = getM(); if (!m.data || !m.orderDirty) return;
      const base = (m.order && m.order.length ? m.order : m.data.mods.map((x) => x.filename)).slice();
      for (const x of m.data.mods) if (!base.includes(x.filename)) base.push(x.filename);
      el.disabled = true;
      try {
        const res = await api.call('mods.reorder', { instanceId: m.instanceId, filenames: base, apply: true });
        if (Array.isArray(res?.mods)) { m.data = { ...m.data, mods: res.mods }; m.order = res.mods.map((x) => x.filename); }
        m.orderDirty = false;
        ctx.toast('success', res?.applied === false ? t('toast.reorderQueued') : t('toast.orderApplied'));
        if (m.view === 'relations') loadRelations(ctx, { quiet: true });
        ctx.renderMain();
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
    },
    'mods.checkUpdates': async (ctx, el) => {
      const m = getM(); if (!m.instanceId || m.updatesChecking) return;
      m.updatesChecking = true; m.updatesError = ''; m.updatesInfo = ''; el.disabled = true; ctx.renderMain();
      try {
        const res = await api.call('mods.checkUpdates', { instanceId: m.instanceId });
        m.updates = Array.isArray(res?.updates) ? res.updates : [];
        m.lockedSkipped = res?.lockedSkipped || 0;
        const errs = U.safeArr(res?.errors);
        m.updatesInfo = m.updates.length ? '' : t('mods.upToDate', { n: res?.checked ?? 0 });
        if (errs.length) m.updatesError = errs.slice(0, 3).join(' · ');
        if (m.updates.length) ctx.toast('info', t('mods.updatesFound', { n: m.updates.length }));
        else if (!errs.length) ctx.toast('success', t('mods.upToDate', { n: res?.checked ?? 0 }));
      } catch (err) { m.updatesError = err?.message || String(err); m.updates = null; }
      m.updatesChecking = false; if (state.route === 'mods') ctx.renderMain();
    },
    'mods.dismissUpdates': (ctx) => { const m = getM(); m.updates = null; m.updatesInfo = ''; m.updatesError = ''; m.lockedSkipped = 0; ctx.renderMain(); },
    'mods.applyUpdates': async (ctx, el) => {
      const m = getM(); const applicable = (m.updates || []).filter((u) => !u.locked);
      if (!applicable.length) { ctx.toast('warning', t('mods.allLocked')); return; }
      el.disabled = true;
      try {
        const res = await api.call('mods.applyUpdates', { instanceId: m.instanceId, filenames: applicable.map((u) => u.filename) });
        ctx.toast('info', t('toast.updatesQueued', { n: res?.count ?? applicable.length }) + (res?.skippedLocked ? ` · ${t('mods.lockedSkipped', { n: res.skippedLocked })}` : ''));
        ctx.openLayer('tasks', {});
        m.updates = null; m.updatesInfo = '';
        ctx.renderMain();
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
    },
    'mods.exportOpen': (ctx) => { const m = getM(); if (!m.instanceId) return; ctx.openLayer('modpack-export', { instanceId: m.instanceId, format: 'mrpack', busy: false, cancelled: false, result: null }); },
    'export.pick': (ctx, el) => { const d = state.layer?.data; if (!d || d.busy) return; d.format = el.dataset.format || 'mrpack'; d.result = null; d.cancelled = false; ctx.renderLayer(); },
    'export.run': async (ctx, el) => {
      const d = state.layer?.data; if (!d || d.busy) return;
      d.busy = true; d.cancelled = false; d.result = null; ctx.renderLayer();
      try {
        const res = await api.call('modpack.export', { instanceId: d.instanceId, format: d.format });
        d.busy = false;
        if (res?.cancelled || !res?.path) { d.cancelled = true; } else { d.result = res; ctx.toast('success', t('toast.exported', { path: res.path })); }
      } catch (err) { d.busy = false; ctx.toast('error', err?.message || String(err)); }
      ctx.renderLayer();
    },
    'export.copyPath': async (ctx, el) => { try { await api.call('system.clipboardWrite', { text: el.dataset.path || '' }); ctx.toast('success', t('toast.copied')); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'export.openFolder': async (ctx) => { try { await api.call('app.openFolder', { kind: 'exports' }); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'export.done': (ctx) => { ctx.closeLayer(); },
  },

  inputs: {
    'mods.search': (ctx, el) => { const m = getM(); m.search = el.value; ctx.renderMain(); },
  },

  changes: {
    'mods.instance': async (ctx, el) => {
      const m = getM(); const id = el.value || ''; resetForInstance(m, id); m.instanceId = id;
      if (id) { m.loaded = false; await loadMods(ctx); } else ctx.rerender();
    },
    'mods.select': (ctx, el) => {
      const m = getM(); const fn = el.dataset.filename || ''; if (!fn) return;
      if (el.checked) { if (!m.selected.includes(fn)) m.selected.push(fn); } else m.selected = m.selected.filter((x) => x !== fn);
      ctx.renderMain();
    },
    'mods.selectAll': (ctx, el) => {
      const m = getM(); const visible = filteredMods(ctx);
      if (el.checked) { const set = new Set([...m.selected, ...visible.map((x) => x.filename)]); m.selected = Array.from(set); }
      else { const remove = new Set(visible.map((x) => x.filename)); m.selected = m.selected.filter((x) => !remove.has(x)); }
      ctx.renderMain();
    },
    'mods.toggleEnabled': async (ctx, el) => {
      const m = getM(); const fn = el.dataset.filename; const want = !!el.checked;
      try {
        const res = await api.call('mods.bulk', { instanceId: m.instanceId, action: want ? 'enable' : 'disable', filenames: [fn] });
        if (Array.isArray(res?.mods)) { m.data = { ...m.data, mods: res.mods, counts: res.counts || m.data.counts }; }
        if (state.route === 'mods') ctx.renderMain();
        if (m.view === 'relations') loadRelations(ctx, { quiet: true });
      } catch (err) { ctx.toast('error', err?.message || String(err)); if (state.route === 'mods') ctx.renderMain(); }
    },
  },

  layers: { 'modpack-export': EXPORT_LAYER },
};

/* ------------------------------------------------- drag reorder listeners */
let dragFilename = '';
document.addEventListener('dragstart', (ev) => {
  if (state.route !== 'mods') return;
  const card = ev.target.closest?.('[data-mod-card][draggable="true"]');
  if (!card || Array.from(ev.dataTransfer?.types || []).includes('Files')) return;
  dragFilename = card.dataset.filename || '';
  if (!dragFilename) return;
  try { ev.dataTransfer.effectAllowed = 'move'; ev.dataTransfer.setData('text/plain', dragFilename); } catch { /* ignore */ }
  card.classList.add('dragging');
});
document.addEventListener('dragover', (ev) => {
  if (!dragFilename || state.route !== 'mods') return;
  if (Array.from(ev.dataTransfer?.types || []).includes('Files')) return;
  const card = ev.target.closest?.('[data-mod-card]');
  if (!card) return;
  const fn = card.dataset.filename; if (!fn || fn === dragFilename) return;
  ev.preventDefault();
  if (ev.dataTransfer) ev.dataTransfer.dropEffect = 'move';
  document.querySelectorAll('.drag-over').forEach((el) => { if (el !== card) el.classList.remove('drag-over'); });
  card.classList.add('drag-over');
});
document.addEventListener('drop', (ev) => {
  if (!dragFilename || state.route !== 'mods') return;
  const card = ev.target.closest?.('[data-mod-card]'); if (!card) return;
  ev.preventDefault();
  const target = card.dataset.filename; const dragged = dragFilename; dragFilename = '';
  document.querySelectorAll('.dragging,.drag-over').forEach((el) => el.classList.remove('dragging', 'drag-over'));
  if (!target || target === dragged) return;
  const m = getM(); if (!m.data || !ctxRef) return;
  const base = (m.order && m.order.length ? m.order : m.data.mods.map((x) => x.filename)).slice();
  for (const x of m.data.mods) if (!base.includes(x.filename)) base.push(x.filename);
  const from = base.indexOf(dragged); if (from < 0) return;
  base.splice(from, 1);
  let to = base.indexOf(target); if (to < 0) to = base.length;
  base.splice(to, 0, dragged);
  m.order = base; m.orderDirty = base.some((f, i) => f !== (m.data.mods[i]?.filename));
  ctxRef.rerender();
});
document.addEventListener('dragend', () => {
  dragFilename = '';
  document.querySelectorAll('.dragging,.drag-over').forEach((el) => el.classList.remove('dragging', 'drag-over'));
});

PAGE._handleFiles = (ctx, files) => handleFiles(ctx, files);
export default PAGE;
