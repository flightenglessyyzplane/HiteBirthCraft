// Diagnostics & maintenance — health check, log analysis reports, repair,
// log viewer, report export and history.
import { api } from '../api.js';
import { state, ui } from '../store.js';
import { t } from '../i18n.js';
import * as U from '../ui.js';

const DEFAULTS = {
  instanceId: '', loading: false, loadedFor: '', diagReq: 0,
  health: null, analysis: null, history: null, logs: null,
  selected: [], repairBusy: false, exporting: false, exportPath: '', exportInfo: null,
};

function getD() {
  const d = ui('diagnostics');
  for (const k of Object.keys(DEFAULTS)) if (d[k] === undefined) d[k] = DEFAULTS[k];
  if (!d.selected) d.selected = [];
  return d;
}

function resetInstanceState(d) {
  d.health = { loading: false, data: null, error: '' };
  d.analysis = { loading: false, data: null, error: '' };
  d.history = { loading: false, data: null, error: '' };
  d.logs = { loading: false, files: [], current: '', content: '', error: '', autoScroll: true, loaded: false };
  d.selected = []; d.loadedFor = ''; d.exportPath = ''; d.exportInfo = null;
}

let ctxRef = null;
let logReq = 0;

async function refreshAll(ctx, { reset = false, quiet = false } = {}) {
  const d = getD(); const id = d.instanceId; if (!id) return;
  if (!d.health) resetInstanceState(d);
  const my = ++d.diagReq;
  if (reset) resetInstanceState(d);
  d.health.loading = true; d.analysis.loading = true; d.history.loading = true;
  if (!d.logs) d.logs = { loading: true, files: [], current: '', content: '', error: '', autoScroll: true, loaded: false };
  d.logs.loading = true; d.loading = true;
  if (state.route === 'diagnostics' && !quiet) ctx.rerender();
  const stale = () => my !== d.diagReq || getD().instanceId !== id || ctx.state.route !== 'diagnostics';
  const jobs = [
    (async () => {
      try { const res = await api.call('diagnostics.health', { instanceId: id }); if (my !== d.diagReq) return; d.health.data = res || null; d.health.error = ''; }
      catch (err) { if (my === d.diagReq) { d.health.error = err?.message || String(err); d.health.data = null; } }
      if (my === d.diagReq) d.health.loading = false;
    })(),
    (async () => {
      try { const res = await api.call('diagnostics.analyze', { instanceId: id }); if (my !== d.diagReq) return; d.analysis.data = res || null; d.analysis.error = ''; }
      catch (err) { if (my === d.diagReq) { d.analysis.error = err?.message || String(err); d.analysis.data = null; } }
      if (my === d.diagReq) d.analysis.loading = false;
    })(),
    (async () => {
      try { const res = await api.call('diagnostics.history', { instanceId: id }); if (my !== d.diagReq) return; d.history.data = res || null; d.history.error = ''; }
      catch (err) { if (my === d.diagReq) { d.history.error = err?.message || String(err); d.history.data = null; } }
      if (my === d.diagReq) d.history.loading = false;
    })(),
    (async () => {
      try {
        const params = { instanceId: id, lines: 600 };
        if (d.logs.current) params.file = d.logs.current;
        const res = await api.call('diagnostics.logs', params);
        if (my !== d.diagReq) return;
        d.logs.files = Array.isArray(res?.files) ? res.files : []; d.logs.current = res?.current || d.logs.current || ''; d.logs.content = res?.content || '';
        d.logs.error = ''; d.logs.loaded = true;
      } catch (err) { if (my === d.diagReq) d.logs.error = err?.message || String(err); }
      if (my === d.diagReq) d.logs.loading = false;
    })(),
  ];
  await Promise.allSettled(jobs);
  if (my !== d.diagReq) return;
  d.loading = false; d.loadedFor = id;
  // prune selection to currently repairable items
  const items = d.health.data?.items || [];
  const repairable = new Set(items.filter((it) => it.repairable).map((it) => it.id));
  d.selected = (d.selected || []).filter((x) => repairable.has(x));
  if (ctx.state.route === 'diagnostics') ctx.rerender();
  return !stale();
}

