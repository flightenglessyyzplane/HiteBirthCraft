// Instances — list, filters, new-instance wizard and the instance detail
// drawer (overview, components, launch settings).
import { api } from '../api.js';
import { state, ui, normalizeInstance } from '../store.js';
import { t } from '../i18n.js';
import * as U from '../ui.js';

const EMOJIS = ['📦', '🌿', '⚔️', '🏰', '🌌', '🔥', '🌸', '💎', '🧪', '🐉', '🏝️', '⛏️', '🌊', '🍀', '🛠️', '🎮'];

/* ============================================================ helpers */
function upsertInstance(instance) {
  if (!instance?.id) return;
  const list = state.boot.instances;
  const i = list.findIndex((x) => x.id === instance.id);
  if (i >= 0) list[i] = normalizeInstance({ ...list[i], ...instance });
  else list.push(normalizeInstance(instance));
  ensureActive();
}
function ensureActive() {
  const ids = state.boot.instances.map((x) => x.id);
  if (!state.boot.activeInstanceId || !ids.includes(state.boot.activeInstanceId)) state.boot.activeInstanceId = ids[0] || '';
}
function rerenderIf(ctx, routes) {
  ctx.renderShell();
  if (!routes || routes.includes(state.route)) ctx.renderMain();
}

/* ============================================================ wizard */
export function isDirectMinecraftPath(value) {
  const clean = String(value || '').trim().replace(/[\\/]+$/, '');
  return /(?:^|[\\/])\.minecraft$/i.test(clean);
}
export function chosenMinecraftDir(value) {
  const clean = String(value || '').trim().replace(/[\\/]+$/, '');
  if (!clean) return '';
  return isDirectMinecraftPath(clean) ? clean : `${clean}\\.minecraft`;
}
function wizardDefaults(preset = {}) {
  return {
    step: preset.versionId ? 1 : 0, name: '', icon: '📦', category: '', favorite: false,
    customDirEnabled: !!preset.customDirEnabled, parentDir: preset.parentDir || '',
    versionsTypeFilter: 'release', versionQuery: '', versions: null, versionsTotal: 0,
    versionsLoading: false, versionsError: '', versionsLatest: null,
    selectedVersion: preset.versionId || '', selectedVersionType: preset.versionType || 'release',
    loaderType: 'vanilla', loaderVersion: '', loaderVersions: null, loaderLoading: false, loaderError: '',
    creating: false, error: '',
  };
}

function openWizard(ctx, preset = {}) {
  const w = wizardDefaults(preset);
  w.name = `${t(preset.customDirEnabled ? 'wizard.customDefaultName' : 'wizard.defaultName')} ${(state.boot.instances || []).length + 1}`;
  state.ui.wizard = w;
  ctx.openLayer('new-instance', {});
  loadWizardVersions(ctx);
}

let wizardReq = 0;
async function loadWizardVersions(ctx) {
  const w = ui('wizard'); const my = ++wizardReq;
  w.versionsLoading = true; w.versionsError = '';
  if (state.layer?.name === 'new-instance') ctx.renderLayer();
  try {
    const params = { type: w.versionsTypeFilter, limit: 40, offset: 0 };
    if (w.versionQuery.trim()) params.query = w.versionQuery.trim();
    const res = await api.call('versions.list', params);
    if (my !== wizardReq) return;
    w.versions = Array.isArray(res?.versions) ? res.versions : [];
    w.versionsTotal = Number(res?.total) || w.versions.length;
    w.versionsLatest = res?.latest || null;
    w.versionsLoading = false;
    if (state.layer?.name === 'new-instance') ctx.renderLayer();
  } catch (err) {
    if (my !== wizardReq) return;
    w.versionsLoading = false; w.versionsError = err?.message || String(err);
    if (state.layer?.name === 'new-instance') ctx.renderLayer();
  }
}

let loaderReq = 0;
async function loadWizardLoaders(ctx) {
  const w = ui('wizard'); const my = ++loaderReq;
  if (w.loaderType === 'vanilla') { w.loaderVersions = null; w.loaderVersion = ''; return; }
  w.loaderLoading = true; w.loaderError = ''; w.loaderVersions = null; w.loaderVersion = '';
  if (state.layer?.name === 'new-instance') ctx.renderLayer();
  try {
    const res = await api.call('versions.loaders', { mcVersion: w.selectedVersion, loader: w.loaderType });
    if (my !== loaderReq) return;
    w.loaderVersions = Array.isArray(res?.versions) ? res.versions : [];
    const stable = w.loaderVersions.find((v) => v.stable) || w.loaderVersions[0];
    w.loaderVersion = stable ? stable.version : '';
    w.loaderLoading = false;
    if (state.layer?.name === 'new-instance') ctx.renderLayer();
  } catch (err) {
    if (my !== loaderReq) return;
    w.loaderLoading = false; w.loaderError = err?.message || String(err);
    if (state.layer?.name === 'new-instance') ctx.renderLayer();
  }
}

function loaderAvailable(ctx) {
  const list = state.boot.availableLoaders || [];
  return list.includes('vanilla') ? list : ['vanilla', ...list];
}

function wizardStepsHtml(step) {
  const labels = [t('wizard.step.basics'), t('wizard.step.version'), t('wizard.step.loader'), t('wizard.step.confirm')];
  return `<div class="wizard-steps">${labels.map((l, i) => `<div class="wstep ${i === step ? 'active' : i < step ? 'done' : ''}"><span class="wn">${i < step ? U.icon('check') : i + 1}</span><span class="wl">${U.esc(l)}</span></div>`).join('')}</div>`;
}

