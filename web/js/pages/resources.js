// Resources — Modrinth / CurseForge browser with debounced search, filters,
// favourites, URL import, project details, install plan and installation.
import { api } from '../api.js';
import { state, ui } from '../store.js';
import { t } from '../i18n.js';
import * as U from '../ui.js';
import { ACTIONS } from '../actions.js';

const PAGE_SIZE = 20;
const DEFAULTS = {
  source: 'modrinth', projectType: 'mod', query: '', sort: 'relevance', favOnly: false,
  bindInstance: true, instanceId: '', gameVersion: '', loader: '', ctxAppliedKey: '',
  items: [], total: 0, loading: false, loaded: false, loadingMore: false, error: '',
  needsKey: false, notice: '', expanded: '', lastKey: '',
};
const TYPE_LOADERS = {
  mod: ['fabric', 'forge', 'neoforge', 'quilt'],
  modpack: ['fabric', 'forge', 'neoforge', 'quilt'],
  resourcepack: ['minecraft'],
  shader: ['iris', 'optifine'],
};
const QUERY_EXPANSIONS = [
  ['机械动力', 'create'], ['钠', 'sodium'], ['光影', 'shaders'], ['优化', 'optimization'], ['女仆', 'maid'],
  ['暮色森林', 'twilight forest'], ['拔刀剑', 'slashblade'], ['农夫乐事', 'farmers delight'], ['更多箱子', 'iron chests'],
  ['小地图', 'xaeros minimap'], ['高清修复', 'optifine'], ['通用机械', 'mekanism'], ['应用能源', 'ae2'],
  ['植物魔法', 'botania'], ['神秘时代', 'thaumcraft'], ['家具', 'furniture'], ['建筑', 'building'], ['魔法', 'magic'],
  ['冒险', 'adventure'], ['科技', 'tech'], ['枪械', 'gun'], ['汽车', 'car'], ['附魔', 'enchantment'], ['地图', 'map'],
  ['音效', 'sound'], ['界面', 'ui'], ['连锁采集', 'veinmining'], ['食物', 'food'], ['地牢', 'dungeon'], ['樱花', 'sakura'],
];

function getS() {
  const s = ui('resources');
  for (const k of Object.keys(DEFAULTS)) {
    if (s[k] === undefined) s[k] = Array.isArray(DEFAULTS[k]) ? [] : (DEFAULTS[k] && typeof DEFAULTS[k] === 'object' ? { ...DEFAULTS[k] } : DEFAULTS[k]);
  }
  return s;
}

export function expandQuery(q) {
  const raw = String(q || '').trim();
  if (!raw) return '';
  const lower = raw.toLowerCase();
  const extras = [];
  for (const [zh, en] of QUERY_EXPANSIONS) {
    if (lower.includes(zh.toLowerCase()) && !lower.includes(en)) {
      for (const token of en.split(' ')) if (!extras.includes(token) && !lower.includes(token)) extras.push(token);
    }
  }
  return extras.length ? `${raw} ${extras.join(' ')}` : raw;
}

function ctxLoader(projectType, inst) {
  if (!inst) return '';
  const lt = inst.loader?.type || 'vanilla';
  if (projectType === 'mod' || projectType === 'modpack') return lt === 'vanilla' ? '' : (TYPE_LOADERS[projectType].includes(lt) ? lt : '');
  return '';
}

function sigOf(s) {
  return [s.source, s.projectType, s.query, s.sort, s.gameVersion, s.loader, s.favOnly, s.instanceId, s.bindInstance].join('|');
}

function applyContext(s) {
  if (s.projectType === 'world') {
    s.source = 'curseforge';
    s.loader = '';
  }
  const inst = ctxRef.instanceById(ctxRef.pickInstance(s));
  if (s.bindInstance && inst) {
    const key = `${inst.id}:${s.projectType}`;
    if (s.ctxAppliedKey !== key) {
      s.gameVersion = inst.versionId || '';
      s.loader = ctxLoader(s.projectType, inst);
      s.ctxAppliedKey = key;
    }
  } else if (!s.bindInstance) {
    s.ctxAppliedKey = `off:${s.projectType}`;
  }
  return inst;
}

let ctxRef = null;
let resReq = 0;
let resTimer = null;
let detailReq = 0;

function buildParams(s, offset = 0) {
  const expanded = expandQuery(s.query);
  const params = { source: s.source, query: expanded, projectType: s.projectType, sort: s.sort, offset, limit: PAGE_SIZE };
  if (s.gameVersion.trim()) params.gameVersion = s.gameVersion.trim();
  if (s.loader) params.loader = s.loader;
  return params;
}

async function runSearch(ctx, s, { reset = true } = {}) {
  applyContext(s);
  const my = ++resReq;
  s.loading = true; s.error = ''; s.needsKey = false; s.notice = ''; s.loadingMore = false;
  if (reset) { s.items = []; s.total = 0; s.loaded = false; }
  if (state.route === 'resources') ctx.rerender();
  try {
    if (s.favOnly) {
      const favs = [...(state.boot.favorites || [])];
      for (const key of favs) {
        if (state.knownResources[key]) continue;
        const [source, ...rest] = String(key).split(':'); const projectId = rest.join(':');
        if (!['modrinth', 'curseforge'].includes(source) || !projectId) continue;
        try { const det = await api.call('resources.details', { source, projectId }); if (det?.project) ctx.rememberResource(det.project); } catch { /* stale favourite */ }
      }
      if (my !== resReq) return;
      s.items = favs.map((k) => state.knownResources[k]).filter(Boolean);
      s.total = s.items.length; s.expanded = ''; s.loaded = true; s.loading = false; s.lastKey = sigOf(s);
      if (state.route === 'resources') ctx.rerender();
      return;
    }
    const params = buildParams(s, 0);
    const res = await api.call('resources.search', params);
    if (my !== resReq) return;
    s.items = Array.isArray(res?.hits) ? res.hits : [];
    s.total = Number(res?.total) || s.items.length;
    s.needsKey = !!res?.needsKey;
    s.notice = res?.notice || '';
    s.expanded = res?.queryExpanded || (expandQuery(s.query) !== s.query.trim() ? expandQuery(s.query) : s.query.trim());
    s.items.forEach((h) => ctx.rememberResource(h));
    s.loaded = true; s.loading = false; s.lastKey = sigOf(s);
    if (state.route === 'resources') ctx.rerender();
  } catch (err) {
    if (my !== resReq) return;
    s.error = err?.message || String(err); s.loading = false; s.loaded = false;
    if (state.route === 'resources') ctx.rerender();
  }
}