async function loadHealthOnly(ctx) {
  const d = getD(); const id = d.instanceId; if (!id) return;
  const my = d.diagReq;
  d.health.loading = true; if (state.route === 'diagnostics') ctx.rerender();
  try { const res = await api.call('diagnostics.health', { instanceId: id }); if (my !== d.diagReq) return; d.health.data = res || null; d.health.error = ''; }
  catch (err) { if (my === d.diagReq) { d.health.error = err?.message || String(err); } }
  if (my === d.diagReq) { d.health.loading = false; if (state.route === 'diagnostics') ctx.rerender(); }
}

async function loadAnalysisOnly(ctx) {
  const d = getD(); const id = d.instanceId; if (!id) return;
  const my = d.diagReq;
  d.analysis.loading = true; if (state.route === 'diagnostics') ctx.rerender();
  try {
    const res = await api.call('diagnostics.analyze', { instanceId: id }); if (my !== d.diagReq) return;
    d.analysis.data = res || null; d.analysis.error = '';
    try { const hist = await api.call('diagnostics.history', { instanceId: id }); if (my === d.diagReq) d.history.data = hist || null; } catch { /* keep old history */ }
  } catch (err) { if (my === d.diagReq) d.analysis.error = err?.message || String(err); }
  if (my === d.diagReq) { d.analysis.loading = false; if (state.route === 'diagnostics') ctx.rerender(); }
}

async function loadLogsOnly(ctx, file) {
  const d = getD(); const id = d.instanceId; if (!id) return;
  const my = ++logReq;
  d.logs.loading = true; d.logs.error = '';
  if (file !== undefined) d.logs.current = file;
  if (state.route === 'diagnostics') ctx.rerender();
  try {
    const params = { instanceId: id, lines: 600 }; if (d.logs.current) params.file = d.logs.current;
    const res = await api.call('diagnostics.logs', params);
    if (my !== logReq || getD().instanceId !== id) return;
    d.logs.files = Array.isArray(res?.files) ? res.files : d.logs.files; d.logs.current = res?.current || d.logs.current || ''; d.logs.content = res?.content || ''; d.logs.loaded = true;
  } catch (err) { if (my === logReq) d.logs.error = err?.message || String(err); }
  d.logs.loading = false;
  if (state.route === 'diagnostics') ctx.rerender();
}

function scoreMeta(score) {
  if (score >= 85) return { cls: '', label: t('diag.scoreGoodTitle'), note: t('diag.scoreGoodNote') };
  if (score >= 60) return { cls: 'warn', label: t('diag.scoreWarnTitle'), note: t('diag.scoreWarnNote') };
  return { cls: 'bad', label: t('diag.scoreBadTitle'), note: t('diag.scoreBadNote') };
}

function renderReport(it, idx, compact = false) {
  const sev = ['critical', 'error', 'warning', 'info'].includes(it.severity) ? it.severity : 'info';
  const ev = U.safeArr(it.evidence); const sol = U.safeArr(it.solutions); const mods = U.safeArr(it.relatedMods);
  return `<article class="card report-card ${sev}">
    <div class="report-head"><span class="rp-ico">${U.icon(U.severityIcon(sev))}</span>
      <div class="grow"><div class="report-title">${U.esc(it.title || t('diag.untitledReport'))}</div>
        <div class="report-meta"><span class="badge ${sev === 'critical' || sev === 'error' ? 'red' : sev === 'warning' ? 'amber' : 'sky'}">${U.esc(U.severityLabel(sev))}</span>${it.category ? `<span class="badge">${U.esc(it.category)}</span>` : ''}${it.createdAt ? `<span>${U.esc(U.fmtDateTime(it.createdAt, state.lang))}</span>` : ''}${it.sourceFile ? `<span class="ellipsis" style="max-width:220px" title="${U.esc(it.sourceFile)}">${U.esc(it.sourceFile)}</span>` : ''}${it.exitCode != null ? `<span class="badge">exit ${U.esc(String(it.exitCode))}</span>` : ''}</div></div>
    </div>
    ${it.summary ? `<div class="report-summary">${U.esc(it.summary)}</div>` : ''}
    ${ev.length ? `<div class="evidence-box"><div class="ev-label">${U.esc(t('diag.evidence'))}</div><pre class="evidence">${U.esc(ev.join('\n'))}</pre></div>` : ''}
    ${sol.length ? `<div class="evidence-box"><div class="ev-label">${U.esc(t('diag.solutions'))}</div><ol class="solution-list">${sol.map((s, i) => `<li><span class="sn">${i + 1}</span><span>${U.esc(s)}</span></li>`).join('')}</ol></div>` : ''}
    ${mods.length ? `<div class="report-mods"><span class="tiny faint">${U.icon('puzzle')} ${U.esc(t('diag.relatedMods'))}</span>${mods.map((m) => `<span class="chip">${U.esc(m)}</span>`).join('')}</div>` : ''}
  </article>`;
}