function wizardBody(ctx) {
  const w = ui('wizard');
  const lang = state.lang;
  if (w.step === 0) {
    const cats = Array.from(new Set((state.boot.instances || []).map((x) => x.category).filter(Boolean)));
    return `<div class="wizard-panel">
      ${w.error ? `<div class="error-box mb-12">${U.icon('alert')}<div>${U.esc(w.error)}</div></div>` : ''}
      <div class="field mb-16"><label class="label" for="wz-name">${U.esc(t('wizard.name'))} <span class="opt">${U.esc(t('wizard.nameHint'))}</span></label>
        <input class="input" id="wz-name" type="text" maxlength="48" data-focus="wz-name" data-input="wizard.name" value="${U.esc(w.name)}" placeholder="${U.esc(t('wizard.namePlaceholder'))}"></div>
      <div class="field mb-16"><span class="label">${U.esc(t('wizard.icon'))}</span>
        <div class="row gap-12 wrap"><div class="emoji-av lg" id="wz-icon-preview">${U.esc(w.icon || '📦')}</div><div class="emoji-picks">${EMOJIS.map((e) => `<button type="button" class="emoji-pick ${w.icon === e ? 'active' : ''}" data-action="wizard.pickEmoji" data-emoji="${e}" aria-label="${e}">${e}</button>`).join('')}</div></div></div>
      <div class="form-grid">
        <div class="field"><label class="label" for="wz-cat">${U.esc(t('wizard.category'))} <span class="opt">${U.esc(t('common.optional'))}</span></label>
          <input class="input" id="wz-cat" type="text" list="wz-cat-list" maxlength="24" data-focus="wz-cat" data-input="wizard.category" value="${U.esc(w.category)}" placeholder="${U.esc(t('wizard.categoryPlaceholder'))}"><datalist id="wz-cat-list">${cats.map((c) => `<option value="${U.esc(c)}"></option>`).join('')}</datalist></div>
        <div class="field"><span class="label">${U.esc(t('wizard.favorite'))}</span><div class="row" style="height:38px"><label class="check"><input type="checkbox" data-change="wizard.favorite" ${w.favorite ? 'checked' : ''}><span>${U.esc(t('wizard.favoriteHint'))}</span></label></div></div>
      </div>
      <div class="field mt-16">
        <span class="label">${U.icon('folder')} ${U.esc(t('wizard.gameDir'))}</span>
        <label class="check"><input type="checkbox" data-change="wizard.customDirEnabled" ${w.customDirEnabled ? 'checked' : ''}><span>${U.esc(t('wizard.customDirEnable'))}</span></label>
        ${w.customDirEnabled ? `<div class="row gap-8 mt-12 wrap"><input class="input mono grow" id="wz-parent-dir" type="text" data-focus="wz-parent-dir" data-input="wizard.parentDir" value="${U.esc(w.parentDir || '')}" placeholder="${U.esc(t('wizard.parentDirPlaceholder'))}" spellcheck="false" autocomplete="off"><button type="button" class="btn" data-action="wizard.chooseParentDir">${U.icon('folder')}${U.esc(t('common.browse'))}</button></div>
          <div class="hint mt-8">${U.esc(t('wizard.customDirHint'))}</div>
          <div class="path-box mt-8"><span class="grow" data-wizard-dir-preview>${U.esc(chosenMinecraftDir(w.parentDir) || t('wizard.parentDirNotChosen'))}</span></div>
          <div class="info-box mt-8">${U.icon('shield')}<div>${U.esc(t('wizard.savesIndependent'))}</div></div>`
          : `<div class="hint mt-8">${U.esc(t('wizard.defaultDirHint'))}</div>`}
      </div>
    </div>`;
  }
  if (w.step === 1) {
    const types = [{ value: 'release', label: t('vtype.release') }, { value: 'snapshot', label: t('vtype.snapshot') }, { value: 'all', label: t('wizard.allVersions') }];
    let list;
    if (w.versionsLoading && !w.versions) list = `<div style="display:flex;flex-direction:column;gap:8px">${Array.from({ length: 6 }).map(() => `<div class="row gap-12" style="padding:9px 12px"><span class="skeleton" style="width:17px;height:17px;border-radius:50%"></span><span class="skeleton" style="width:140px;height:16px"></span><span class="skeleton" style="width:60px;height:18px;border-radius:6px"></span></div>`).join('')}</div>`;
    else if (w.versionsError) list = U.errorState(w.versionsError, 'wizard.retryVersions');
    else if (!w.versions || !w.versions.length) list = U.emptyState({ iconName: 'search', title: t('versions.emptyTitle'), text: t('versions.emptyText'), compact: true });
    else list = w.versions.map((v) => {
      const selected = v.id === w.selectedVersion;
      const latest = w.versionsLatest && (w.versionsLatest.release === v.id || w.versionsLatest.snapshot === v.id);
      return `<button type="button" class="pick-row ${selected ? 'active' : ''}" data-action="wizard.pickVersion" data-id="${U.esc(v.id)}" data-type="${U.esc(v.type || 'release')}">
        <span class="radio"></span><span class="pr-main"><span class="pr-title">${U.esc(v.id)} ${U.versionTypeBadge(v.type)}${latest ? `<span class="badge accent">${U.esc(t('versions.latest'))}</span>` : ''}</span><span class="pr-sub">${U.esc(v.releaseTime ? U.fmtDate(v.releaseTime, lang) : '—')}</span></span>
        ${selected ? U.icon('check') : ''}</button>`;
    }).join('');
    return `<div class="wizard-panel">
      ${w.error ? `<div class="error-box mb-12">${U.icon('alert')}<div>${U.esc(w.error)}</div></div>` : ''}
      <div class="wizard-meta">
        ${U.segmented(types, w.versionsTypeFilter, 'wizard.versionsType', { small: true })}
        <div class="searchbox" style="max-width:260px">${U.icon('search')}<input class="input" type="search" autocomplete="off" spellcheck="false" data-focus="wz-version-search" data-input="wizard.versionQuery" placeholder="${U.esc(t('versions.searchPlaceholder'))}" value="${U.esc(w.versionQuery)}"></div>
      </div>
      <div class="pick-list" style="max-height:292px">${list}</div>
      <div class="row between mt-12 wrap"><span class="tiny faint">${w.versions ? U.esc(t('wizard.versionsShown', { shown: w.versions.length, total: w.versionsTotal || w.versions.length })) : ''}</span>${w.versionsLoading && w.versions ? `<span class="row gap-4 tiny faint"><span class="spinner"></span>${U.esc(t('common.loading'))}</span>` : ''}</div>
      ${w.selectedVersion ? `<div class="info-box accent mt-12">${U.icon('check-circle')}<div>${U.esc(t('wizard.selectedVersion', { version: w.selectedVersion, type: U.instanceTypeLabel(w.selectedVersionType) }))}</div></div>` : ''}
    </div>`;
  }
  if (w.step === 2) {
    const loaders = loaderAvailable(ctx);
    const cards = loaders.map((type) => `<button type="button" class="loader-card ${w.loaderType === type ? 'active' : ''}" data-action="wizard.pickLoader" data-type="${U.esc(type)}" style="${U.loaderStyle(type)}">
        <span class="lc-ico">${U.esc(U.loaderAbbr(type))}</span><span class="grow"><span class="lc-name">${U.esc(U.loaderLabel(type))}</span><span class="lc-desc" style="display:block">${U.esc(U.loaderDesc(type) || t('loader.genericDesc'))}</span></span>${w.loaderType === type ? U.icon('check-circle') : ''}</button>`).join('');
    let extra = '';
    if (w.loaderType !== 'vanilla') {
      if (w.loaderLoading) extra = `<div class="row gap-8 muted small"><span class="spinner"></span>${U.esc(t('wizard.loadingLoaders'))}</div>`;
      else if (w.loaderError) extra = U.errorState(w.loaderError, 'wizard.retryLoaders');
      else if (w.loaderVersions && w.loaderVersions.length) extra = `<div class="field"><label class="label" for="wz-loader-ver">${U.esc(t('wizard.loaderVersion'))} <span class="opt">${U.esc(t('wizard.loaderVersionHint'))}</span></label>
          <select class="select" id="wz-loader-ver" data-focus="wz-loader-ver" data-change="wizard.loaderVersion">${w.loaderVersions.map((v) => `<option value="${U.esc(v.version)}" ${v.version === w.loaderVersion ? 'selected' : ''}>${U.esc(v.label || v.version)}${v.stable ? ' · ' + U.esc(t('wizard.stable')) : ''}</option>`).join('')}</select>
          <span class="hint">${U.esc(t('wizard.loaderVersionNote', { loader: U.loaderLabel(w.loaderType), version: w.selectedVersion }))}</span></div>`;
      else if (w.loaderVersions) extra = `<div class="warn-box">${U.icon('alert')}<div>${U.esc(t('wizard.noLoaderVersions', { loader: U.loaderLabel(w.loaderType), version: w.selectedVersion }))} <button class="link-btn" data-action="wizard.pickLoader" data-type="vanilla">${U.esc(t('wizard.chooseVanilla'))}</button></div></div>`;
    } else {
      extra = `<div class="info-box">${U.icon('info')}<div>${U.esc(t('wizard.vanillaNote'))}</div></div>`;
    }
    return `<div class="wizard-panel">
      ${w.error ? `<div class="error-box mb-12">${U.icon('alert')}<div>${U.esc(w.error)}</div></div>` : ''}
      <div class="loader-grid">${cards}</div>
      ${extra}
    </div>`;
  }
  // step 3 confirm
  const loaderText = w.loaderType === 'vanilla' ? 'Vanilla' : `${U.loaderLabel(w.loaderType)} ${w.loaderVersion}`;
  return `<div class="wizard-panel">
    ${w.error ? `<div class="error-box mb-12">${U.icon('alert')}<div>${U.esc(w.error)}</div></div>` : ''}
    <div class="summary-list">
      <div class="summary-row"><span class="sr-k">${U.icon('edit')}${U.esc(t('wizard.summary.name'))}</span><span class="sr-v">${U.esc(w.icon || '📦')} ${U.esc(w.name.trim())}</span></div>
      <div class="summary-row"><span class="sr-k">${U.icon('layers')}${U.esc(t('wizard.summary.version'))}</span><span class="sr-v">${U.esc(w.selectedVersion)} ${U.versionTypeBadge(w.selectedVersionType)}</span></div>
      <div class="summary-row"><span class="sr-k">${U.icon('puzzle')}${U.esc(t('wizard.summary.loader'))}</span><span class="sr-v">${U.esc(loaderText)}</span></div>
      <div class="summary-row"><span class="sr-k">${U.icon('folder')}${U.esc(t('wizard.summary.gameDir'))}</span><span class="sr-v">${U.esc(w.customDirEnabled ? chosenMinecraftDir(w.parentDir) : t('wizard.summary.defaultGameDir'))}${w.customDirEnabled ? ' · ' + U.esc(t('wizard.savesIsolatedBadge')) : ''}</span></div>
      <div class="summary-row"><span class="sr-k">${U.icon('tag')}${U.esc(t('wizard.summary.category'))}</span><span class="sr-v">${U.esc(w.category.trim() || '—')}</span></div>
      <div class="summary-row"><span class="sr-k">${U.icon('star')}${U.esc(t('wizard.summary.favorite'))}</span><span class="sr-v">${U.esc(w.favorite ? t('common.yes') : t('common.no'))}</span></div>
    </div>
    <div class="info-box mt-16">${U.icon('download')}<div>${U.esc(t('wizard.confirmNote'))}</div></div>
  </div>`;
}

const WIZARD_LAYER = {
  render(ctx) {
    const w = ui('wizard');
    let footLeft = '', footRight = '';
    if (w.step > 0) footLeft = `<button class="btn ghost" data-action="wizard.back" data-focus="wz-back">${U.icon('chevron-left')}${U.esc(t('wizard.back'))}</button>`;
    footRight += `<button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button>`;
    let nextDisabled = '', nextLabel = t('wizard.next'), nextAction = 'wizard.next';
    if (w.step === 1) nextDisabled = (!w.selectedVersion || w.versionsLoading) ? 'disabled' : '';
    if (w.step === 2) { nextDisabled = (w.loaderLoading || (w.loaderType !== 'vanilla' && !w.loaderVersion)) ? 'disabled' : ''; nextAction = 'wizard.toConfirm'; }
    if (w.step === 3) { nextAction = 'wizard.create'; nextLabel = t('wizard.create'); }
    footRight += `<button class="btn primary ${w.creating ? 'loading' : ''}" data-action="${nextAction}" ${nextDisabled} data-focus="wz-next">${U.icon(w.step === 3 ? 'plus' : w.step === 0 ? 'arrow-right' : 'chevron-right')}${U.esc(w.creating ? t('wizard.creating') : nextLabel)}</button>`;
    return `<div class="modal wide" role="dialog" aria-modal="true" aria-label="${U.esc(t('wizard.title'))}">
      <div class="layer-head"><div class="layer-titles"><h2>${U.icon('sparkles')} ${U.esc(t('wizard.title'))}</h2><div class="layer-sub">${U.esc(t('wizard.sub'))}</div></div><button class="icon-btn layer-x" data-action="layer.close" aria-label="${U.esc(t('common.close'))}">${U.icon('x')}</button></div>
      <div class="layer-body">${wizardStepsHtml(w.step)}${wizardBody(ctx)}</div>
      <div class="layer-foot"><div class="foot-left">${footLeft}</div>${footRight}</div>
    </div>`;
  },
};

/* ======================================================== instance detail */
function detailDataDefaults(id, tab = 'overview') {
  return {
    id, tab, components: null, loaders: [], componentsLoading: false, componentsError: '',
    compType: '', compVersion: '', compVersions: null, compVersionsLoading: false, compVersionsError: '', compTaskId: '',
  };
}

/** Layers can be opened by other pages (home, command palette) with just { id, tab }. */
function ensureDetailData(d) {
  const defs = detailDataDefaults(d.id || '', d.tab || 'overview');
  for (const k of Object.keys(defs)) if (d[k] === undefined) d[k] = defs[k];
  if (!['overview', 'components', 'launch'].includes(d.tab)) d.tab = 'overview';
  return d;
}