function loaderOptionsFor(projectType) {
  return [['', t('res.anyLoader')], ...(TYPE_LOADERS[projectType] || []).map((x) => [x, U.loaderLabel(x)])];
}

/* ===================================================== resource detail */
function openResourceDetail(ctx, { source, projectId, projectType }) {
  const rs = getS(); const instanceId = ctx.pickInstance(rs);
  const data = {
    source: source || 'modrinth', projectId: projectId || '', projectType: projectType || 'mod', instanceId,
    loading: true, error: '', project: null, versions: [], compatibleVersionIds: [], needsKey: false,
    selectedVersionId: '', planning: false, plan: null, planError: '', phase: 'detail',
  };
  state.layer = { name: 'resource-detail', data };
  ctx.renderLayer();
  loadDetail(ctx, data);
}

async function loadDetail(ctx, data) {
  const my = ++detailReq;
  data.loading = true; data.error = ''; ctx.renderLayer();
  try {
    const res = await api.call('resources.details', { source: data.source, projectId: data.projectId, projectType: data.projectType, instanceId: data.instanceId || undefined });
    if (my !== detailReq || state.layer?.data !== data) return;
    data.project = res?.project || null;
    data.versions = Array.isArray(res?.versions) ? res.versions : [];
    data.compatibleVersionIds = Array.isArray(res?.compatibleVersionIds) ? res.compatibleVersionIds : [];
    data.needsKey = !!res?.needsKey;
    data.loading = false;
    if (data.project) {
      ctx.rememberResource(data.project);
      data.projectType = data.project.projectType || data.projectType;
      data.source = data.project.source || data.source;
    }
    const comp = new Set(data.compatibleVersionIds);
    const pick = data.versions.find((v) => comp.has(v.id)) || data.versions[0];
    data.selectedVersionId = pick?.id || '';
    ctx.renderLayer();
  } catch (err) {
    if (my !== detailReq || state.layer?.data !== data) return;
    data.loading = false; data.error = err?.message || String(err);
    ctx.renderLayer();
  }
}

function fmtPublishDate(iso) {
  const d = iso ? new Date(iso) : null;
  return d && !Number.isNaN(d.getTime()) ? U.fmtDate(iso, state.lang) : '—';
}

function detailHeadHtml(ctx, p, extra = '') {
  const fav = ctx.isFavorite(p.key || `${p.source}:${p.projectId}`);
  return `<div class="res-detail-head">
    ${U.resIcon(p)}
    <div class="grow">
      <h3>${U.esc(p.name)}</h3>
      <div class="rdh-author">${U.esc(t('res.byAuthor', { author: p.author || '—' }))}</div>
      <div class="res-detail-meta">
        <span>${U.icon('download')}${U.esc(t('res.downloadsShort', { n: U.fmtNum(p.downloads) }))}</span>
        ${p.follows != null ? `<span>${U.icon('heart')}${U.esc(t('res.followsShort', { n: U.fmtNum(p.follows) }))}</span>` : ''}
        <span>${U.icon('box')}${U.esc(U.projectTypeLabel(p.projectType))}</span>
        <span>${U.icon('clock')}${U.esc(t('res.updatedShort', { date: fmtPublishDate(p.dateModified) }))}</span>
        ${p.license ? `<span>${U.icon('shield')}${U.esc(p.license)}</span>` : ''}
      </div>
    </div>
    <div class="row gap-6" style="flex:none">
      ${extra}
      <button class="icon-btn ${fav ? 'active' : ''}" data-action="fav.toggle" data-key="${U.esc(p.key || p.source + ':' + p.projectId)}" title="${U.esc(fav ? t('res.unfavorite') : t('res.favorite'))}" aria-pressed="${fav}">${U.icon('heart')}</button>
    </div>
  </div>`;
}

function detailFootSource(ctx, p) {
  return `${p.websiteUrl ? `<button class="link-btn" data-action="open.url" data-url="${U.esc(p.websiteUrl)}">${U.icon('external')}${U.esc(t('res.openWebsite'))}</button>` : ''}`;
}

function worldNotice(d) {
  return d.projectType === 'world' ? `<div class="warn-box mt-12">${U.icon('alert')}<div>${U.esc(t('res.worldInstall'))}</div></div>` : '';
}

async function toggleSummary(ctx) {
  const d = state.layer?.data;
  const p = d?.project;
  if (!p?.summary?.trim() || d.phase !== 'detail') return;
  const target = state.lang;
  const previous = d.translation;
  if (previous?.target === target) {
    if (previous.pending) return;
    if (previous.text) {
      previous.visible = !previous.visible;
      ctx.renderLayer();
      return;
    }
  }
  const request = { target, pending: true };
  d.translation = request;
  ctx.renderLayer();
  try {
    const params = { text: p.summary, target };
    if (p.projectId && ['modrinth', 'curseforge'].includes(p.source)) {
      params.projectId = String(p.projectId);
      params.platform = p.source;
    }
    const result = await api.call('resources.translate', params);
    if (!result?.text?.trim()) throw new Error('Empty translation');
    request.text = result.text;
    request.provider = result.provider;
    request.visible = true;
  } catch (err) {
    request.failed = true;
    request.limited = err?.code === 'TRANSLATE_LIMIT';
  } finally {
    request.pending = false;
    // Never replace another project or reset checkboxes on an open install plan.
    if (state.layer?.data === d && d.project === p && d.translation === request && d.phase === 'detail' && state.lang === target) ctx.renderLayer();
  }
}