function healthHtml(ctx, d) {
  const h = d.health || { loading: false, data: null, error: '' };
  if (h.loading && !h.data) return `<div class="row gap-12 muted" style="padding:22px 4px"><span class="spinner lg"></span><div>${U.esc(t('diag.healthLoading'))}</div></div>`;
  if (h.error && !h.data) return U.errorState(h.error, 'diag.retryHealth');
  const data = h.data; if (!data) return U.emptyState({ iconName: 'shield', title: t('diag.noHealthTitle'), text: t('diag.noHealthText'), compact: true, actions: `<button class="btn primary" data-action="diag.health">${U.icon('shield')}${U.esc(t('diag.runHealth'))}</button>` });
  const score = U.clamp(Math.round(Number(data.score) || 0), 0, 100);
  const meta = scoreMeta(score);
  const items = U.safeArr(data.items);
  const counts = { ok: items.filter((x) => x.status === 'ok').length, warn: items.filter((x) => x.status === 'warn').length, bad: items.filter((x) => x.status !== 'ok' && x.status !== 'warn').length };
  const repairable = items.filter((x) => x.repairable);
  const selSet = new Set(d.selected || []);
  const itemIcons = { ok: 'check', warn: 'alert', missing: 'inbox', error: 'x-circle' };
  const itemRows = items.map((it) => {
    const st = ['ok', 'warn', 'missing', 'error'].includes(it.status) ? it.status : 'ok';
    const rep = !!it.repairable;
    return `<div class="health-item ${st}">
      <span class="hi-ico">${U.icon(itemIcons[st] || 'info')}</span>
      <div class="grow"><div class="hi-label">${U.esc(it.label || it.id)}${rep ? `<span class="badge accent">${U.esc(t('diag.repairable'))}</span>` : ''}</div><div class="hi-detail">${U.esc(it.detail || '')}</div></div>
      <div class="hi-right">${rep ? `<label class="check" title="${U.esc(t('diag.selectForRepair'))}"><input type="checkbox" data-change="diag.selectItem" data-id="${U.esc(it.id)}" ${selSet.has(it.id) ? 'checked' : ''} aria-label="${U.esc(it.label || it.id)}"></label>` : ''}</div>
    </div>`;
  }).join('');
  const java = data.java;
  const javaLine = java ? `<div class="java-line">${U.icon('cpu')}<div class="grow"><b>Java ${U.esc(String(java.major ?? '?'))}</b> · ${U.esc(t('diag.javaRequired', { required: java.required ?? '?' }))} ${java.compatible ? `<span class="badge green">${U.esc(t('diag.javaOk'))}</span>` : `<span class="badge red">${U.esc(t('diag.javaBadge'))}</span>`}<div class="mt-4 break">${U.esc(java.note || java.path || '')}</div><div class="tiny faint mono break">${U.esc(java.path || '')}</div></div></div>`
    : `<div class="java-line warn-box" style="margin-top:12px">${U.icon('cpu')}<div>${U.esc(t('diag.noJava'))}</div></div>`;
  return `
    <div class="health-head">
      <div class="score-ring ${meta.cls}" style="--score:${score}"><div class="sr-num">${score}<small>/100</small></div><div class="sr-cap">${U.esc(t('diag.score'))}</div></div>
      <div class="grow"><div class="health-title">${U.esc(meta.label)}</div><div class="health-note">${U.esc(meta.note)}</div>
        <div class="row wrap gap-6 mt-8"><span class="badge green">${U.icon('check')}${counts.ok}</span><span class="badge amber">${U.icon('alert')}${counts.warn}</span><span class="badge red">${U.icon('x')}${counts.bad}</span>${repairable.length ? `<span class="badge accent">${U.esc(t('diag.repairableCount', { n: repairable.length }))}</span>` : ''}</div></div>
    </div>
    ${h.loading ? `<div class="row gap-6 tiny faint mb-8"><span class="spinner"></span>${U.esc(t('common.loading'))}</div>` : ''}
    <div class="health-items">${itemRows || `<div class="rel-empty-group">${U.esc(t('diag.noHealthItems'))}</div>`}</div>
    ${javaLine}
    <div class="row between gap-8 mt-16 wrap">
      <span class="hint">${U.esc(repairable.length ? t('diag.repairHint') : t('diag.nothingToRepair'))}</span>
      <button class="btn primary" data-action="diag.repair" ${(repairable.length && !d.repairBusy) ? '' : 'disabled title="' + U.esc(t('diag.nothingToRepair')) + '"'}>${d.repairBusy ? '<span class="spinner"></span>' : U.icon('wrench')}${U.esc((d.selected || []).length ? t('diag.repairSelected', { n: d.selected.length }) : t('diag.repairAll'))}</button>
    </div>`;
}