function openInstanceDetail(ctx, id, tab = 'overview') {
  const inst = ctx.instanceById(id);
  if (!inst) { ctx.toast('warning', t('toast.instanceMissing')); return; }
  state.ui.instances = state.ui.instances || {};
  const prev = state.ui.instances;
  state.layer = { name: 'instance-detail', data: detailDataDefaults(id, tab) };
  ctx.renderLayer();
}

let compReq = 0;
async function loadComponents(ctx) {
  const d = state.layer?.name === 'instance-detail' ? state.layer.data : null;
  if (!d) return;
  const my = ++compReq;
  d.componentsLoading = true; d.componentsError = '';
  ctx.renderLayer();
  try {
    const res = await api.call('instances.components', { id: d.id });
    if (my !== compReq || state.layer?.name !== 'instance-detail' || state.layer.data !== d) return;
    d.components = Array.isArray(res?.components) ? res.components : [];
    d.loaders = Array.isArray(res?.loaders) ? res.loaders : [];
    const inst = ctx.instanceById(d.id);
    if (inst && d.components) {
      inst.components = d.components;
      const vanilla = d.components.find((c) => c.type === 'vanilla');
      inst.versionId = d.components.find((c) => c.type !== 'vanilla')?.mcVersion || inst.versionId || vanilla?.version || inst.versionId;
    }
    d.componentsLoading = false;
    if (state.layer?.name === 'instance-detail' && state.layer.data === d) ctx.renderLayer();
  } catch (err) {
    if (my !== compReq || state.layer?.name !== 'instance-detail' || state.layer.data !== d) return;
    d.componentsLoading = false; d.componentsError = err?.message || String(err);
    ctx.renderLayer();
  }
}

let compVerReq = 0;
async function loadCompVersions(ctx) {
  const d = state.layer?.name === 'instance-detail' ? state.layer.data : null; if (!d) return;
  const type = d.compType; if (!type) { d.compVersions = null; d.compVersion = ''; return; }
  const inst = ctx.instanceById(d.id); if (!inst) return;
  const my = ++compVerReq;
  d.compVersionsLoading = true; d.compVersionsError = ''; d.compVersions = null; d.compVersion = '';
  ctx.renderLayer();
  try {
    const res = await api.call('versions.loaders', { mcVersion: inst.versionId, loader: type });
    if (my !== compVerReq || state.layer?.data !== d) return;
    d.compVersions = Array.isArray(res?.versions) ? res.versions : [];
    d.compVersion = (d.compVersions.find((v) => v.stable) || d.compVersions[0])?.version || '';
    d.compVersionsLoading = false;
    if (state.layer?.data === d) ctx.renderLayer();
  } catch (err) {
    if (my !== compVerReq || state.layer?.data !== d) return;
    d.compVersionsLoading = false; d.compVersionsError = err?.message || String(err);
    ctx.renderLayer();
  }
}

function componentRowHtml(ctx, c, inst) {
  const removable = c.canRemove !== undefined ? c.canRemove : c.removable;
  const statusCls = c.status === 'ready' ? 'green' : c.status === 'installing' ? 'amber' : 'red';
  return `<div class="component-row ${c.type === 'vanilla' ? 'vanilla' : ''}">
    <span class="cr-ico" style="${c.type === 'vanilla' ? '' : U.loaderStyle(c.type)}">${U.esc(U.loaderAbbr(c.type))}</span>
    <div class="grow"><div class="cr-name">${U.esc(c.name || U.loaderLabel(c.type))} <span class="badge">${U.esc(c.version || '—')}</span>${c.updateAvailable ? `<span class="badge gold">${U.icon('arrow-up')}${U.esc(t('components.updateTo', { v: c.updateAvailable }))}</span>` : ''}</div>
      <div class="cr-sub">${U.esc(c.versionId || '')}${c.installedAt ? ` · ${U.esc(U.fmtDate(c.installedAt, state.lang))}` : ''}</div></div>
    <span class="badge ${statusCls}">${U.esc(t('comp.status.' + (c.status || 'ready')))}</span>
    ${removable ? `<button class="icon-btn sm danger" data-action="inst.removeComponent" data-type="${U.esc(c.type)}" title="${U.esc(t('components.remove'))}">${U.icon('trash')}</button>` : `<span class="tiny faint" title="${U.esc(t('components.notRemovable'))}">${U.esc(t('components.base'))}</span>`}
  </div>`;
}

function overviewTab(ctx, d, inst) {
  const lang = state.lang;
  const account = (state.boot.accounts || []).find((a) => a.id === inst.authProfileId);
  const globalAcc = (state.boot.accounts || []).find((a) => a.id === state.boot.activeAccountId);
  const memText = (inst.memoryMinMb != null || inst.memoryMaxMb != null) ? `${inst.memoryMinMb ?? 'auto'} – ${inst.memoryMaxMb ?? 'auto'} MB` : t('inst.inheritGlobal');
  const javaText = inst.javaPath ? inst.javaPath.split(/[\\/]/).pop() : t('inst.inheritGlobal');
  const authText = inst.authProfileId ? `${account?.name || inst.authProfileId}${inst.authLocked ? ' · ' + t('inst.locked') : ''}` : `${t('inst.inheritGlobal')} (${globalAcc?.name || '—'})`;
  const kv = (k, v) => `<div class="kv"><div class="k">${U.esc(k)}</div><div class="v">${U.esc(v)}</div></div>`;
  return `
    <div class="row wrap gap-8">
      ${inst.playing
        ? `<button class="btn danger solid" data-action="inst.stop" data-id="${U.esc(inst.id)}">${U.icon('stop')}${U.esc(t('home.stop'))}</button>`
        : `<button class="btn primary ${inst.installing ? 'disabled' : ''}" data-action="inst.launch" data-id="${U.esc(inst.id)}">${U.icon('play')}${U.esc(t('home.launch'))}</button>`}
      <button class="btn" data-action="inst.repair" data-id="${U.esc(inst.id)}">${U.icon('wrench')}${U.esc(t('inst.repair'))}</button>
      <button class="btn" data-action="inst.folder" data-id="${U.esc(inst.id)}">${U.icon('folder')}${U.esc(t('inst.openFolder'))}</button>
      <button class="btn" data-action="inst.duplicate" data-id="${U.esc(inst.id)}">${U.icon('copy')}${U.esc(t('inst.duplicate'))}</button>
      <button class="btn" data-action="inst.tab" data-tab="launch" data-id="${U.esc(inst.id)}">${U.icon('sliders')}${U.esc(t('inst.tab.launch'))}</button>
      <button class="btn danger" data-action="inst.deleteAsk" data-id="${U.esc(inst.id)}">${U.icon('trash')}${U.esc(t('inst.delete'))}</button>
    </div>
    ${inst.installing ? `<div class="warn-box mt-12">${U.icon('download')}<div>${U.esc(t('inst.installingNote'))}</div></div>` : ''}
    <div class="detail-section"><h4>${U.esc(t('inst.overview'))}</h4>
      <div class="kv-grid">
        ${kv(t('inst.field.version'), `${inst.versionId || '—'} (${U.instanceTypeLabel(inst.versionType)})`)}
        ${kv(t('inst.field.loader'), U.loaderText(inst.loader))}
        ${kv(t('inst.field.loaderVersionId'), inst.loaderVersionId || '—')}
        ${kv(t('inst.field.category'), inst.category || '—')}
        ${kv(t('inst.field.tags'), (inst.tags || []).join(', ') || '—')}
        ${kv(t('inst.field.lastPlayed'), inst.lastPlayed ? U.fmtRelative(inst.lastPlayed, lang) : t('home.neverPlayed'))}
        ${kv(t('inst.field.createdAt'), inst.createdAt ? U.fmtDate(inst.createdAt, lang) : '—')}
        ${kv(t('inst.field.updatedAt'), inst.updatedAt ? U.fmtDate(inst.updatedAt, lang) : '—')}
        ${kv(t('inst.field.mods'), `${inst.modCount ?? 0} / ${inst.enabledModCount ?? 0} ${t('inst.enabledShort')}`)}
        ${kv(t('inst.field.quickJoin'), inst.quickJoin || '—')}
        ${kv(t('inst.field.memory'), memText)}
        ${kv(t('inst.field.java'), javaText)}
        ${kv(t('inst.field.auth'), authText)}
        ${kv(t('inst.field.favoriteLocked'), `${inst.favorite ? t('common.yes') : t('common.no')} / ${inst.locked ? t('inst.locked') : t('inst.unlocked')}`)}
      </div></div>
    <div class="detail-section"><h4>${U.esc(t('inst.gameDir'))}</h4>
      <div class="path-box"><span class="grow">${U.esc(inst.gameDir || '—')}</span><button class="icon-btn sm" data-action="inst.copyPath" data-path="${U.esc(inst.gameDir || '')}" title="${U.esc(t('common.copy'))}">${U.icon('copy')}</button></div></div>
    <div class="detail-section"><h4>${U.esc(t('inst.componentsSummary'))}</h4>
      ${d.componentsLoading && !d.components ? `<div class="row gap-8 muted small"><span class="spinner"></span>${U.esc(t('common.loading'))}</div>` : ''}
      ${d.componentsError ? U.errorState(d.componentsError, 'inst.loadComponents') : ''}
      ${d.components ? (d.components.length ? d.components.map((c) => `<div class="row gap-8 small" style="padding:5px 0"><span class="badge">${U.esc(U.loaderLabel(c.type))}</span><span class="grow ellipsis">${U.esc(c.name || '')} ${U.esc(c.version || '')}</span><span class="badge ${c.status === 'ready' ? 'green' : c.status === 'broken' ? 'red' : 'amber'}">${U.esc(t('comp.status.' + (c.status || 'ready')))}</span></div>`).join('') : `<span class="faint small">${U.esc(t('components.empty'))}</span>`) : ''}
    </div>`;
}