function detailInnerHtml(ctx, d) {
  const p = d.project;
  if (d.loading) {
    return `<div class="row gap-12 muted" style="padding:36px 6px"><span class="spinner lg"></span><div>${U.esc(t('res.loadingDetail'))}</div></div>`;
  }
  if (d.error) return `<div style="padding:8px 0 20px">${U.errorState(d.error, 'resource.retryDetail')}</div>`;
  if (d.needsKey) {
    return `<div class="empty needs-key"><div class="empty-ico">${U.icon('key')}</div><h3>${U.esc(t('res.needsKeyTitle'))}</h3><p>${U.esc(t('res.needsKeyText'))}</p><div class="empty-actions"><button class="btn primary" data-action="resources.gotoKey">${U.icon('settings')}${U.esc(t('res.gotoKey'))}</button><button class="btn ghost" data-action="layer.close">${U.esc(t('common.close'))}</button></div></div>`;
  }
  if (!p) return U.emptyState({ iconName: 'inbox', title: t('res.notFound'), compact: true });
  const tr = d.translation?.target === state.lang ? d.translation : null;
  const hasSummary = !!p.summary?.trim();
  const summary = U.esc(tr?.visible ? tr.text : hasSummary ? p.summary : t('res.noSummary'));
  const translateLabel = tr?.pending ? 'res.translating' : tr?.visible ? 'res.showOriginal' : tr?.text ? 'res.showTranslation' : 'res.translate';
  const comp = new Set(d.compatibleVersionIds);
  const versions = d.versions || [];
  let versionsHtml;
  if (!versions.length) versionsHtml = U.emptyState({ iconName: 'inbox', title: t('res.noVersions'), text: t('res.noVersionsText'), compact: true });
  else versionsHtml = `<div class="ver-options">${versions.map((v) => {
    const active = v.id === d.selectedVersionId;
    const knownCompat = d.compatibleVersionIds.length ? comp.has(v.id) : true;
    return `<button type="button" class="ver-option ${active ? 'active' : ''} ${knownCompat ? '' : 'incompatible'}" data-action="resource.pickVersion" data-id="${U.esc(v.id)}">
      <span class="radio"></span>
      <span class="grow"><span class="vo-name" style="display:block">${U.esc(v.name || v.versionNumber || v.fileName)}</span>
        <span class="vo-meta">${U.versionBadgeSimple(v.versionType)}${knownCompat ? '' : `<span class="badge amber">${U.esc(t('res.incompatible'))}</span>`}${(v.gameVersions || []).slice(0, 4).map((g) => `<span class="badge">${U.esc(g)}</span>`).join('')}${(v.loaders || []).slice(0, 3).map((l) => `<span class="badge accent">${U.esc(U.loaderLabel(l))}</span>`).join('')}<span class="badge">${U.esc(U.fmtBytes(v.fileSize))}</span></span>
        <span class="vo-file" style="display:block">${U.esc(v.fileName || '')} · ${U.esc(fmtPublishDate(v.datePublished))}</span></span>
    </button>`;
  }).join('')}</div>`;
  const names = []; for (const c of U.safeArr(p.categories).slice(0, 6)) names.push(`<span class="badge">${U.esc(c)}</span>`);
  for (const g of U.safeArr(p.gameVersions).slice(0, 5)) names.push(`<span class="badge sky">${U.esc(g)}</span>`);
  return `
    ${detailHeadHtml(ctx, p)}
    <div class="res-detail-desc">
      <div aria-live="polite">${summary}</div>
      ${hasSummary ? `<div class="row gap-8 wrap mt-8">
        <button type="button" class="link-btn" data-action="resource.translate" aria-describedby="res-translation-note" ${tr?.pending ? 'disabled' : ''}>${tr?.pending ? '<span class="spinner"></span>' : U.icon('globe')}${U.esc(t(translateLabel))}</button>
        <span id="res-translation-note" class="tiny muted">${U.esc(tr?.text ? (tr.provider === 'Local' ? t('res.localTranslation') : tr.provider) : t('res.translateNotice'))}</span>
        ${tr?.failed ? `<span class="small" role="alert">${U.esc(t(tr.limited ? 'res.translateLimit' : 'res.translateFailed'))}</span>` : ''}
      </div>` : ''}
    </div>
    <div class="res-tags">${names.join('')}${U.safeArr(p.loaders).slice(0, 4).map((l) => `<span class="badge accent">${U.esc(U.loaderLabel(l))}</span>`).join('')}</div>
    ${U.safeArr(p.gallery).length ? `<div class="row gap-8 mt-12" style="overflow-x:auto">${p.gallery.slice(0, 4).map((g) => `<img src="${U.esc(g)}" alt="" loading="lazy" referrerpolicy="no-referrer" style="height:76px;border-radius:11px;border:1px solid var(--border);object-fit:cover;flex:none">`).join('')}</div>` : ''}
    <div class="res-detail-grid mt-16">
      <div>
        <div class="plan-section-title">${U.icon('info')}${U.esc(t('res.about'))}</div>
        <div class="sub-card" style="line-height:1.7">
          <div class="small muted break">${summary}</div>
          <hr class="divider" style="margin:11px 0">
          <div class="res-info-lines">
            ${p.slug ? `<div class="row between gap-8 small"><span class="faint">${U.esc(t('res.slug'))}</span><span class="mono">${U.esc(p.slug)}</span></div>` : ''}
            <div class="row between gap-8 small"><span class="faint">${U.esc(t('res.source'))}</span><span>${U.esc(U.sourceLabel(p.source))}</span></div>
            ${p.license ? `<div class="row between gap-8 small"><span class="faint">${U.esc(t('res.license'))}</span><span>${U.esc(p.license)}</span></div>` : ''}
            <div class="row between gap-8 small"><span class="faint">${U.esc(t('res.projectId'))}</span><span class="mono">${U.esc(p.projectId || '')}</span></div>
          </div>
          <div class="mt-12">${detailFootSource(ctx, p)}</div>
        </div>
        ${d.instanceId ? `<div class="info-box accent mt-12">${U.icon('box')}<div>${U.esc(t('res.installInto', { name: ctx.instanceById(d.instanceId)?.name || '—', version: ctx.instanceById(d.instanceId)?.versionId || '' }))}</div></div>` : `<div class="warn-box mt-12">${U.icon('alert')}<div>${U.esc(t('res.needInstance'))}<div class="mt-8"><button class="btn sm" data-action="resource.goInstances">${U.icon('box')}${U.esc(t('res.createInstance'))}</button></div></div></div>`}
      </div>
      <div>
        <div class="row between mb-8 gap-8 wrap"><div class="plan-section-title" style="margin:0">${U.icon('layers')}${U.esc(t('res.versionsTitle', { n: versions.length }))}</div>${d.compatibleVersionIds.length ? `<span class="badge green">${U.icon('check')}${U.esc(t('res.compatibleCount', { n: d.compatibleVersionIds.length }))}</span>` : ''}</div>
        ${versionsHtml}
        ${d.planError ? `<div class="error-box mt-10">${U.icon('alert')}<div class="break">${U.esc(d.planError)}</div></div>` : ''}
        ${d.planning ? `<div class="row gap-8 small muted mt-12"><span class="spinner"></span>${U.esc(t('res.planning'))}</div>` : ''}
        ${worldNotice(d) || `<div class="hint mt-10">${U.esc(d.projectType === 'modpack' ? t('res.modpackInstallHint') : t('res.chooseVersionHint'))}</div>`}
      </div>
    </div>`;
}