function reportsHtml(ctx, d) {
  const a = d.analysis || { loading: false, data: null, error: '' };
  if (a.loading && !a.data) return `<div class="sk-grid" style="grid-template-columns:1fr">${Array.from({ length: 2 }).map(() => `<div class="sk-card"><div class="skeleton sk-line" style="width:46%;height:17px"></div><div class="skeleton sk-line" style="width:95%"></div><div class="skeleton sk-line" style="width:78%"></div><div class="skeleton" style="height:54px;border-radius:11px;margin-top:12px"></div></div>`).join('')}</div>`;
  if (a.error && !a.data) return U.errorState(a.error, 'diag.analyze');
  const reports = U.safeArr(a.data?.reports);
  if (!reports.length) return `<div class="info-box accent" style="padding:22px">${U.icon('shield', 'lg')}<div><div class="strong">${U.esc(t('diag.cleanTitle'))}</div><div class="mt-4">${U.esc(t('diag.cleanText', { files: a.data?.scannedFiles ?? 0 }))}</div></div></div>`;
  return `<div class="mb-12 meta-line">${U.icon('file')}<span>${U.esc(t('diag.scanned', { files: a.data?.scannedFiles ?? 0 }))}</span>${a.data?.generatedAt ? `<span>·</span><span>${U.esc(U.fmtDateTime(a.data.generatedAt, state.lang))}</span>` : ''}${a.loading ? `<span class="spinner"></span>` : ''}</div>${reports.map((r, i) => renderReport(r, i)).join('')}`;
}