function componentsTab(ctx, d, inst) {
  const comps = d.components || [];
  const loaderOptions = loaderAvailable(ctx).filter((x) => x !== 'vanilla');
  const task = d.compTaskId ? (state.boot.tasks || []).find((x) => x.id === d.compTaskId) : null;
  const taskRunning = task && ['running', 'queued', 'paused'].includes(task.status);
  return `
    <div class="info-box mb-12">${U.icon('info')}<div>${U.esc(t('components.intro'))}</div></div>
    ${d.componentsLoading && !d.components ? `<div class="row gap-8 muted small" style="padding:12px 0"><span class="spinner"></span>${U.esc(t('common.loading'))}</div>` : ''}
    ${d.componentsError ? U.errorState(d.componentsError, 'inst.loadComponents') : ''}
    ${d.components ? (comps.length ? comps.map((c) => componentRowHtml(ctx, c, inst)).join('') : U.emptyState({ iconName: 'puzzle', title: t('components.empty'), compact: true })) : ''}
    ${task ? `<div class="sub-card mt-12"><div class="row between gap-8"><span class="small strong ellipsis">${U.esc(task.title || d.compType)}</span><span class="badge ${task.status === 'completed' ? 'green' : task.status === 'failed' ? 'red' : 'amber'}">${U.esc(U.taskStatusLabel(task.status))}</span></div>
      <div class="progress thin mt-8 ${task.indeterminate ? 'indeterminate' : ''}"><i style="${task.indeterminate ? '' : `width:${U.percent(task.progress)}%`}"></i></div>
      ${task.error ? `<div class="hint err mt-4 break">${U.esc(task.error)}</div>` : ''}</div>` : ''}
    <div class="detail-section"><h4>${U.esc(t('components.addTitle'))}</h4>
      <div class="sub-card">
        <div class="form-grid">
          <div class="field"><label class="label" for="comp-type">${U.esc(t('components.type'))}</label>
            <select class="select" id="comp-type" data-focus="comp-type" data-change="inst.compType">
              <option value="">${U.esc(t('components.chooseType'))}</option>
              ${loaderOptions.map((x) => `<option value="${U.esc(x)}" ${d.compType === x ? 'selected' : ''}>${U.esc(U.loaderLabel(x))}</option>`).join('')}
            </select></div>
          <div class="field"><label class="label" for="comp-ver">${U.esc(t('components.version'))}</label>
            <select class="select" id="comp-ver" data-focus="comp-version" data-change="inst.compVersion" ${(!d.compVersions || d.compVersionsLoading) ? 'disabled' : ''}>
              <option value="">${d.compVersionsLoading ? t('common.loading') : d.compType ? (d.compVersions && d.compVersions.length ? t('components.chooseVersion') : t('components.noVersions')) : t('components.pickTypeFirst')}</option>
              ${(d.compVersions || []).map((v) => `<option value="${U.esc(v.version)}" ${d.compVersion === v.version ? 'selected' : ''}>${U.esc(v.label || v.version)}${v.stable ? ' · ' + U.esc(t('wizard.stable')) : ''}</option>`).join('')}
            </select></div>
        </div>
        ${d.compVersionsLoading ? `<div class="row gap-8 small muted mt-12"><span class="spinner"></span>${U.esc(t('wizard.loadingLoaders'))}</div>` : ''}
        ${d.compVersionsError ? `<div class="mt-12">${U.errorState(d.compVersionsError, 'inst.loadCompVersions')}</div>` : ''}
        <div class="row between mt-12 wrap gap-8">
          <span class="hint">${U.esc(t('components.addNote', { version: inst.versionId }))}</span>
          <button class="btn soft" data-action="inst.installComponent" ${(!d.compType || !d.compVersion || d.compVersionsLoading) ? 'disabled title="' + U.esc(t('components.pickFirst')) + '"' : ''}>${U.icon('download')}${U.esc(t('components.install'))}</button>
        </div>
      </div>
    </div>`;
}

function launchTab(ctx, d, inst) {
  const javas = state.boot.javas || [];
  const accounts = state.boot.accounts || [];
  const globalS = state.settings;
  const replaceRows = Object.entries(inst.replacements || {}).map(([k, v]) => replacementRowHtml(k, v)).join('');
  const win = ['javaw', 'java', ''].includes(inst.javaWindow) ? inst.javaWindow : '';
  return `<div id="instance-form" data-instance-id="${U.esc(inst.id)}">
    <div class="detail-section"><h4>${U.esc(t('inst.launchTab.general'))}</h4>
      <div class="form-grid">
        <div class="field"><label class="label" for="f-name">${U.esc(t('wizard.name'))}</label><input class="input" id="f-name" name="f-name" data-focus="f-name" type="text" maxlength="48" value="${U.esc(inst.name)}"></div>
        <div class="field"><label class="label" for="f-icon">${U.esc(t('wizard.icon'))}</label><input class="input" id="f-icon" name="f-icon" data-focus="f-icon" type="text" maxlength="8" value="${U.esc(inst.icon || '')}"></div>
        <div class="field"><label class="label" for="f-category">${U.esc(t('inst.field.category'))}</label><input class="input" id="f-category" name="f-category" data-focus="f-category" type="text" maxlength="24" value="${U.esc(inst.category || '')}"></div>
        <div class="field"><label class="label" for="f-tags">${U.esc(t('inst.field.tags'))} <span class="opt">${U.esc(t('inst.tagsHint'))}</span></label><input class="input" id="f-tags" name="f-tags" data-focus="f-tags" type="text" value="${U.esc((inst.tags || []).join(', '))}" placeholder="${U.esc(t('inst.tagsPlaceholder'))}"></div>
      </div>
    </div>
    <div class="detail-section"><h4>${U.esc(t('inst.launchTab.memoryJava'))}</h4>
      <div class="hint mb-8">${U.esc(t('inst.inheritHint', { min: globalS.memoryMinMb ?? '—', max: globalS.memoryMaxMb ?? '—' }))}</div>
      <div class="form-grid">
        <div class="field"><label class="label" for="f-mem-min">${U.esc(t('settings.memoryMin'))} <span class="opt">${U.esc(t('inst.blankInherit'))}</span></label><input class="input" id="f-mem-min" name="f-mem-min" data-focus="f-mem-min" type="number" min="128" step="128" value="${inst.memoryMinMb ?? ''}" placeholder="${U.esc(String(globalS.memoryMinMb ?? 512))}"></div>
        <div class="field"><label class="label" for="f-mem-max">${U.esc(t('settings.memoryMax'))} <span class="opt">${U.esc(t('inst.blankInherit'))}</span></label><input class="input" id="f-mem-max" name="f-mem-max" data-focus="f-mem-max" type="number" min="256" step="128" value="${inst.memoryMaxMb ?? ''}" placeholder="${U.esc(String(globalS.memoryMaxMb ?? 4096))}"></div>
        <div class="field span-2"><label class="label" for="f-java">${U.esc(t('inst.field.java'))} <span class="opt">${U.esc(t('inst.blankInherit'))}</span></label>
          <div class="input-group"><input class="input mono" id="f-java" name="f-java" list="inst-java-list" data-focus="f-java" type="text" value="${U.esc(inst.javaPath || '')}" placeholder="${U.esc(t('inst.inheritJavaPlaceholder', { path: globalS.javaPath || t('settings.javaAuto') }))}"><button type="button" class="btn sm" data-action="inst.browseJava">${U.icon('folder')}${U.esc(t('common.browse'))}</button></div>
          <datalist id="inst-java-list">${javas.map((j) => `<option value="${U.esc(j.path)}">${U.esc('Java ' + (j.major || '?') + ' · ' + (j.vendor || ''))}</option>`).join('')}</datalist></div>
        <div class="field"><label class="label" for="f-javaw">${U.esc(t('settings.javaWindow'))}</label>
          <select class="select" id="f-javaw" name="f-javaw" data-focus="f-javaw"><option value="" ${win === '' ? 'selected' : ''}>${U.esc(t('inst.inheritGlobal'))} (${U.esc(globalS.javaWindow || 'javaw')})</option><option value="javaw" ${win === 'javaw' ? 'selected' : ''}>javaw</option><option value="java" ${win === 'java' ? 'selected' : ''}>java</option></select></div>
        <div class="field"><label class="label" for="f-quickjoin">${U.esc(t('inst.field.quickJoin'))} <span class="opt">${U.esc(t('common.optional'))}</span></label><input class="input mono" id="f-quickjoin" name="f-quickjoin" data-focus="f-quickjoin" type="text" value="${U.esc(inst.quickJoin || '')}" placeholder="mc.example.com:25565"></div>
      </div>
    </div>
    <div class="detail-section"><h4>${U.esc(t('inst.launchTab.args'))}</h4>
      <div class="field mb-12"><label class="label" for="f-jvm">${U.esc(t('inst.jvmArgs'))} <span class="opt">${U.esc(t('inst.blankInherit'))}</span></label><textarea class="textarea mono" id="f-jvm" name="f-jvm" data-focus="f-jvm" rows="2" placeholder="${U.esc(t('inst.jvmArgsPlaceholder'))}">${U.esc(inst.jvmArgs || '')}</textarea></div>
      <div class="field mb-12"><label class="label" for="f-game">${U.esc(t('inst.gameArgs'))} <span class="opt">${U.esc(t('inst.blankInherit'))}</span></label><textarea class="textarea mono" id="f-game" name="f-game" data-focus="f-game" rows="2" placeholder="${U.esc(t('inst.gameArgsPlaceholder'))}">${U.esc(inst.gameArgs || '')}</textarea></div>
      <div class="field"><span class="label">${U.esc(t('inst.replacements'))} <span class="opt">${U.esc(t('inst.replacementsHint'))}</span></span>
        <div id="replacement-rows">${replaceRows}</div>
        <div><button type="button" class="btn sm" data-action="inst.addReplacement">${U.icon('plus')}${U.esc(t('inst.addReplacement'))}</button></div>
      </div>
    </div>
    <div class="detail-section"><h4>${U.esc(t('inst.launchTab.auth'))}</h4>
      <div class="sub-card">
        <div class="form-grid">
          <div class="field"><label class="label" for="f-auth">${U.esc(t('inst.field.authProfile'))}</label>
            <select class="select" id="f-auth" name="f-auth" data-focus="f-auth"><option value="">${U.esc(t('inst.inheritGlobal'))} (${U.esc(accounts.find((a) => a.id === state.boot.activeAccountId)?.name || '—')})</option>${accounts.map((a) => `<option value="${U.esc(a.id)}" ${inst.authProfileId === a.id ? 'selected' : ''}>${U.esc(a.name)} · ${U.esc(U.accountTypeLabel(a.type))}</option>`).join('')}</select></div>
          <div class="field"><span class="label">${U.esc(t('inst.launchTab.flags'))}</span>
            <div class="row wrap gap-12" style="min-height:38px">
              <label class="check"><input type="checkbox" name="f-favorite" ${inst.favorite ? 'checked' : ''}><span>${U.esc(t('inst.favorite'))}</span></label>
              <label class="check"><input type="checkbox" name="f-locked" ${inst.locked ? 'checked' : ''}><span>${U.esc(t('inst.locked'))}</span></label>
              <label class="check"><input type="checkbox" name="f-authLocked" ${inst.authLocked ? 'checked' : ''}><span>${U.esc(t('inst.authLocked'))}</span></label>
            </div></div>
        </div>
        <div class="hint mt-8">${U.esc(t('inst.authHint'))}</div>
      </div>
    </div>
    <div class="hint mt-12">${U.esc(t('inst.blankInheritNote'))}</div>
  </div>`;
}

