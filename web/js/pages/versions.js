// Versions — searchable, filterable, paginated catalogue of game versions.
import { api } from '../api.js';
import { state, ui } from '../store.js';
import { t } from '../i18n.js';
import * as U from '../ui.js';

const LIMIT = 25;
let searchTimer = null;
let token = 0;

const PAGE = {
  title: 'nav.versions', icon: 'layers',

  async load(ctx, { force = false } = {}) {
    const s = ui('versions', { type: 'all', query: '', page: 0, data: null, loading: false, busy: false, error: '' });
    const my = ++token;
    s.loading = true; s.error = '';
    if (state.route === 'versions') ctx.rerender();
    try {
      const params = { type: s.type, limit: LIMIT, offset: s.page * LIMIT };
      if (s.query.trim()) params.query = s.query.trim();
      if (force) params.force = true;
      const data = await api.call('versions.list', params);
      if (my !== token) return;
      s.data = {
        latest: data?.latest || {}, versions: Array.isArray(data?.versions) ? data.versions : [],
        total: Number(data?.total) || 0, cached: !!data?.cached, fetchedAt: data?.fetchedAt || 0,
      };
      // keep the page inside bounds when a filtered list shrinks
      const pages = Math.max(1, Math.ceil(s.data.total / LIMIT));
      if (s.page > pages - 1 && s.data.total > 0) { s.page = pages - 1; s.loading = false; return PAGE.load(ctx, {}); }
      if (data?.latest) state.boot.manifest = { ...(state.boot.manifest || {}), latest: data.latest, count: s.data.total || state.boot.manifest?.count, fetchedAt: s.data.fetchedAt };
      s.loading = false; s.busy = false;
      if (state.route === 'versions') ctx.rerender();
    } catch (err) {
      if (my !== token) return;
      s.error = err?.message || String(err); s.loading = false; s.busy = false;
      if (state.route === 'versions') ctx.rerender();
    }
  },

  onEnter(ctx) { const s = ui('versions', { type: 'all', query: '', page: 0, data: null, loading: false, busy: false, error: '' }); if (!s.data && !s.loading) { /* load() is invoked by the router */ } },

  onManifestUpdated(ctx) { if (!ui('versions').loading) PAGE.load(ctx, {}); },

  render(ctx) {
    const s = ui('versions', { type: 'all', query: '', page: 0, data: null, loading: false, busy: false, error: '' });
    const data = s.data;
    const lang = state.lang;
    const findRelease = (id) => data?.versions?.find((v) => v.id === id) || null;
    const latestRelease = data?.latest?.release || state.boot.manifest?.latestRelease || '';
    const latestSnapshot = data?.latest?.snapshot || state.boot.manifest?.latestSnapshot || '';
    const latestCard = (label, id, cls, type) => {
      const info = id ? findRelease(id) : null;
      return `<div class="latest-card ${cls}">
        <div class="row between"><span class="lc-label">${U.icon(type === 'snapshot' ? 'flask' : 'sparkles')}${U.esc(label)}</span>${id ? `<button class="btn sm soft" data-action="instance.newWizard" data-version-id="${U.esc(id)}" data-version-type="${type}">${U.icon('plus')}${U.esc(t('versions.createFrom'))}</button>` : ''}</div>
        <div class="lc-id">${U.esc(id || '—')}</div>
        <div class="lc-foot"><span>${U.esc(info?.releaseTime ? U.fmtDate(info.releaseTime, lang) : t('versions.fromManifest'))}</span>${id ? `<button class="link-btn" data-action="versions.copy" data-text="${U.esc(id)}">${U.icon('copy')}${U.esc(t('versions.copyId'))}</button>` : ''}</div>
      </div>`;
    };
    const head = U.pageHead(t('versions.eyebrow'), t('versions.title'), t('versions.sub'), `
      <button class="btn" data-action="versions.refresh" ${s.loading ? 'disabled' : ''}>${s.loading && s.busy ? '<span class="spinner"></span>' : U.icon('refresh')}${U.esc(t('versions.refresh'))}</button>`);

    const types = [
      { value: 'all', label: t('versions.filter.all') }, { value: 'release', label: t('vtype.release') },
      { value: 'snapshot', label: t('vtype.snapshot') }, { value: 'old', label: t('versions.filter.old') },
    ];
    let listHtml;
    if (s.error) listHtml = `<div style="padding:16px">${U.errorState(s.error, 'versions.retry')}</div>`;
    else if (!data && s.loading) {
      listHtml = `<div style="padding:16px">${Array.from({ length: 8 }).map(() => `<div class="row gap-12" style="padding:9px 0"><div class="skeleton" style="width:150px;height:18px"></div><div class="skeleton" style="width:70px;height:20px;border-radius:7px"></div><div class="grow"></div><div class="skeleton" style="width:80px;height:16px"></div></div>`).join('')}</div>`;
    } else if (!data || !data.versions.length) {
      listHtml = `<div style="padding:16px">${U.emptyState({ iconName: 'search', title: t('versions.emptyTitle'), text: t('versions.emptyText'), actions: s.query ? `<button class="btn" data-action="versions.clearSearch">${U.icon('x')}${U.esc(t('versions.clearSearch'))}</button>` : '' })}</div>`;
    } else {
      const pages = Math.max(1, Math.ceil((data.total || data.versions.length) / LIMIT));
      const latestIds = new Set([data.latest?.release, data.latest?.snapshot].filter(Boolean));
      listHtml = data.versions.map((v) => `<div class="ver-row">
          <span class="vr-id">${U.esc(v.id)}</span>
          <span class="vr-badges">${U.versionTypeBadge(v.type)}${latestIds.has(v.id) ? `<span class="badge accent">${U.icon('star')}${U.esc(t('versions.latest'))}</span>` : ''}${state.settings.showSnapshots || v.type !== 'snapshot' ? '' : ''}</span>
          <span class="vr-date">${U.esc(v.releaseTime ? U.fmtDate(v.releaseTime, lang) : '—')}</span>
          <span class="vr-actions">
            <button class="icon-btn sm" data-action="versions.copy" data-text="${U.esc(v.id)}" title="${U.esc(t('versions.copyId'))}">${U.icon('copy')}</button>
            <button class="btn sm" data-action="instance.newWizard" data-version-id="${U.esc(v.id)}" data-version-type="${U.esc(v.type || 'release')}">${U.icon('plus')}${U.esc(t('versions.create'))}</button>
          </span>
        </div>`).join('');
      let pager = '';
      if (pages > 1) {
        const nums = [];
        const start = Math.max(0, Math.min(s.page - 2, pages - 5));
        const end = Math.min(pages, start + 5);
        for (let i = start; i < end; i++) nums.push(i);
        if (start > 0) nums.unshift(0);
        if (end < pages) nums.push(pages - 1);
        let prev = -1;
        const buttons = nums.map((n) => {
          const gap = prev >= 0 && n - prev > 1 ? `<span class="faint">…</span>` : '';
          prev = n;
          return `${gap}<button class="pg ${n === s.page ? 'active' : ''}" data-action="versions.page" data-page="${n}" ${n === s.page ? 'aria-current="page"' : ''}>${n + 1}</button>`;
        }).join('');
        pager = `<div class="pager"><button class="pg" data-action="versions.page" data-page="${s.page - 1}" ${s.page <= 0 ? 'disabled' : ''}>${U.icon('chevron-left')}</button>${buttons}<button class="pg" data-action="versions.page" data-page="${s.page + 1}" ${s.page >= pages - 1 ? 'disabled' : ''}>${U.icon('chevron-right')}</button><span class="pg-info">${U.esc(t('versions.pageInfo', { page: s.page + 1, pages }))}</span></div>`;
      }
      listHtml = `<div>${listHtml}</div>${pager}`;
    }

    const total = data?.total ?? 0;
    const metaLine = data ? `<span>${U.icon('layers')} ${U.esc(t('versions.total', { n: total }))}</span><span>·</span><span>${U.esc(t('versions.cached', { state: data.cached ? t('versions.fromCache') : t('versions.fromNetwork') }))}</span>${data.fetchedAt ? `<span>·</span><span>${U.esc(t('versions.fetchedAt', { time: U.fmtDateTime(new Date(data.fetchedAt).toISOString(), lang) }))}</span>` : ''}${s.loading ? `<span class="row gap-4" style="margin-left:auto"><span class="spinner"></span>${U.esc(t('common.loading'))}</span>` : ''}` : `<span>${U.esc(t('common.loading'))}</span>`;

    return `${head}
      <div class="latest-row stagger">
        ${latestCard(t('versions.latestRelease'), latestRelease, '', 'release')}
        ${latestCard(t('versions.latestSnapshot'), latestSnapshot, 'snapshot', 'snapshot')}
      </div>
      <div class="card ver-card">
        <div class="ver-toolbar">
          ${U.segmented(types, s.type, 'versions.type', { small: true })}
          <div class="searchbox" style="max-width:320px">${U.icon('search')}<input class="input" type="search" autocomplete="off" spellcheck="false" data-focus="versions-search" data-input="versions.search" placeholder="${U.esc(t('versions.searchPlaceholder'))}" value="${U.esc(s.query)}">${s.query ? `<button class="icon-btn sm clear" data-action="versions.clearSearch" aria-label="${U.esc(t('common.clear'))}">${U.icon('x')}</button>` : ''}</div>
          <div class="grow"></div>
          <span class="tiny faint">${U.esc(t('versions.pageSize', { n: LIMIT }))}</span>
        </div>
        <div class="ver-meta-line">${metaLine}</div>
        ${listHtml}
      </div>`;
  },

  actions: {
    'versions.refresh': async (ctx) => {
      const s = ui('versions'); s.busy = true; await PAGE.load(ctx, { force: true }); s.busy = false;
      ctx.toast('success', t('toast.versionsRefreshed'));
      if (state.route === 'versions') ctx.rerender();
    },
    'versions.retry': async (ctx) => { await PAGE.load(ctx, {}); },
    'versions.type': async (ctx, el) => { const s = ui('versions'); s.type = el.dataset.value || 'all'; s.page = 0; await PAGE.load(ctx, {}); },
    'versions.page': async (ctx, el) => {
      const s = ui('versions'); const p = Number(el.dataset.page); if (!Number.isFinite(p) || p < 0 || p === s.page) return;
      s.page = p; await PAGE.load(ctx, {});
      document.getElementById('main-scroll')?.scrollTo({ top: 0, behavior: state.settings.animations === false ? 'auto' : 'smooth' });
    },
    'versions.clearSearch': async (ctx) => { const s = ui('versions'); s.query = ''; s.page = 0; state.focusAfter = '[data-focus="versions-search"]'; await PAGE.load(ctx, {}); },
    'versions.copy': async (ctx, el) => { await api.call('system.clipboardWrite', { text: el.dataset.text || '' }); ctx.toast('success', t('toast.copied')); },
  },

  inputs: {
    'versions.search': (ctx, el) => {
      const s = ui('versions'); s.query = el.value; s.page = 0;
      clearTimeout(searchTimer);
      searchTimer = setTimeout(() => { PAGE.load(ctx, {}); }, 350);
    },
  },
};

export default PAGE;