function historyHtml(ctx, d) {
  const h = d.history || { loading: false, data: null, error: '' };
  if (h.loading && !h.data) return `<div class="row gap-8 small muted"><span class="spinner"></span>${U.esc(t('common.loading'))}</div>`;
  if (h.error && !h.data) return U.errorState(h.error, 'diag.refreshAll');
  const reports = U.safeArr(h.data?.reports);
  if (!reports.length) return `<div class="tiny faint">${U.esc(t('diag.noHistory'))}</div>`;
  return reports.slice(0, 12).map((it) => {
    const sev = ['critical', 'error', 'warning', 'info'].includes(it.severity) ? it.severity : 'info';
    return `<details class="history-item"><summary><span class="badge ${sev === 'critical' || sev === 'error' ? 'red' : sev === 'warning' ? 'amber' : 'sky'}">${U.esc(U.severityLabel(sev))}</span><span class="h-title ellipsis">${U.esc(it.title || t('diag.untitledReport'))}</span><span class="h-date">${U.esc(it.createdAt ? U.fmtDate(it.createdAt, state.lang) : '')}</span></summary>
      <div class="history-body">${it.summary ? `<div>${U.esc(it.summary)}</div>` : ''}${U.safeArr(it.evidence).length ? `<pre class="evidence mt-8">${U.esc(it.evidence.join('\n'))}</pre>` : ''}${U.safeArr(it.solutions).length ? `<ol class="solution-list mt-8">${it.solutions.map((s, i) => `<li><span class="sn">${i + 1}</span><span>${U.esc(s)}</span></li>`).join('')}</ol>` : ''}${it.sourceFile ? `<div class="tiny faint mt-8 mono">${U.esc(it.sourceFile)}</div>` : ''}</div></details>`;
  }).join('');
}

function logsHtml(ctx, d) {
  const l = d.logs || { loading: false, files: [], current: '', content: '', error: '', autoScroll: true, loaded: false };
  const kindCls = (k) => k === 'crash' ? 'red' : k === 'latest' || k === 'game' ? 'green' : 'sky';
  const files = U.safeArr(l.files);
  let pre;
  if (l.error && !l.content) pre = `<div style="padding:14px">${U.errorState(l.error, 'diag.refreshLogs')}</div>`;
  else if (l.loading && !l.loaded) pre = `<div class="row gap-8 muted small" style="padding:20px"><span class="spinner"></span>${U.esc(t('diag.logsLoading'))}</div>`;
  else if (!l.content) pre = `<div style="padding:22px">${U.emptyState({ iconName: 'file', title: t('diag.logsEmptyTitle'), text: t('diag.logsEmptyText'), compact: true })}</div>`;
  else {
    const lines = l.content.split(/\r?\n/);
    pre = `<pre class="log-pre" id="diag-log-pre" tabindex="0">${lines.map((ln, i) => `<span class="ln">${i + 1}</span>${U.esc(ln)}`).join('\n')}</pre>`;
  }
  const lineCount = l.content ? l.content.split(/\r?\n/).length : 0;
  return `<div class="card log-card">
    <div class="log-head"><h3>${U.icon('terminal')}${U.esc(t('diag.logsTitle'))}${l.loading && l.loaded ? '<span class="spinner"></span>' : ''}</h3>
      <label class="check tiny"><input type="checkbox" data-change="diag.autoscroll" ${l.autoScroll ? 'checked' : ''}><span>${U.esc(t('diag.autoScroll'))}</span></label>
      <button class="btn sm" data-action="diag.refreshLogs" ${l.loading ? 'disabled' : ''}>${U.icon('refresh')}${U.esc(t('common.refresh'))}</button>
      <button class="btn sm" data-action="diag.copyLogs" ${l.content ? '' : 'disabled'}>${U.icon('copy')}${U.esc(t('common.copy'))}</button>
    </div>
    <div class="log-files">${files.map((f) => `<button class="log-file ${f.name === l.current ? 'active' : ''}" data-action="diag.pickLog" data-name="${U.esc(f.name)}" title="${U.esc(f.path || f.name)} · ${U.esc(U.fmtBytes(f.size || 0))}${f.mtime ? ' · ' + U.esc(U.fmtDate(f.mtime, state.lang)) : ''}"><i class="lf-kind" style="background:var(--${kindCls(f.kind) === 'sky' ? 'sky' : kindCls(f.kind)})"></i>${U.esc(f.name)}${f.size != null ? `<span class="tiny faint">${U.esc(U.fmtBytes(f.size))}</span>` : ''}</button>`).join('') || `<span class="tiny faint">${U.esc(l.loaded ? t('diag.noLogFiles') : t('common.loading'))}</span>`}</div>
    ${l.error && l.content ? `<div class="mt-8" style="padding:0 15px">${U.errorState(l.error, 'diag.refreshLogs')}</div>` : ''}
    ${pre}
    <div class="log-foot"><span>${files.length ? U.esc(t('diag.logFoot', { lines: lineCount, chars: l.content.length })) : ''}</span><span class="ellipsis" style="max-width:50%">${U.esc(l.current || '')}</span></div>
  </div>`;
}