function planInnerHtml(ctx, d) {
  const plan = d.plan; const p = d.project || plan.root;
  const required = Array.isArray(plan.items) ? plan.items : [];
  const optional = Array.isArray(plan.optional) ? plan.optional : [];
  const version = plan.version || (d.versions || []).find((v) => v.id === d.selectedVersionId);
  const reasons = U.safeArr(plan.compatibilityReasons); const warnings = U.safeArr(plan.warnings);
  const compatible = plan.compatible !== false;
  const row = (it, isOptional) => `<div class="plan-item ${isOptional ? 'optional' : ''}">
      ${U.planIcon(it)}
      <div class="grow"><div class="pi-name">${U.esc(it.title || it.fileName || it.projectId)} ${it.reason === 'root' ? `<span class="badge accent">${U.esc(t('res.rootProject'))}</span>` : ''}</div>
        <div class="pi-sub">${U.esc(it.author || '')}${it.summary ? ' · ' + U.esc(it.reason === 'root' && d.translation?.visible && d.translation.target === state.lang ? d.translation.text : it.summary) : ''}</div>
        <div class="pi-sub mono">${U.esc(it.fileName || '')} · ${U.esc(U.fmtBytes(it.fileSize))}${it.relativePath ? ' → ' + U.esc(it.relativePath) : ''}</div></div>
      ${isOptional ? `<label class="pi-right check"><input type="checkbox" data-plan-opt="${U.esc(it.key)}"><span>${U.esc(t('res.includeOptional'))}</span></label>` : `<span class="pi-right badge ${it.reason === 'dependency' ? 'green' : 'accent'}">${U.esc(t(it.reason === 'dependency' ? 'res.requiredDependency' : 'res.requiredItem'))}</span>`}
    </div>`;
  return `
    ${p ? detailHeadHtml(ctx, { ...p, projectType: p.projectType || d.projectType }, '') : ''}
    <div class="row between gap-8 wrap mt-12"><div><div class="small strong">${U.esc(t('res.planFor', { name: version?.name || version?.versionNumber || version?.fileName || '' }))}</div><div class="tiny faint mono">${U.esc(version?.fileName || '')} · ${U.esc(U.fmtBytes(version?.fileSize))}</div></div>
      ${d.instanceId ? `<span class="badge accent">${U.icon('box')}${U.esc(ctx.instanceById(d.instanceId)?.name || '')}</span>` : ''}</div>
    <div class="compat-banner ${compatible && !warnings.length ? 'ok' : ''} mt-12">${U.icon(compatible ? (warnings.length ? 'alert' : 'check-circle') : 'alert')}
      <div class="grow">${compatible ? U.esc(warnings.length ? t('res.planWarnings') : t('res.planCompatible')) : U.esc(t('res.planIncompatible'))}
        ${(reasons.length || warnings.length) ? `<ul>${[...reasons, ...warnings].map((x) => `<li>${U.esc(x)}</li>`).join('')}</ul>` : ''}</div></div>
    <div class="plan-section-title">${U.icon('check-circle')}${U.esc(t('res.requiredItems', { n: required.length }))}</div>
    ${required.length ? required.map((it) => row(it, false)).join('') : `<div class="rel-empty-group">${U.esc(t('res.noRequired'))}</div>`}
    ${optional.length ? `<div class="plan-section-title">${U.icon('plus')}${U.esc(t('res.optionalItems', { n: optional.length }))}</div>${optional.map((it) => row(it, true)).join('')}` : ''}
    ${worldNotice(d) || `<div class="hint mt-12">${U.esc(t('res.planNote'))}</div>`}`;
}

const DETAIL_LAYER = {
  render(ctx, d) {
    const p = d.project; const isPlan = d.phase === 'plan' && d.plan;
    let body, foot;
    if (isPlan) {
      body = planInnerHtml(ctx, d);
      const incompatible = d.plan.compatible === false;
      foot = `<div class="foot-left">${U.icon('info')}<span>${U.esc(t('res.planFoot', { n: (d.plan.items || []).length }))}</span></div>
        <button class="btn ghost" data-action="resource.planBack">${U.icon('chevron-left')}${U.esc(t('res.backToVersions'))}</button>
        <button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button>
        <button class="btn primary" data-action="resource.installPlan" ${incompatible ? 'disabled title="' + U.esc(t('res.planIncompatible')) + '"' : ''} data-focus="res-install">${U.icon('download')}${U.esc(t('res.confirmInstall'))}</button>`;
    } else {
      body = detailInnerHtml(ctx, d);
      const modpack = d.projectType === 'modpack';
      const selected = (d.versions || []).find((v) => v.id === d.selectedVersionId);
      const canInstall = !!d.project && !!selected && !d.loading && !d.error && !d.needsKey && !d.planning && (modpack || !!d.instanceId);
      let whyNot = '';
      if (!selected) whyNot = t('res.pickVersionFirst');
      else if (!modpack && !d.instanceId) whyNot = t('res.needInstanceShort');
      else if (d.planning) whyNot = t('res.planning');
      foot = d.loading || d.error || d.needsKey || !d.project ? `<div class="foot-left"></div><button class="btn ghost" data-action="layer.close">${U.esc(t('common.close'))}</button>`
        : `<div class="foot-left">${U.icon(modpack ? 'box' : 'download')}<span>${U.esc(modpack ? t('res.modpackTarget') : (d.instanceId ? t('res.installTarget', { name: ctx.instanceById(d.instanceId)?.name || '' }) : t('res.needInstance')))}</span></div>
          <button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button>
          <button class="btn primary ${d.planning ? 'loading' : ''}" data-action="resource.confirmVersion" ${canInstall ? '' : 'disabled title="' + U.esc(whyNot) + '"'} data-focus="res-install">${d.planning ? '<span class="spinner"></span>' : U.icon(modpack ? 'box' : 'download')}${U.esc(modpack ? t('res.installModpack') : t('res.planAndInstall'))}</button>`;
    }
    return `<div class="modal xwide" role="dialog" aria-modal="true" aria-label="${U.esc(isPlan ? t('res.planTitle') : t('res.detailTitle'))}">
      <div class="layer-head"><div class="layer-titles"><h2>${U.icon(isPlan ? 'download' : 'grid')} ${U.esc(isPlan ? t('res.planTitle') : t('res.detailTitle'))}</h2><div class="layer-sub">${U.esc(isPlan ? t('res.planSub') : t('res.detailSub'))}</div></div><button class="icon-btn layer-x" data-action="layer.close" aria-label="${U.esc(t('common.close'))}">${U.icon('x')}</button></div>
      <div class="layer-body">${body}</div>
      <div class="layer-foot">${foot}</div>
    </div>`;
  },
};