function replacementRowHtml(k = '', v = '') {
  return `<div class="replace-row"><input class="input mono" type="text" data-rk placeholder="${U.esc(t('inst.replacements.key'))}" value="${U.esc(k)}"><input class="input mono" type="text" data-rv placeholder="${U.esc(t('inst.replacements.value'))}" value="${U.esc(v)}"><button type="button" class="icon-btn sm danger" data-action="inst.removeReplacement" title="${U.esc(t('common.remove'))}">${U.icon('x')}</button></div>`;
}

function detailLayerRender(ctx, d) {
  const inst = ctx.instanceById(d.id);
  if (!inst) {
    return `<div class="drawer wide"><div class="layer-head"><div class="layer-titles"><h2>${U.esc(t('inst.detailTitle'))}</h2></div><button class="icon-btn layer-x" data-action="layer.close">${U.icon('x')}</button></div><div class="layer-body">${U.emptyState({ iconName: 'box', title: t('toast.instanceMissing'), text: t('inst.missingText'), actions: `<button class="btn" data-action="layer.close">${U.esc(t('common.close'))}</button>` })}</div></div>`;
  }
  const tabs = [['overview', 'info', t('inst.tab.overview')], ['components', 'puzzle', t('inst.tab.components')], ['launch', 'sliders', t('inst.tab.launch')]];
  let body = '';
  if (d.tab === 'components') body = componentsTab(ctx, d, inst);
  else if (d.tab === 'launch') body = launchTab(ctx, d, inst);
  else body = overviewTab(ctx, d, inst);
  const foot = d.tab === 'launch' ? `<div class="foot-left">${U.icon('info')}${U.esc(t('inst.launchTab.footHint'))}</div><button class="btn ghost" data-action="inst.resetForm">${U.icon('refresh')}${U.esc(t('common.reset'))}</button><button class="btn primary" data-action="inst.save" data-focus="inst-save">${U.icon('save')}${U.esc(t('common.save'))}</button>` : '';
  return `<div class="drawer wide" role="dialog" aria-modal="true" aria-label="${U.esc(inst.name)}">
    <div class="layer-head">
      <div class="layer-titles">
        <div class="detail-hero">
          <span class="emoji-av">${U.esc(inst.icon || '📦')}</span>
          <div class="grow"><div class="detail-title">${U.esc(inst.name)}</div>
            <div class="detail-sub"><span class="badge accent">${U.esc(inst.versionId || '—')}</span><span class="badge">${U.esc(U.loaderText(inst.loader))}</span>${inst.playing ? `<span class="badge green"><i class="dot green"></i>${U.esc(t('home.running'))}</span>` : ''}${inst.installing ? `<span class="badge amber">${U.esc(t('home.installing'))}</span>` : ''}${inst.favorite ? `<span class="badge gold">${U.icon('star')}${U.esc(t('inst.favorite'))}</span>` : ''}</div></div>
        </div>
        <div class="detail-tabs" role="tablist">${tabs.map(([id, ic, label]) => `<button class="dtab ${d.tab === id ? 'active' : ''}" role="tab" aria-selected="${d.tab === id}" data-action="inst.tab" data-tab="${id}">${U.icon(ic)}${U.esc(label)}</button>`).join('')}</div>
      </div>
      <button class="icon-btn layer-x" data-action="layer.close" aria-label="${U.esc(t('common.close'))}">${U.icon('x')}</button>
    </div>
    <div class="layer-body">${body}</div>
    ${foot ? `<div class="layer-foot">${foot}</div>` : ''}
  </div>`;
}

/* ============================================================ list page */
function filteredInstances() {
  const s = ui('instances', { query: '', filter: 'all', sort: 'recent' });
  const q = s.query.trim().toLowerCase();
  let list = (state.boot.instances || []).filter((x) => {
    if (s.filter === 'favorites' && !x.favorite) return false;
    if (s.filter === 'recent' && !x.lastPlayed) return false;
    if (s.filter.startsWith('cat:') && x.category !== s.filter.slice(4)) return false;
    if (q) {
      const hay = `${x.name} ${x.versionId} ${x.category || ''} ${(x.tags || []).join(' ')} ${U.loaderText(x.loader)} ${x.icon || ''}`.toLowerCase();
      if (!hay.includes(q)) return false;
    }
    return true;
  });
  const key = s.sort === 'name' ? (x) => x.name : s.sort === 'created' ? (x) => x.createdAt || '' : (x) => x.lastPlayed || x.updatedAt || x.createdAt || '';
  list = [...list].sort((a, b) => {
    const ka = key(a), kb = key(b);
    return String(kb).localeCompare(String(ka), undefined, { numeric: true });
  });
  return list;
}