function scrollLogs(ctx) {
  const d = getD(); const pre = document.getElementById('diag-log-pre'); if (pre && d.logs?.autoScroll) pre.scrollTop = pre.scrollHeight;
}

/* ================================================================ page */
const PAGE = {
  title: 'nav.diagnostics', icon: 'activity',

  onEnter(ctx) { ctxRef = ctx; },

  async load(ctx, { force = false } = {}) {
    ctxRef = ctx;
    const d = getD(); const id = ctx.pickInstance(d);
    if (d.instanceId !== id) { d.instanceId = id; resetInstanceState(d); }
    if (!id) return;
    if (d.loadedFor === id && d.health?.data !== null && !force) return;
    await refreshAll(ctx, { reset: true });
  },

  afterRender(ctx) { scrollLogs(ctx); },

  onTaskFinished(ctx, task) {
    if (state.route !== 'diagnostics') return;
    const d = getD(); if (!d.instanceId) return;
    const ty = String(task.type || '').toLowerCase();
    if (task.instanceId && task.instanceId !== d.instanceId) return;
    if (!task.instanceId && !['repair', 'diag', 'diagnostics'].some((x) => ty.includes(x))) return;
    setTimeout(() => { if (state.route === 'diagnostics' && getD().instanceId === d.instanceId) refreshAll(ctx, { quiet: false }); }, 650);
  },

  onEvent(ctx, ev, data) {
    if (ev === 'game.exit') {
      const d = state.ui.diagnostics; if (!d || d.instanceId !== data?.instanceId) return;
      d.loadedFor = '';
      if (state.route === 'diagnostics') setTimeout(() => { if (state.route === 'diagnostics') refreshAll(ctx, {}); }, 700);
    }
  },

  render(ctx) {
    ctxRef = ctx;
    const d = getD();
    const instances = state.boot.instances || [];
    const head = U.pageHead(t('diag.eyebrow'), t('diag.title'), t('diag.sub'), `
      <button class="btn" data-action="diag.refreshAll" ${instances.length ? '' : 'disabled'}>${U.icon('refresh')}${U.esc(t('common.refresh'))}</button>
      <button class="btn primary ${d.exporting ? 'loading' : ''}" data-action="diag.export" ${(instances.length && !d.exporting) ? '' : 'disabled'}>${d.exporting ? '<span class="spinner"></span>' : U.icon('download')}${U.esc(d.exporting ? t('diag.exporting') : t('diag.export'))}</button>`);

    if (!instances.length) {
      return `${head}${U.emptyState({ iconName: 'activity', title: t('diag.noInstanceTitle'), text: t('diag.noInstanceText'), actions: `<button class="btn primary lg" data-action="instance.newWizard">${U.icon('plus')}${U.esc(t('res.createInstance'))}</button>` })}`;
    }
    const id = ctx.pickInstance(d);
    if (d.instanceId !== id) { d.instanceId = id; resetInstanceState(d); d.loadedFor = ''; }
    const inst = ctx.instanceById(id);
    const needsLoad = d.loadedFor !== id && !d.loading;
    if (needsLoad) setTimeout(() => { if (state.route === 'diagnostics' && getD().diagReq === d.diagReq) refreshAll(ctx, { reset: true }); }, 0);

    const context = `<div class="card diag-topbar">
      <span class="rc-label" style="display:inline-flex;align-items:center;gap:6px;font-size:12px;font-weight:600">${U.icon('box')}${U.esc(t('diag.instance'))}</span>
      <select class="select" data-change="diag.instance" aria-label="${U.esc(t('diag.instance'))}">${instances.map((x) => `<option value="${U.esc(x.id)}" ${x.id === id ? 'selected' : ''}>${U.esc(x.icon || '📦')} ${U.esc(x.name)} · ${U.esc(x.versionId)} · ${U.esc(U.loaderText(x.loader))}</option>`).join('')}</select>
      <span class="grow"></span>
      <button class="btn sm" data-action="diag.health" ${d.health?.loading ? 'disabled' : ''}>${d.health?.loading ? '<span class="spinner"></span>' : U.icon('shield')}${U.esc(t('diag.runHealth'))}</button>
      <button class="btn sm" data-action="diag.analyze" ${d.analysis?.loading ? 'disabled' : ''}>${d.analysis?.loading ? '<span class="spinner"></span>' : U.icon('file')}${U.esc(t('diag.runAnalyze'))}</button>
    </div>`;

    if (d.loading && !d.health?.data && !d.analysis?.data) {
      return `${head}${context}<div class="diag-grid"><div class="sk-card"><div class="skeleton" style="width:108px;height:108px;border-radius:50%"></div><div class="skeleton sk-line mt-12" style="width:60%"></div><div class="skeleton sk-line" style="width:90%"></div></div><div class="sk-card"><div class="skeleton sk-line" style="width:44%;height:17px"></div><div class="skeleton sk-line" style="width:92%"></div><div class="skeleton" style="height:90px;border-radius:12px;margin-top:10px"></div></div></div>`;
    }

    const exportBanner = d.exportPath ? `<div class="success-box mb-12">${U.icon('check-circle')}<div class="grow"><div class="strong">${U.esc(t('diag.exportedTitle'))}</div><div class="path-box mt-8" style="background:rgba(0,0,0,.14)"><span class="grow">${U.esc(d.exportPath)}</span><button class="icon-btn sm" data-action="diag.copyExportPath" title="${U.esc(t('common.copy'))}">${U.icon('copy')}</button></div><div class="row gap-8 mt-8 wrap"><span class="tiny">${U.esc(t('diag.exportedInfo', { reports: d.exportInfo?.reportCount ?? 0, mods: d.exportInfo?.embeddedModCount ?? 0 }))}</span><button class="btn sm" data-action="diag.openExportFolder">${U.icon('folder')}${U.esc(t('export.openFolder'))}</button></div></div></div>` : '';

    return `${head}${context}${exportBanner}
      <div class="diag-grid">
        <div class="diag-col">
          <div class="card pad">
            <div class="row between gap-8 wrap mb-12"><div class="card-title">${U.icon('shield')}${U.esc(t('diag.healthTitle'))}</div><span class="badge ${d.health?.data ? (d.health.data.score >= 85 ? 'green' : d.health.data.score >= 60 ? 'amber' : 'red') : ''}">${U.esc(t('diag.checkedAt', { time: d.analysis?.data?.generatedAt ? U.fmtTime(d.analysis.data.generatedAt, state.lang) : '—' }))}</span></div>
            ${healthHtml(ctx, d)}
          </div>
        </div>
        <div class="diag-col">
          <div class="card pad">
            <div class="row between gap-8 wrap mb-12"><div class="card-title">${U.icon('file')}${U.esc(t('diag.reportsTitle'))}${d.analysis?.data ? `<span class="badge ${(d.analysis.data.reports || []).length ? 'amber' : 'green'}">${(d.analysis.data.reports || []).length}</span>` : ''}</div><button class="btn sm ghost" data-action="diag.analyze" ${d.analysis?.loading ? 'disabled' : ''}>${U.icon('refresh')}${U.esc(t('diag.reanalyze'))}</button></div>
            ${reportsHtml(ctx, d)}
          </div>
          <div class="card pad">
            <div class="row between gap-8 wrap mb-12"><div class="card-title">${U.icon('history')}${U.esc(t('diag.historyTitle'))}<span class="badge">${U.safeArr(d.history?.data?.reports).length}</span></div><span class="hint">${U.esc(t('diag.historyHint'))}</span></div>
            ${historyHtml(ctx, d)}
          </div>
        </div>
      </div>
      <div class="mt-16">${logsHtml(ctx, d)}</div>
      <div class="info-box mt-16">${U.icon('info')}<div>${U.esc(t('diag.footerNote', { name: inst?.name || '' }))}</div></div>`;
  },

  actions: {
    'diag.refreshAll': async (ctx) => { getD().loadedFor = ''; await refreshAll(ctx, { reset: false }); },
    'diag.retryHealth': async (ctx) => { await loadHealthOnly(ctx); },
    'diag.health': async (ctx) => { await loadHealthOnly(ctx); },
    'diag.analyze': async (ctx) => { await loadAnalysisOnly(ctx); },
    'diag.refreshLogs': async (ctx) => { await loadLogsOnly(ctx, undefined); },
    'diag.pickLog': async (ctx, el) => { const d = getD(); if (!d.logs || el.dataset.name === d.logs.current) return; await loadLogsOnly(ctx, el.dataset.name || ''); },
    'diag.copyLogs': async (ctx) => { const d = getD(); if (!d.logs?.content) return; try { await api.call('system.clipboardWrite', { text: d.logs.content }); ctx.toast('success', t('toast.logsCopied')); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'diag.repair': async (ctx, el) => {
      const d = getD(); const id = d.instanceId; if (!id || d.repairBusy) return;
      const repairable = (d.health?.data?.items || []).filter((x) => x.repairable);
      if (!repairable.length) { ctx.toast('info', t('diag.nothingToRepair')); return; }
      const itemIds = (d.selected || []).length ? d.selected.slice() : undefined;
      d.repairBusy = true; el.disabled = true; ctx.renderMain();
      try {
        const params = { instanceId: id }; if (itemIds) params.itemIds = itemIds;
        const res = await api.call('diagnostics.repair', params);
        ctx.toast('success', t('toast.repairStarted', { name: ctx.instanceById(id)?.name || '' }));
        if (res?.taskId) {
          if (!(state.boot.tasks || []).some((x) => x.id === res.taskId)) state.boot.tasks.unshift({ id: res.taskId, type: 'repair', title: t('diag.repairTaskTitle'), status: 'queued', progress: 0, indeterminate: true, instanceId: id });
          ctx.openLayer('tasks', {});
        }
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
      d.repairBusy = false; if (state.route === 'diagnostics') ctx.renderMain();
    },
    'diag.export': async (ctx, el) => {
      const d = getD(); const id = d.instanceId; if (!id || d.exporting) return;
      d.exporting = true; ctx.renderMain();
      try {
        const res = await api.call('diagnostics.exportReport', { instanceId: id });
        d.exporting = false;
        if (res?.cancelled || !res?.path) { ctx.toast('info', t('toast.exportCancelled')); }
        else { d.exportPath = res.path; d.exportInfo = res; ctx.toast('success', t('toast.reportExported', { path: res.path })); }
      } catch (err) { d.exporting = false; ctx.toast('error', err?.message || String(err)); }
      if (state.route === 'diagnostics') ctx.renderMain();
    },
    'diag.copyExportPath': async (ctx) => { const d = getD(); if (!d.exportPath) return; try { await api.call('system.clipboardWrite', { text: d.exportPath }); ctx.toast('success', t('toast.copied')); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'diag.openExportFolder': async (ctx) => { try { await api.call('app.openFolder', { kind: 'exports' }); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
  },

  changes: {
    'diag.instance': async (ctx, el) => {
      const d = getD(); d.instanceId = el.value || ''; d.diagReq++; resetInstanceState(d);
      if (state.route === 'diagnostics') ctx.renderMain();
      if (d.instanceId) await refreshAll(ctx, { reset: true });
    },
    'diag.selectItem': (ctx, el) => {
      const d = getD(); const id = el.dataset.id || ''; const sel = new Set(d.selected || []);
      if (el.checked) sel.add(id); else sel.delete(id);
      d.selected = Array.from(sel); ctx.renderMain();
    },
    'diag.autoscroll': (ctx, el) => { const d = getD(); if (d.logs) d.logs.autoScroll = !!el.checked; if (el.checked) scrollLogs(ctx); },
  },
};

export default PAGE;