const URL_LAYER = {
  render(ctx, data) {
    return `<div class="modal" role="dialog" aria-modal="true" aria-label="${U.esc(t('res.urlTitle'))}">
      <div class="layer-head"><div class="layer-titles"><h2>${U.icon('link')} ${U.esc(t('res.urlTitle'))}</h2><div class="layer-sub">${U.esc(t('res.urlSub'))}</div></div><button class="icon-btn layer-x" data-action="layer.close">${U.icon('x')}</button></div>
      <div class="layer-body">
        <div class="field"><label class="label" for="res-url-input">${U.esc(t('res.urlLabel'))}</label>
          <input class="input mono" id="res-url-input" type="url" spellcheck="false" autocomplete="off" data-focus="res-url-input" data-input="urlImport.input" value="${U.esc(data.url || '')}" placeholder="https://modrinth.com/mod/create"></div>
        ${data.error ? `<div class="error-box mt-10">${U.icon('alert')}<div class="break">${U.esc(data.error)}</div></div>` : ''}
        <div class="info-box mt-12">${U.icon('info')}<div>${U.esc(t('res.urlHint'))}</div></div>
        <div class="hint mt-8">modrinth.com/mod/… · modrinth.com/modpack/… · modrinth.com/resourcepack/… · modrinth.com/shader/… · curseforge.com/minecraft/mc-mods/…</div>
      </div>
      <div class="layer-foot"><button class="btn ghost" data-action="resources.pasteUrl">${U.icon('clipboard')}${U.esc(t('res.pasteClipboard'))}</button><span class="grow"></span><button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button><button class="btn primary" data-action="resources.resolveUrlInput">${U.icon('arrow-right')}${U.esc(t('res.resolve'))}</button></div>
    </div>`;
  },
};