const PAGE = {
  title: 'nav.instances', icon: 'box',

  async load(ctx, { force = true } = {}) {
    if (!force) return;
    try {
      const list = await api.call('instances.list', {});
      if (Array.isArray(list)) state.boot.instances = list.map(normalizeInstance);
      ensureActive();
      if (state.route === 'instances') ctx.rerender();
    } catch (err) { if (state.route === 'instances') ctx.toast('error', err?.message || String(err)); }
  },

  render(ctx) {
    const s = ui('instances', { query: '', filter: 'all', sort: 'recent' });
    const all = state.boot.instances || [];
    const head = U.pageHead(t('instances.eyebrow'), t('instances.title'), t('instances.sub'), `
      <button class="btn" data-action="inst.refresh" title="${U.esc(t('common.refresh'))}">${U.icon('refresh')}${U.esc(t('common.refresh'))}</button>
      <button class="btn primary" data-action="instance.newWizard" data-focus="inst-new">${U.icon('plus')}${U.esc(t('instances.new'))}</button>`);
    if (!all.length) {
      return `${head}${U.emptyState({ iconName: 'box', title: t('instances.emptyTitle'), text: t('instances.emptyText'), actions: `<button class="btn primary lg" data-action="instance.newWizard">${U.icon('plus')}${U.esc(t('instances.new'))}</button><button class="btn lg" data-action="nav" data-route="versions">${U.icon('layers')}${U.esc(t('home.onboard.browse'))}</button>` })}`;
    }
    const cats = Array.from(new Set(all.map((x) => x.category).filter(Boolean)));
    const filters = [
      ['all', t('instances.filter.all'), all.length], ['favorites', t('inst.filter.favorites'), all.filter((x) => x.favorite).length],
      ['recent', t('inst.filter.recent'), all.filter((x) => x.lastPlayed).length],
      ...cats.map((c) => [`cat:${c}`, c, all.filter((x) => x.category === c).length]),
    ];
    const chips = filters.map(([val, label, count]) => `<button class="chip ${s.filter === val ? 'active' : ''}" data-action="inst.filter" data-value="${U.esc(val)}">${U.esc(label)}<span class="faint tiny">${count}</span></button>`).join('');
    const list = filteredInstances();
    const cards = list.map((x) => {
      const game = x.gameDir ? x.gameDir.split(/[\\/]/).pop() : '';
      return `<article class="card hover inst-card ${x.playing ? 'playing' : ''}" data-action="inst.open" data-id="${U.esc(x.id)}" tabindex="0" role="button" aria-label="${U.esc(x.name)}">
        <div class="inst-cover" style="${U.coverStyle(x)}">
          <span class="emoji">${U.esc(x.icon || '📦')}</span>
          <span class="cover-badges">${x.playing ? `<span class="badge green"><i class="dot green"></i>${U.esc(t('home.running'))}</span>` : ''}${x.installing ? `<span class="badge amber">${U.icon('download')}${U.esc(t('home.installing'))}</span>` : ''}${x.locked ? `<span class="badge">${U.icon('lock')}</span>` : ''}${x.quickJoin ? `<span class="badge">${U.icon('server')}</span>` : ''}</span>
        </div>
        <div class="inst-body">
          <div class="row between top gap-8"><h3 class="inst-name grow">${U.esc(x.name)}</h3><button class="icon-btn sm ${x.favorite ? 'active' : ''}" data-action="inst.favorite" data-id="${U.esc(x.id)}" title="${U.esc(x.favorite ? t('inst.unfavorite') : t('inst.favorite'))}" aria-pressed="${x.favorite}">${U.icon('star')}</button></div>
          <div class="inst-sub"><span>${U.esc(x.versionId || '—')}</span><span>·</span><span>${U.esc(U.loaderText(x.loader))}</span>${x.category ? `<span>·</span><span>${U.esc(x.category)}</span>` : ''}</div>
          <div class="inst-tags">${(x.tags || []).slice(0, 4).map((tg) => `<span class="badge">${U.esc(tg)}</span>`).join('')}${game && !x.tags?.length ? `<span class="badge">${U.esc(game)}</span>` : ''}</div>
          <div class="inst-foot">
            <div class="if-stats"><span title="${U.esc(t('inst.field.mods'))}">${U.icon('puzzle')}${U.esc(String(x.modCount ?? 0))}</span><span title="${U.esc(t('inst.field.lastPlayed'))}">${U.icon('clock')}${U.esc(x.lastPlayed ? U.fmtRelative(x.lastPlayed, state.lang) : t('home.neverPlayed'))}</span></div>
            <div class="if-actions">
              ${x.playing ? `<button class="btn sm danger" data-action="inst.stop" data-id="${U.esc(x.id)}">${U.icon('stop')}${U.esc(t('home.stop'))}</button>` : `<button class="btn sm soft ${x.installing ? 'disabled' : ''}" data-action="inst.launch" data-id="${U.esc(x.id)}">${U.icon('play')}${U.esc(t('home.launch'))}</button>`}
              <button class="icon-btn sm" data-action="inst.open" data-id="${U.esc(x.id)}" title="${U.esc(t('inst.details'))}">${U.icon('more')}</button>
            </div>
          </div>
        </div>
      </article>`;
    }).join('');
    return `${head}
      <div class="card filter-bar">
        <div class="searchbox" style="max-width:290px">${U.icon('search')}<input class="input" type="search" autocomplete="off" spellcheck="false" data-focus="inst-search" data-input="inst.search" placeholder="${U.esc(t('instances.searchPlaceholder'))}" value="${U.esc(s.query)}">${s.query ? `<button class="icon-btn sm clear" data-action="inst.clearSearch" aria-label="${U.esc(t('common.clear'))}">${U.icon('x')}</button>` : ''}</div>
        <div class="filter-chips">${chips}</div>
        <div class="ml-auto"><select class="select sm" data-change="inst.sort" style="width:auto" aria-label="${U.esc(t('instances.sort'))}"><option value="recent" ${s.sort === 'recent' ? 'selected' : ''}>${U.esc(t('instances.sort.recent'))}</option><option value="name" ${s.sort === 'name' ? 'selected' : ''}>${U.esc(t('instances.sort.name'))}</option><option value="created" ${s.sort === 'created' ? 'selected' : ''}>${U.esc(t('instances.sort.created'))}</option></select></div>
      </div>
      ${list.length ? `<div class="inst-grid stagger">${cards}</div>` : U.emptyState({ iconName: 'search', title: t('instances.noMatchTitle'), text: t('instances.noMatchText'), actions: `<button class="btn" data-action="inst.clearFilters">${U.icon('refresh')}${U.esc(t('instances.clearFilters'))}</button>` })}
      ${all.length && list.length ? `<div class="meta-line mt-16">${U.icon('box')} ${U.esc(t('instances.showing', { shown: list.length, total: all.length }))}</div>` : ''}`;
  },

  onTaskFinished(ctx, task) {
    if (state.layer?.name === 'instance-detail' && state.layer.data.tab === 'components') {
      if (['completed', 'failed', 'cancelled'].includes(task.status) && (!task.instanceId || task.instanceId === state.layer.data.id)) {
        const d = state.layer.data;
        if (d.compTaskId === task.id) { loadComponents(ctx); }
      }
    }
  },

  onEvent(ctx, ev, data) {
    if (ev === 'task.updated' && state.layer?.name === 'instance-detail' && state.layer.data.tab === 'components' && data?.id === state.layer.data.compTaskId) {
      if (['running', 'queued', 'paused'].includes(data.status)) ctx.renderLayer();
    }
  },

  actions: {
    'instance.newWizard': (ctx, el) => { openWizard(ctx, { versionId: el?.dataset?.versionId || '', versionType: el?.dataset?.versionType || '', customDirEnabled: el?.dataset?.customDir === '1' }); },
    'inst.refresh': async (ctx) => { try { const list = await api.call('instances.list', {}); if (Array.isArray(list)) state.boot.instances = list.map(normalizeInstance); ensureActive(); ctx.rerender(); ctx.toast('success', t('toast.refreshed')); } catch (err) { ctx.toast('error', err.message); } },
    'inst.open': (ctx, el) => { openInstanceDetail(ctx, el.dataset.id, 'overview'); },
    'inst.tab': (ctx, el) => { const d = state.layer?.data; if (!d) return; d.tab = el.dataset.tab || 'overview'; ctx.renderLayer(); const body = document.querySelector('#layer-root .layer-body'); if (body) body.scrollTop = 0; },
    'inst.loadComponents': (ctx) => loadComponents(ctx),
    'inst.compType': (ctx, el) => { const d = state.layer?.data; if (!d) return; d.compType = el.value || ''; loadCompVersions(ctx); },
    'inst.compVersion': (ctx, el) => { const d = state.layer?.data; if (d) d.compVersion = el.value || ''; },
    'inst.loadCompVersions': (ctx) => loadCompVersions(ctx),
    'inst.installComponent': async (ctx, el) => {
      const d = state.layer?.data; const inst = d && ctx.instanceById(d.id); if (!d || !inst) return;
      if (!d.compType || !d.compVersion) { ctx.toast('warning', t('components.pickFirst')); return; }
      el.disabled = true;
      try {
        const res = await api.call('instances.installComponent', { id: d.id, loaderType: d.compType, loaderVersion: d.compVersion });
        if (res?.instance) upsertInstance(res.instance);
        d.compTaskId = res?.taskId || '';
        ctx.toast('info', t('toast.componentInstalling', { loader: U.loaderLabel(d.compType) }));
        if (res?.taskId) { const task = { id: res.taskId, type: 'component', title: `${U.loaderLabel(d.compType)} ${d.compVersion}`, status: 'queued', progress: 0, instanceId: d.id }; if (!(state.boot.tasks || []).some((x) => x.id === task.id)) state.boot.tasks.unshift(task); }
        ctx.renderLayer(); ctx.renderShell();
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
    },
    'inst.removeComponent': async (ctx, el) => {
      const d = state.layer?.data; if (!d) return; const type = el.dataset.type || '';
      const ok = await ctx.confirm({ title: t('components.removeTitle'), message: t('components.removeMsg', { loader: U.loaderLabel(type) }), confirmLabel: t('components.remove'), danger: true, icon: 'trash' });
      if (!ok) return;
      try {
        const res = await api.call('instances.removeComponent', { id: d.id, type });
        if (Array.isArray(res?.instances)) state.boot.instances = res.instances.map(normalizeInstance);
        else if (res?.instance) upsertInstance(res.instance);
        ensureActive(); ctx.toast('success', t('toast.componentRemoved', { loader: U.loaderLabel(type) }));
        ctx.renderShell(); if (state.route !== 'settings' && state.route !== 'appearance') ctx.renderMain();
        await loadComponents(ctx);
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'inst.launch': async (ctx, el) => {
      const inst = ctx.instanceById(el.dataset.id); if (!inst) return;
      if (inst.installing) { ctx.toast('warning', t('toast.instanceInstalling')); return; }
      if (inst.playing) return;
      try {
        await api.call('instances.launch', { id: inst.id });
        inst.playing = true; ctx.toast('success', t('toast.launching', { name: inst.name }));
        ctx.renderShell(); ctx.renderMain(); ctx.renderLayer();
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'inst.stop': async (ctx, el) => {
      const inst = ctx.instanceById(el.dataset.id); if (!inst) return;
      const ok = await ctx.confirm({ title: t('home.stopTitle'), message: t('home.stopMsg', { name: inst.name }), confirmLabel: t('home.stop'), danger: true, icon: 'stop' });
      if (!ok) return;
      try { await api.call('instances.kill', { id: inst.id }); inst.playing = false; ctx.toast('success', t('toast.gameStopped', { name: inst.name })); ctx.renderMain(); ctx.renderLayer(); } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'inst.repair': async (ctx, el) => {
      const id = el.dataset.id; const inst = ctx.instanceById(id); if (!inst) return;
      el.disabled = true;
      try { const res = await api.call('instances.repair', { id }); ctx.toast('info', t('toast.repairStarted', { name: inst.name })); ctx.openLayer('tasks', {}); const task = { id: res?.taskId || '', type: 'repair', title: t('toast.repairStarted', { name: inst.name }), status: 'queued', progress: 0, instanceId: id }; if (task.id && !(state.boot.tasks || []).some((x) => x.id === task.id)) state.boot.tasks.unshift(task); }
      catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
    },
    'inst.folder': async (ctx, el) => { try { const inst = ctx.instanceById(el.dataset.id); await api.call('app.openFolder', { kind: 'instance', instanceId: el.dataset.id, ...(inst?.gameDir ? { path: inst.gameDir } : {}) }); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'inst.duplicate': async (ctx, el) => {
      const inst = ctx.instanceById(el.dataset.id); if (!inst) return;
      el.disabled = true;
      try {
        const res = await api.call('instances.duplicate', { id: inst.id, name: `${inst.name} ${t('inst.copySuffix')}` });
        if (Array.isArray(res?.instances)) state.boot.instances = res.instances.map(normalizeInstance); else if (res?.instance) upsertInstance(res.instance);
        ensureActive(); ctx.toast('success', t('toast.duplicated', { name: res?.instance?.name || inst.name }));
        ctx.renderShell(); if (state.route !== 'settings' && state.route !== 'appearance') ctx.renderMain();
        const d = state.layer?.data; if (d) { d.id = res?.instance?.id || d.id; d.components = null; d.tab = 'overview'; ctx.renderLayer(); loadComponents(ctx); }
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
    },
    'inst.deleteAsk': (ctx, el) => { const inst = ctx.instanceById(el.dataset.id); if (!inst) return; ctx.openLayer('delete-instance', { id: inst.id, returnTo: state.layer }); },
    'inst.copyPath': async (ctx, el) => { try { await api.call('system.clipboardWrite', { text: el.dataset.path || '' }); ctx.toast('success', t('toast.copied')); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'inst.favorite': async (ctx, el) => {
      const inst = ctx.instanceById(el.dataset.id); if (!inst) return;
      try { const wasFavorite = !!inst.favorite; const res = await api.call('instances.update', { id: inst.id, patch: { favorite: !wasFavorite } }); applyUpdateResult(res); ctx.toast('success', wasFavorite ? t('toast.unfavorited') : t('toast.favorited')); ctx.rerender(); if (state.layer?.name === 'instance-detail') ctx.renderLayer(); }
      catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'inst.save': async (ctx, el) => {
      const d = state.layer?.data; const inst = d && ctx.instanceById(d.id); if (!d || !inst) return;
      const form = document.getElementById('instance-form'); if (!form) return;
      const val = (name) => { const f = form.querySelector(`[name="${name}"]`); return f ? f.value : ''; };
      const name = val('f-name').trim();
      if (!name) { ctx.toast('warning', t('wizard.nameRequired')); const f = form.querySelector('[name="f-name"]'); if (f) { f.focus(); f.classList.add('err'); } return; }
      const minRaw = val('f-mem-min').trim(), maxRaw = val('f-mem-max').trim();
      const toNumOrNull = (raw, field, min) => {
        if (raw === '') return null;
        const n = Number(raw);
        if (!Number.isFinite(n) || n < min) throw Object.assign(new Error(t('inst.badMemoryField', { field: t('common.invalid') })), { __toasted: true });
        return Math.round(n);
      };
      let memoryMinMb, memoryMaxMb;
      try { memoryMinMb = toNumOrNull(minRaw, 'min', 128); memoryMaxMb = toNumOrNull(maxRaw, 'max', 256); }
      catch (err) { ctx.toast('error', t('inst.badMemory')); return; }
      if (memoryMinMb != null && memoryMaxMb != null && memoryMinMb > memoryMaxMb) { ctx.toast('warning', t('inst.memoryOrder')); return; }
      const replacements = {};
      form.querySelectorAll('#replacement-rows .replace-row').forEach((row) => {
        const k = row.querySelector('[data-rk]')?.value.trim() || '', v = row.querySelector('[data-rv]')?.value ?? '';
        if (k) replacements[k] = v;
      });
      const tags = Array.from(new Set(val('f-tags').split(/[,，、\n]/).map((x) => x.trim()).filter(Boolean)));
      const patch = {
        name, icon: val('f-icon').trim() || '📦', category: val('f-category').trim(), tags,
        favorite: !!form.querySelector('[name="f-favorite"]')?.checked, locked: !!form.querySelector('[name="f-locked"]')?.checked,
        authLocked: !!form.querySelector('[name="f-authLocked"]')?.checked, authProfileId: val('f-auth') || '',
        memoryMinMb, memoryMaxMb, javaPath: val('f-java').trim(), javaWindow: val('f-javaw'), jvmArgs: val('f-jvm'), gameArgs: val('f-game'),
        replacements, quickJoin: val('f-quickjoin').trim(),
      };
      el.disabled = true;
      try {
        const res = await api.call('instances.update', { id: inst.id, patch });
        applyUpdateResult(res);
        ctx.toast('success', t('toast.instanceSaved'));
        ctx.renderShell(); if (state.route !== 'settings' && state.route !== 'appearance') ctx.renderMain(); ctx.renderLayer();
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
    },
    'inst.resetForm': (ctx) => { ctx.renderLayer(); ctx.toast('info', t('toast.formReset')); },
    'inst.addReplacement': (ctx) => { const box = document.getElementById('replacement-rows'); if (!box) return; const wrap = document.createElement('div'); wrap.innerHTML = replacementRowHtml('', ''); const row = wrap.firstElementChild; box.appendChild(row); row.querySelector('[data-rk]')?.focus(); },
    'inst.removeReplacement': (ctx, el) => { el.closest('.replace-row')?.remove(); },
    'inst.browseJava': async (ctx) => {
      try {
        const res = await api.call('dialog.openFile', { kind: 'java' });
        if (res && !res.cancelled && res.path) { const f = document.getElementById('f-java'); if (f) { f.value = res.path; f.focus(); } }
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'inst.filter': (ctx, el) => { const s = ui('instances'); s.filter = el.dataset.value || 'all'; ctx.renderMain(); },
    'inst.sort': (ctx, el) => { const s = ui('instances'); s.sort = el.value || 'recent'; ctx.renderMain(); },
    'inst.clearSearch': (ctx) => { const s = ui('instances'); s.query = ''; state.focusAfter = '[data-focus="inst-search"]'; ctx.renderMain(); },
    'inst.clearFilters': (ctx) => { const s = ui('instances'); s.query = ''; s.filter = 'all'; ctx.renderMain(); },
    // wizard actions ---------------------------------------------------------
    'wizard.pickEmoji': (ctx, el) => { const w = ui('wizard'); w.icon = el.dataset.emoji || '📦'; const pv = document.getElementById('wz-icon-preview'); if (pv) pv.textContent = w.icon; document.querySelectorAll('.emoji-pick').forEach((b) => b.classList.toggle('active', b.dataset.emoji === w.icon)); },
    'wizard.pickVersion': (ctx, el) => { const w = ui('wizard'); w.selectedVersion = el.dataset.id || ''; w.selectedVersionType = el.dataset.type || 'release'; w.loaderVersions = null; w.loaderVersion = ''; w.error = ''; ctx.renderLayer(); },
    'wizard.versionsType': (ctx, el) => { const w = ui('wizard'); w.versionsTypeFilter = el.dataset.value || 'release'; loadWizardVersions(ctx); },
    'wizard.retryVersions': (ctx) => loadWizardVersions(ctx),
    'wizard.chooseParentDir': async (ctx) => {
      const w = ui('wizard');
      try {
        const res = await api.call('app.chooseFolder', { title: t('wizard.chooseParentTitle') });
        if (res && !res.cancelled && res.path) { w.parentDir = res.path; w.error = ''; ctx.renderLayer(); }
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'wizard.pickLoader': (ctx, el) => {
      const w = ui('wizard'); const type = el.dataset.type || 'vanilla';
      if (w.loaderType === type && (type === 'vanilla' || w.loaderVersions || w.loaderLoading)) return;
      w.loaderType = type; w.loaderVersion = ''; w.loaderVersions = null; w.loaderError = ''; w.error = '';
      if (type !== 'vanilla') loadWizardLoaders(ctx); else ctx.renderLayer();
    },
    'wizard.retryLoaders': (ctx) => loadWizardLoaders(ctx),
    'wizard.back': (ctx) => { const w = ui('wizard'); w.step = Math.max(0, w.step - 1); w.error = ''; ctx.renderLayer(); },
    'wizard.next': (ctx) => {
      const w = ui('wizard'); w.error = '';
      if (w.step === 0) {
        if (!w.name.trim()) { w.error = t('wizard.nameRequired'); ctx.renderLayer(); document.getElementById('wz-name')?.focus(); return; }
        if (w.customDirEnabled && !w.parentDir.trim()) { w.error = t('wizard.parentDirRequired'); ctx.renderLayer(); document.getElementById('wz-parent-dir')?.focus(); return; }
        w.step = 1; ctx.renderLayer();
        if (!w.versions && !w.versionsLoading) loadWizardVersions(ctx);
      } else if (w.step === 1) {
        if (!w.selectedVersion) { w.error = t('wizard.versionRequired'); ctx.renderLayer(); return; }
        w.step = 2; ctx.renderLayer();
        if (w.loaderType !== 'vanilla' && !w.loaderVersions && !w.loaderLoading) loadWizardLoaders(ctx);
      }
    },
    'wizard.toConfirm': (ctx) => {
      const w = ui('wizard'); w.error = '';
      if (w.loaderLoading) return;
      if (w.loaderType !== 'vanilla' && !w.loaderVersion) { w.error = t('wizard.loaderRequired'); ctx.renderLayer(); return; }
      w.step = 3; ctx.renderLayer();
    },
    'wizard.create': async (ctx) => {
      const w = ui('wizard'); if (w.creating) return;
      w.creating = true; w.error = ''; ctx.renderLayer();
      const loader = w.loaderType === 'vanilla' ? { type: 'vanilla', version: '' } : { type: w.loaderType, version: w.loaderVersion };
      try {
        const payload = { name: w.name.trim(), versionId: w.selectedVersion, versionType: w.selectedVersionType || 'release', loader, icon: w.icon || '📦', category: (w.category || '').trim(), favorite: !!w.favorite };
        if (w.customDirEnabled && !w.parentDir.trim()) { w.creating = false; w.error = t('wizard.parentDirRequired'); w.step = 0; ctx.renderLayer(); return; }
        const chosen = chosenMinecraftDir(w.parentDir);
        const res = w.customDirEnabled
          ? await api.call('instances.createCustom', { ...payload, ...(isDirectMinecraftPath(w.parentDir) ? { gameDir: chosen } : { parentDir: w.parentDir.trim() }) })
          : await api.call('instances.create', payload);
        if (res?.instance) upsertInstance(res.instance);
        ctx.renderShell(); if (state.route !== 'settings' && state.route !== 'appearance') ctx.renderMain();
        ctx.openLayer('create-progress', { taskId: res?.taskId || '', instanceId: res?.instance?.id || '', name: w.name.trim() });
      } catch (err) { w.creating = false; w.error = err?.message || String(err); ctx.renderLayer(); }
    },
    'wizard.finishVersion': () => {},
  },

  inputs: {
    'inst.search': (ctx, el) => { const s = ui('instances', { query: '', filter: 'all', sort: 'recent' }); s.query = el.value; ctx.renderMain(); },
    'wizard.name': (ctx, el) => { ui('wizard').name = el.value; },
    'wizard.category': (ctx, el) => { ui('wizard').category = el.value; },
    'wizard.parentDir': (ctx, el) => {
      const w = ui('wizard'); w.parentDir = el.value;
      const preview = document.querySelector('[data-wizard-dir-preview]');
      if (preview) preview.textContent = chosenMinecraftDir(el.value) || t('wizard.parentDirNotChosen');
    },
    'wizard.versionQuery': (ctx, el) => {
      const w = ui('wizard'); w.versionQuery = el.value;
      clearTimeout(wizardSearchTimer);
      wizardSearchTimer = setTimeout(() => { if (state.layer?.name === 'new-instance') loadWizardVersions(ctx); }, 350);
    },
  },

  changes: {
    'wizard.favorite': (ctx, el) => { ui('wizard').favorite = !!el.checked; },
    'wizard.customDirEnabled': (ctx, el) => { const w = ui('wizard'); w.customDirEnabled = !!el.checked; w.error = ''; ctx.renderLayer(); },
    'wizard.loaderVersion': (ctx, el) => { ui('wizard').loaderVersion = el.value || ''; },
    'inst.sort': (ctx, el) => { const s = ui('instances', { query: '', filter: 'all', sort: 'recent' }); s.sort = el.value || 'recent'; ctx.renderMain(); },
    'inst.compType': (ctx, el) => { const d = state.layer?.data; if (!d) return; d.compType = el.value || ''; loadCompVersions(ctx); },
    'inst.compVersion': (ctx, el) => { const d = state.layer?.data; if (d) d.compVersion = el.value || ''; },
  },

  layers: {
    'new-instance': WIZARD_LAYER,
    'instance-detail': {
      render: (ctx, d) => detailLayerRender(ctx, ensureDetailData(d)),
      afterRender(ctx, d) {
        // Any entry point (home, command palette, version toast …) can open this layer;
        // lazily fetch component info the first time the drawer is shown.
        ensureDetailData(d);
        if (d.components === null && !d.componentsLoading && !d.componentsError) loadComponents(ctx);
      },
    },
    'create-progress': {
      render(ctx, data) {
        const task = (state.boot.tasks || []).find((x) => x.id === data.taskId) || null;
        const inst = data.instanceId ? ctx.instanceById(data.instanceId) : null;
        const terminal = task && ['completed', 'failed', 'cancelled'].includes(task.status);
        const p = task ? U.percent(task.progress) : 0;
        const failed = task && (task.status === 'failed' || task.status === 'cancelled');
        let body;
        if (terminal && task.status === 'completed') {
          body = `<div class="create-result"><div class="big-check">${U.icon('check', 'xl')}</div><h3 style="font-size:18px;font-weight:670">${U.esc(t('progress.doneTitle', { name: inst?.name || data.name || '' }))}</h3><p class="muted small mt-8" style="line-height:1.65">${U.esc(t('progress.doneText'))}</p>
            <div class="summary-list mt-16" style="text-align:left">${inst ? `<div class="summary-row"><span class="sr-k">${U.icon('box')}${U.esc(t('wizard.summary.name'))}</span><span class="sr-v">${U.esc(inst.icon || '📦')} ${U.esc(inst.name)}</span></div><div class="summary-row"><span class="sr-k">${U.icon('layers')}${U.esc(t('wizard.summary.version'))}</span><span class="sr-v">${U.esc(inst.versionId)}</span></div><div class="summary-row"><span class="sr-k">${U.icon('puzzle')}${U.esc(t('wizard.summary.loader'))}</span><span class="sr-v">${U.esc(U.loaderText(inst.loader))}</span></div>` : ''}</div></div>`;
        } else if (failed) {
          body = `<div class="create-result"><div class="big-check" style="background:rgba(244,123,123,.14);color:var(--red);border-color:rgba(244,123,123,.3)">${U.icon('x', 'xl')}</div><h3 style="font-size:18px;font-weight:670">${U.esc(t(task.status === 'cancelled' ? 'progress.cancelledTitle' : 'progress.failedTitle'))}</h3><p class="muted small mt-8 break" style="line-height:1.65">${U.esc(task.error || t('progress.failedText'))}</p>${inst ? `<div class="info-box mt-16" style="text-align:left">${U.icon('info')}<div>${U.esc(t('progress.failedHint'))}</div></div>` : ''}</div>`;
        } else {
          const logs = Array.isArray(task?.logs) ? task.logs.slice(-14).join('\n') : '';
          body = `<div><h3 style="font-size:16px;font-weight:660">${U.esc(t('progress.title'))}</h3><p class="muted small mt-4">${U.esc(t('progress.sub', { name: data.name || inst?.name || '' }))}</p>
            <div class="progress mt-16 ${task?.indeterminate || !task ? 'indeterminate' : ''}"><i style="${task?.indeterminate ? '' : `width:${p}%`}"></i></div>
            <div class="row between mt-8 small muted"><span>${U.esc(task?.detail || task?.title || t('progress.waiting'))}</span><span class="num">${task && !task.indeterminate ? p + '%' : ''}</span></div>
            ${logs ? `<pre class="task-logs mt-12" style="max-height:180px">${U.esc(logs)}</pre>` : ''}
            <div class="hint mt-12">${U.esc(t('progress.backgroundHint'))}</div></div>`;
        }
        const foot = terminal && task.status === 'completed'
          ? `${inst ? `<button class="btn primary" data-action="create.openInstance" data-id="${U.esc(inst.id)}">${U.icon('arrow-right')}${U.esc(t('progress.openInstance'))}</button>` : ''}<button class="btn ghost" data-action="layer.close">${U.esc(t('common.done'))}</button>`
          : failed ? `<button class="btn" data-action="tasks.open">${U.icon('download')}${U.esc(t('progress.viewTask'))}</button><button class="btn primary" data-action="layer.close">${U.esc(t('common.close'))}</button>`
            : `<button class="btn danger" data-action="tasks.cancel" data-id="${U.esc(data.taskId)}" ${!task ? 'disabled' : ''}>${U.icon('x')}${U.esc(t('tasks.cancel'))}</button><button class="btn primary" data-action="layer.close">${U.esc(t('progress.runInBackground'))}</button>`;
        return `<div class="modal" role="dialog" aria-modal="true" aria-label="${U.esc(t('progress.title'))}">
          <div class="layer-head"><div class="layer-titles"><h2>${U.icon('download')} ${U.esc(t(terminal && task.status === 'completed' ? 'progress.headDone' : failed ? 'progress.headFailed' : 'progress.head'))}</h2><div class="layer-sub">${U.esc(t('progress.headSub'))}</div></div><button class="icon-btn layer-x" data-action="layer.close">${U.icon('x')}</button></div>
          <div class="layer-body">${body}</div>
          <div class="layer-foot">${foot}</div>
        </div>`;
      },
    },
    'delete-instance': {
      render(ctx, data) {
        const inst = ctx.instanceById(data.id);
        return `<div class="modal narrow" role="alertdialog" aria-modal="true">
          <div class="layer-head"><div class="layer-titles"><h2>${U.icon('trash')} ${U.esc(t('inst.deleteTitle'))}</h2><div class="layer-sub">${U.esc(inst?.name || '')}</div></div><button class="icon-btn layer-x" data-action="inst.deleteCancel" data-id="${U.esc(data.id)}">${U.icon('x')}</button></div>
          <div class="layer-body"><p class="muted small" style="line-height:1.65">${U.esc(t('inst.deleteMsg'))}</p>
            <label class="check mt-16"><input type="checkbox" id="inst-delete-files"><span>${U.esc(t('inst.deleteFiles'))}</span></label>
            ${inst?.gameDir ? `<div class="path-box mt-12">${U.esc(inst.gameDir)}</div>` : ''}
            <div class="hint mt-8">${U.esc(t('inst.deleteHint'))}</div></div>
          <div class="layer-foot"><button class="btn ghost" data-action="inst.deleteCancel" data-id="${U.esc(data.id)}">${U.esc(t('common.cancel'))}</button><button class="btn danger solid" data-action="inst.deleteConfirm" data-id="${U.esc(data.id)}">${U.icon('trash')}${U.esc(t('inst.delete'))}</button></div>
        </div>`;
      },
    },
  },
};

let wizardSearchTimer = null;

function applyUpdateResult(res) {
  if (!res) return;
  if (Array.isArray(res.instances) && res.instances.length) state.boot.instances = res.instances.map(normalizeInstance);
  else if (res.instance) upsertInstance(res.instance);
  ensureActive();
}

Object.assign(PAGE.actions, {
  'create.openInstance': (ctx, el) => { const id = el.dataset.id; ctx.closeLayer(); openInstanceDetail(ctx, id, 'overview'); },
  'inst.deleteCancel': (ctx) => {
    const d = state.layer?.data; const ret = d?.returnTo;
    if (ret) { state.layer = ret; ctx.renderLayer(); } else ctx.closeLayer();
  },
  'inst.deleteConfirm': async (ctx, el) => {
    const id = el.dataset.id; const inst = ctx.instanceById(id); if (!inst) { ctx.closeLayer(); return; }
    const files = document.getElementById('inst-delete-files');
    const deleteFiles = !!(files && files.checked);
    el.disabled = true;
    try {
      const res = await api.call('instances.delete', { id, deleteFiles });
      if (Array.isArray(res?.instances)) state.boot.instances = res.instances.map(normalizeInstance);
      else state.boot.instances = state.boot.instances.filter((x) => x.id !== id);
      ensureActive();
      state.ui.instances = state.ui.instances || {};
      if (state.ui.instances) state.ui.instances.instanceId = '';
      ctx.closeLayer();
      ctx.toast('success', t('toast.instanceDeleted', { name: inst.name }));
      ctx.renderShell(); if (state.route !== 'settings' && state.route !== 'appearance') ctx.renderMain();
    } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
  },
});

PAGE._openWizard = openWizard;
PAGE._openInstanceDetail = openInstanceDetail;
PAGE._loadComponents = loadComponents;

export default PAGE;