async function resolveAndOpen(ctx, url, fromLayer) {
  const raw = String(url || '').trim();
  if (!raw) { setUrlError(ctx, t('res.urlRequired')); return false; }
  if (!/^https?:\/\//i.test(raw)) { setUrlError(ctx, t('res.urlInvalid')); return false; }
  try {
    const res = await api.call('resources.resolveUrl', { url: raw });
    const resource = res?.resource;
    if (!resource) throw new Error(t('res.urlUnrecognized'));
    ctx.rememberResource(resource);
    openResourceDetail(ctx, { source: resource.source, projectId: resource.projectId, projectType: resource.projectType || 'mod' });
    return true;
  } catch (err) {
    setUrlError(ctx, err?.message || String(err));
    return false;
  }
}

function setUrlError(ctx, message) {
  if (state.layer?.name === 'url-import') { state.layer.data.error = message; ctx.renderLayer(); }
  else ctx.openLayer('url-import', { url: '', error: message });
}

/* ============================================================ main page */
const PAGE = {
  title: 'nav.resources', icon: 'grid',

  async load(ctx, { force = false } = {}) {
    ctxRef = ctx;
    const s = getS();
    applyContext(s);
    const sig = sigOf(s);
    if (!force && s.lastKey === sig && (s.loaded || s.favOnly) && !s.error) return;
    await runSearch(ctx, s, { reset: true });
  },

  render(ctx) {
    ctxRef = ctx;
    const s = getS();
    const inst = applyContext(s);
    const instances = state.boot.instances || [];
    const sourceItems = [{ value: 'modrinth', label: 'Modrinth' }, { value: 'curseforge', label: 'CurseForge' }];
    const world = s.projectType === 'world';
    const typeItems = ['mod', 'modpack', 'resourcepack', 'shader', 'world'].map((v) => ({ value: v, label: U.projectTypeLabel(v) }));
    const sortOptions = [['relevance', t('res.sort.relevance')], ['downloads', t('res.sort.downloads')], ['follows', t('res.sort.follows')], ['updated', t('res.sort.updated')]];
    const loaderOpts = loaderOptionsFor(s.projectType);
    const favSet = new Set(state.boot.favorites || []);
    const items = s.favOnly ? s.items.filter((x) => favSet.has(x.key || `${x.source}:${x.projectId}`)) : s.items;
    const expandedShown = s.expanded && s.expanded !== s.query.trim() ? s.expanded : '';

    const head = U.pageHead(t('resources.eyebrow'), t('resources.title'), t('resources.sub'), `
      <button class="btn" data-action="resources.openUrl">${U.icon('link')}${U.esc(t('res.openByLink'))}</button>
      <button class="btn icon-only" data-action="resources.refresh" title="${U.esc(t('common.refresh'))}">${U.icon('refresh')}</button>`);

    const context = `<div class="card res-context">
        <span class="rc-label">${U.icon('box')}${U.esc(t('res.context'))}</span>
        ${instances.length ? `<select class="select sm" data-change="resources.instance" aria-label="${U.esc(t('res.contextInstance'))}">${instances.map((x) => `<option value="${U.esc(x.id)}" ${inst && x.id === inst.id ? 'selected' : ''}>${U.esc(x.icon || '📦')} ${U.esc(x.name)} · ${U.esc(x.versionId)} · ${U.esc(U.loaderText(x.loader))}</option>`).join('')}</select>
          <label class="check"><input type="checkbox" data-change="resources.bind" ${s.bindInstance ? 'checked' : ''}><span>${U.esc(t(world ? 'res.worldBind' : 'res.bindInstance'))}</span></label>
          ${inst && !world ? `<span class="tiny faint">${U.esc(t('res.contextHint', { version: inst.versionId, loader: U.loaderLabel(inst.loader?.type === 'vanilla' ? 'vanilla' : inst.loader?.type) }))}</span>` : ''}`
        : `<span class="tiny faint grow">${U.esc(t('res.noInstances'))}</span><button class="btn sm primary" data-action="instance.newWizard">${U.icon('plus')}${U.esc(t('res.createInstance'))}</button>`}
      </div>`;

    const toolbar = `<div class="card res-toolbar">
      <div class="rt-row">
        ${U.segmented(sourceItems, s.source, 'resources.source', { small: true })}
        ${U.segmented(typeItems, s.projectType, 'resources.type', { small: true })}
        <span class="grow"></span>
        <button class="chip ${s.favOnly ? 'active' : ''}" data-action="resources.favOnly" aria-pressed="${s.favOnly}">${U.icon('heart')}${U.esc(t('res.favOnly'))} <span class="tiny faint">${(state.boot.favorites || []).length}</span></button>
      </div>
      <div class="rt-row">
        <div class="searchbox" style="flex:1;min-width:220px">${U.icon('search')}<input class="input" type="search" autocomplete="off" spellcheck="false" data-focus="res-search" data-input="resources.search" placeholder="${U.esc(t('res.searchPlaceholder'))}" value="${U.esc(s.query)}" ${s.favOnly ? 'disabled' : ''}>
          ${s.query && !s.favOnly ? `<button class="icon-btn sm clear" data-action="resources.clearSearch" aria-label="${U.esc(t('common.clear'))}">${U.icon('x')}</button>` : ''}</div>
        <select class="select" data-change="resources.sort" aria-label="${U.esc(t('res.sortLabel'))}" ${s.favOnly ? 'disabled' : ''}>${sortOptions.map(([v, l]) => `<option value="${v}" ${s.sort === v ? 'selected' : ''}>${U.esc(l)}</option>`).join('')}</select>
        <input class="input" style="width:126px" type="text" list="res-gameversions" autocomplete="off" spellcheck="false" data-focus="res-gameversion" data-change="resources.gameVersion" placeholder="${U.esc(t('res.gameVersion'))}" value="${U.esc(s.gameVersion)}" aria-label="${U.esc(t('res.gameVersion'))}" ${s.favOnly ? 'disabled' : ''}>
        ${world ? '' : `<select class="select" data-change="resources.loader" aria-label="${U.esc(t('res.loaderFilter'))}" ${s.favOnly ? 'disabled' : ''}>${loaderOpts.map(([v, l]) => `<option value="${v}" ${s.loader === v ? 'selected' : ''}>${U.esc(l)}</option>`).join('')}</select>`}
        <datalist id="res-gameversions">${['1.21.4','1.21.1','1.21','1.20.6','1.20.4','1.20.1','1.19.4','1.19.2','1.18.2','1.16.5','1.12.2','1.8.9'].concat(instances.map((x) => x.versionId)).filter((v, i, a) => v && a.indexOf(v) === i).map((v) => `<option value="${U.esc(v)}"></option>`).join('')}</datalist>
      </div>
      <div class="rt-row">
        <button class="chip" data-action="resources.clearFilters">${U.icon('filter')}${U.esc(t('res.clearFilters'))}</button>
        ${s.sort !== 'relevance' || s.gameVersion || s.loader || s.projectType !== 'mod' || s.source !== 'modrinth' ? `<span class="tiny faint">${U.esc(t('res.activeFilters'))}</span>` : ''}
        <span class="grow"></span>
        ${s.loading ? `<span class="row gap-6 tiny faint"><span class="spinner"></span>${U.esc(t('res.searching'))}</span>` : (s.loaded ? `<span class="tiny faint">${U.esc(t('res.resultCount', { n: s.total }))}</span>` : '')}
      </div>
    </div>`;

    const stateLine = `<div class="res-state-line">
      ${world && !s.favOnly ? `<span class="row gap-6">${U.icon('info')}${U.esc(t('res.worldSource'))}</span>` : ''}
      ${expandedShown ? `<span class="expanded">${U.icon('sparkles')}${U.esc(t('res.expandedLabel'))} <b>${U.esc(expandedShown)}</b></span>` : ''}
      ${s.notice ? `<span class="badge amber">${U.icon('info')}${U.esc(s.notice)}</span>` : ''}
      ${s.favOnly ? `<span class="badge rose">${U.icon('heart')}${U.esc(t('res.favMode'))}</span>` : ''}
    </div>`;

    let results = '';
    if (s.needsKey && s.source === 'curseforge' && !s.items.length) {
      results = `<div class="empty needs-key">
        <div class="empty-ico">${U.icon('key')}</div>
        <h3>${U.esc(t('res.needsKeyTitle'))}</h3>
        <p>${U.esc(s.notice || t('res.needsKeyText'))}</p>
        <div class="empty-actions"><button class="btn primary lg" data-action="resources.gotoKey">${U.icon('settings')}${U.esc(t('res.gotoKey'))}</button><button class="btn lg" data-action="resources.source" data-value="modrinth">${U.icon('grid')}${U.esc(t('res.backToModrinth'))}</button></div>
        <div class="hint mt-8">${U.esc(t('res.needsKeyHint'))}</div>
      </div>`;
    } else if (s.error && !s.items.length) {
      results = U.errorState(s.error, 'resources.retry');
    } else if ((s.loading && !s.items.length) || (!s.loaded && !s.favOnly)) {
      results = U.skeletonCards(8, 210);
    } else if (!items.length) {
      results = U.emptyState({
        iconName: s.favOnly ? 'heart' : 'search', title: s.favOnly ? t('res.noFavTitle') : t('res.emptyTitle'),
        text: s.favOnly ? t('res.noFavText') : t('res.emptyText'),
        actions: `<button class="btn" data-action="resources.clearFilters">${U.icon('refresh')}${U.esc(t('res.clearFilters'))}</button>${s.source === 'curseforge' ? `<button class="btn soft" data-action="resources.source" data-value="modrinth">${U.esc(t('res.backToModrinth'))}</button>` : ''}`,
      });
    } else {
      const cards = items.map((r) => {
        const key = r.key || `${r.source}:${r.projectId}`;
        const fav = favSet.has(key);
        return `<article class="card hover res-card" data-action="res.open" data-source="${U.esc(r.source || s.source)}" data-project-id="${U.esc(r.projectId)}" data-project-type="${U.esc(r.projectType || s.projectType)}" tabindex="0" role="button" aria-label="${U.esc(r.name)}">
          <div class="res-head">${U.resIcon(r)}<div class="grow"><div class="res-name clamp-2">${U.esc(r.name)}</div><div class="res-author ellipsis">${U.esc(t('res.byAuthor', { author: r.author || '—' }))}</div></div></div>
          <button class="icon-btn sm res-fav ${fav ? 'active' : ''}" data-action="fav.toggle" data-key="${U.esc(key)}" aria-label="${U.esc(fav ? t('res.unfavorite') : t('res.favorite'))}" aria-pressed="${fav}" title="${U.esc(fav ? t('res.unfavorite') : t('res.favorite'))}">${U.icon('heart')}</button>
          <div class="res-summary clamp-3">${U.esc(r.summary || '')}</div>
          <div class="res-tags">${U.safeArr(r.loaders).slice(0, 3).map((l) => `<span class="badge accent">${U.esc(U.loaderLabel(l))}</span>`).join('')}${U.safeArr(r.categories).slice(0, 3).map((c) => `<span class="badge">${U.esc(c)}</span>`).join('')}</div>
          <div class="res-foot"><span>${U.icon('download')}${U.esc(U.fmtNum(r.downloads))}</span><span><i class="res-type-dot"></i>${U.esc(U.projectTypeLabel(r.projectType || s.projectType))}</span></div>
        </article>`;
      }).join('');
      const more = (!s.favOnly && items.length < s.total) ? `<div class="res-more"><button class="btn ${s.loadingMore ? 'loading' : ''}" data-action="resources.loadMore" ${s.loadingMore || s.loading ? 'disabled' : ''}>${s.loadingMore ? '<span class="spinner"></span>' : U.icon('chevron-down')}${U.esc(t('res.loadMore', { n: s.total - items.length }))}</button></div>` : (!s.favOnly && items.length ? `<div class="res-more tiny faint">${U.esc(t('res.allShown', { n: items.length }))}</div>` : '');
      results = `<div class="res-grid stagger">${cards}</div>${more}`;
    }

    return `${head}${context}${toolbar}${stateLine}${s.error && s.items.length ? `<div class="mb-12">${U.errorState(s.error, 'resources.retry')}</div>` : ''}<div id="res-results">${results}</div>`;
  },

  onTaskFinished() { /* results remain valid; mods/diagnostics refresh themselves */ },

  actions: {
    'res.open': (ctx, el) => { openResourceDetail(ctx, { source: el.dataset.source, projectId: el.dataset.projectId, projectType: el.dataset.projectType || 'mod' }); },
    'resource.translate': toggleSummary,
    'resources.source': async (ctx, el) => {
      const s = getS(); const v = el.dataset.value || 'modrinth'; if (s.source === v) return;
      if (v === 'modrinth' && s.projectType === 'world') s.projectType = 'mod';
      s.source = v; s.lastKey = ''; await runSearch(ctx, s, { reset: true });
    },
    'resources.type': async (ctx, el) => {
      const s = getS(); const v = el.dataset.value || 'mod'; if (s.projectType === v) return;
      s.projectType = v; s.lastKey = '';
      if (!loaderOptionsFor(v).some(([x]) => x === s.loader)) s.loader = '';
      await runSearch(ctx, s, { reset: true });
    },
    'resources.favOnly': async (ctx, el) => { const s = getS(); s.favOnly = !s.favOnly; s.lastKey = ''; await runSearch(ctx, s, { reset: true }); document.getElementById('main-scroll')?.scrollTo({ top: 0 }); },
    'resources.clearSearch': async (ctx) => { const s = getS(); s.query = ''; state.focusAfter = '[data-focus="res-search"]'; s.lastKey = ''; await runSearch(ctx, s, { reset: true }); },
    'resources.clearFilters': async (ctx) => {
      const s = getS(); s.query = ''; s.gameVersion = ''; s.loader = ''; s.favOnly = false; s.sort = 'relevance';
      if (s.bindInstance) s.ctxAppliedKey = ''; // re-apply instance context on next search
      s.lastKey = ''; await runSearch(ctx, s, { reset: true });
    },
    'resources.refresh': async (ctx) => { const s = getS(); s.lastKey = ''; await runSearch(ctx, s, { reset: true }); },
    'resources.retry': async (ctx) => { const s = getS(); s.lastKey = ''; await runSearch(ctx, s, { reset: true }); },
    'resources.loadMore': async (ctx) => {
      const s = getS(); if (s.loading || s.loadingMore || s.favOnly) return;
      s.loadingMore = true; ctx.rerender();
      const my = resReq;
      try {
        const res = await api.call('resources.search', buildParams(s, s.items.length));
        if (my !== resReq) return;
        const more = Array.isArray(res?.hits) ? res.hits : [];
        const seen = new Set(s.items.map((x) => x.key || `${x.source}:${x.projectId}`));
        for (const h of more) { const k = h.key || `${h.source}:${h.projectId}`; if (!seen.has(k)) { s.items.push(h); seen.add(k); } }
        s.total = Number(res?.total) || s.total;
        if (res?.needsKey) { s.needsKey = true; s.notice = res.notice || s.notice; }
        s.loadingMore = false;
        if (state.route === 'resources') ctx.rerender();
      } catch (err) { s.loadingMore = false; if (state.route === 'resources') ctx.rerender(); ctx.toast('error', err?.message || String(err)); }
    },
    'resources.openUrl': async (ctx) => {
      let text = '';
      try { const res = await api.call('system.clipboardRead', {}); text = String(res?.text || '').trim(); } catch { /* clipboard unavailable */ }
      if (!text || !/^https?:\/\//i.test(text)) { ctx.openLayer('url-import', { url: text && text.length < 500 ? text : '', error: '' }); return; }
      await resolveAndOpen(ctx, text, false);
    },
    'resources.pasteUrl': async (ctx) => {
      try { const res = await api.call('system.clipboardRead', {}); if (state.layer?.name === 'url-import') { state.layer.data.url = String(res?.text || '').trim(); state.layer.data.error = ''; ctx.renderLayer(); setTimeout(() => document.querySelector('[data-focus="res-url-input"]')?.focus(), 30); } }
      catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'resources.resolveUrlInput': async (ctx) => {
      const input = document.getElementById('res-url-input'); const url = input ? input.value.trim() : '';
      if (state.layer?.name === 'url-import') state.layer.data.url = url;
      await resolveAndOpen(ctx, url, true);
    },
    'resources.gotoKey': (ctx) => { ctx.closeLayer(); state.focusAfter = '[data-focus="set-cf-key"]'; ctx.navigate('settings'); },
    'fav.toggle': async (ctx, el) => {
      const key = el.dataset.key; if (!key) return; el.disabled = true;
      try {
        const res = await api.call('resources.toggleFavorite', { key });
        ctx.setFavorites(Array.isArray(res?.favorites) ? res.favorites : (state.boot.favorites || []).filter((k) => k !== key));
        ctx.toast('success', res?.isFavorite ? t('toast.favorited') : t('toast.unfavorited'));
        ctx.rerender();
        if (state.layer) ctx.renderLayer();
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
    },
    'resource.pickVersion': (ctx, el) => { const d = state.layer?.data; if (!d) return; d.selectedVersionId = el.dataset.id || ''; d.planError = ''; d.plan = null; d.phase = 'detail'; ctx.renderLayer(); },
    'resource.retryDetail': (ctx) => { const d = state.layer?.data; if (d) loadDetail(ctx, d); },
    'resource.confirmVersion': async (ctx, el) => {
      const d = state.layer?.data; if (!d?.project) return;
      const version = (d.versions || []).find((v) => v.id === d.selectedVersionId);
      if (!version) { ctx.toast('warning', t('res.pickVersionFirst')); return; }
      if (d.projectType === 'modpack' || d.project?.projectType === 'modpack') {
        el.disabled = true;
        try {
          const res = await api.call('modpacks.installResource', { source: d.source, projectId: d.project.projectId, versionId: version.id, projectType: 'modpack' });
          ctx.toast('success', t('toast.packImporting') + (res?.message ? ` · ${res.message}` : ''));
          ctx.closeLayer(); ctx.openLayer('tasks', {});
        } catch (err) { el.disabled = false; d.planError = err?.message || String(err); ctx.toast('error', d.planError); ctx.renderLayer(); }
        return;
      }
      const instanceId = d.instanceId;
      if (!instanceId) { ctx.toast('warning', t('res.needInstanceShort')); return; }
      d.planning = true; d.planError = ''; ctx.renderLayer();
      try {
        const plan = await api.call('resources.plan', { source: d.source, projectId: d.project.projectId, versionId: version.id, projectType: d.project.projectType || d.projectType, instanceId });
        if (state.layer?.data !== d) return;
        d.planning = false; d.plan = plan; d.phase = 'plan';
        ctx.renderLayer();
        const body = document.querySelector('#layer-root .layer-body'); if (body) body.scrollTop = 0;
      } catch (err) { d.planning = false; d.planError = err?.message || String(err); ctx.toast('error', d.planError); ctx.renderLayer(); }
    },
    'resource.planBack': (ctx) => { const d = state.layer?.data; if (!d) return; d.phase = 'detail'; d.plan = null; d.planError = ''; ctx.renderLayer(); },
    'resource.goInstances': async (ctx) => {
      ctx.closeLayer();
      await ctx.navigate('instances');
      try { ACTIONS['instance.newWizard']?.(ctx, document.createElement('button'), {}); } catch (err) { console.error('[resource.goInstances]', err); }
    },
    'resource.installPlan': async (ctx, el) => {
      const d = state.layer?.data; const plan = d?.plan; if (!d || !plan) return;
      const instanceId = d.instanceId;
      if (!instanceId) { ctx.toast('warning', t('res.needInstanceShort')); return; }
      const chosenOpt = new Set(Array.from(document.querySelectorAll('#layer-root input[data-plan-opt]:checked')).map((b) => b.dataset.planOpt));
      const items = [...(plan.items || []), ...(plan.optional || []).filter((it) => chosenOpt.has(it.key))];
      if (!items.length) { ctx.toast('warning', t('res.nothingToInstall')); return; }
      el.disabled = true;
      try {
        const res = await api.call('resources.install', { instanceId, items, ...(d.projectType === 'world' ? {title: d.project.name} : {}) });
        ctx.toast('success', t('toast.installQueued', { count: res?.count ?? items.length }));
        ctx.closeLayer(); ctx.openLayer('tasks', {});
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); ctx.renderLayer(); }
    },
  },

  inputs: {
    'resources.search': (ctx, el) => {
      const s = getS(); s.query = el.value;
      clearTimeout(resTimer);
      resTimer = setTimeout(() => { if (state.route === 'resources') { const cur = getS(); cur.favOnly = false; cur.lastKey = ''; runSearch(ctx, cur, { reset: true }); } }, 400);
    },
    'urlImport.input': (ctx, el) => { if (state.layer?.name === 'url-import') state.layer.data.url = el.value; },
  },

  changes: {
    'resources.sort': async (ctx, el) => { const s = getS(); s.sort = el.value || 'relevance'; s.lastKey = ''; await runSearch(ctx, s, { reset: true }); },
    'resources.gameVersion': async (ctx, el) => { const s = getS(); s.gameVersion = el.value.trim(); s.lastKey = ''; await runSearch(ctx, s, { reset: true }); },
    'resources.loader': async (ctx, el) => { const s = getS(); s.loader = el.value || ''; s.lastKey = ''; await runSearch(ctx, s, { reset: true }); },
    'resources.bind': async (ctx, el) => {
      const s = getS(); s.bindInstance = !!el.checked; s.ctxAppliedKey = ''; s.lastKey = '';
      if (s.bindInstance) { const key = `${ctx.pickInstance(s)}:${s.projectType}`; s.ctxAppliedKey = ''; }
      await runSearch(ctx, s, { reset: true });
    },
    'resources.instance': async (ctx, el) => {
      const s = getS(); s.instanceId = el.value || ''; s.ctxAppliedKey = ''; s.lastKey = ''; await runSearch(ctx, s, { reset: true });
    },
  },

  layers: { 'resource-detail': DETAIL_LAYER, 'url-import': URL_LAYER },
};

export default PAGE;
