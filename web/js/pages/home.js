// Home — dynamic hero for the selected instance, stats, recents, quick
// actions, resources recommendations, favourites, live log and notices.
import { api } from '../api.js';
import { state, ui } from '../store.js';
import { t } from '../i18n.js';
import * as U from '../ui.js';

const PAGE = {
  title: 'nav.home', icon: 'home',
  async load(ctx, { force = false } = {}) {
    const s = ui('home', { instanceId: '', recs: null, launching: '', stopping: '' });
    ctx.pickInstance(s);
    if (!s.recs) s.recs = { loading: false, loaded: false, error: '', hits: [] };
    if (s.recs.loading) return;
    if (s.recs.loaded && !force) return;
    const inst = ctx.instanceById(s.instanceId);
    s.recs.loading = true; s.recs.error = '';
    if (state.route === 'home') ctx.rerender();
    try {
      const base = { source: 'modrinth', query: '', projectType: 'modpack', sort: 'downloads', limit: 6 };
      let res;
      try { res = await api.call('resources.search', inst?.versionId ? { ...base, gameVersion: inst.versionId } : base); }
      catch (err) { res = await api.call('resources.search', base); }
      s.recs.hits = Array.isArray(res?.hits) ? res.hits : [];
      s.recs.hits.forEach((h) => ctx.rememberResource(h));
      // Enrich favourites that are not in the cache yet (best effort, never fatal).
      const favs = (state.boot.favorites || []).slice(0, 8);
      for (const key of favs) {
        if (state.knownResources[key]) continue;
        const [source, ...rest] = String(key).split(':');
        const projectId = rest.join(':');
        if (!['modrinth', 'curseforge'].includes(source) || !projectId) continue;
        try {
          const det = await api.call('resources.details', { source, projectId });
          if (det?.project) ctx.rememberResource(det.project);
        } catch { /* favourite may be stale — skip silently */ }
      }
      s.recs.loaded = true;
    } catch (err) {
      s.recs.error = err?.message || String(err);
    } finally {
      s.recs.loading = false;
      if (state.route === 'home') ctx.rerender();
    }
  },

  render(ctx) {
    const s = ui('home', { instanceId: '', recs: null, launching: '' });
    const instances = state.boot.instances || [];
    const settings = state.settings;
    if (!instances.length) return renderOnboarding(ctx, s);
    const id = ctx.pickInstance(s);
    const inst = ctx.instanceById(id) || instances[0];
    const account = (state.boot.accounts || []).find((a) => a.id === state.boot.activeAccountId) || (state.boot.accounts || [])[0] || null;
    const javas = state.boot.javas || [];
    const java = javas.find((j) => j.path === (inst.javaPath || settings.javaPath)) || javas.find((j) => j.isDefault) || javas[0] || null;
    const running = !!inst.playing;
    const launching = s.launching === inst.id;
    const installing = !!inst.installing;
    const logs = state.logs[inst.id] || [];
    const bgUrl = ctx.backgroundUrlFor(settings);
    const favEntries = (state.boot.favorites || []).map((k) => state.knownResources[k]).filter(Boolean).slice(0, 4);

    let launchBtn;
    if (installing) launchBtn = `<button class="btn primary xl hero-launch installing" disabled>${U.icon('download')}${U.esc(t('home.installing'))}</button>`;
    else if (launching) launchBtn = `<button class="btn primary xl hero-launch loading" disabled><span class="spinner" style="border-top-color:var(--accent-ink);border-color:rgba(5,32,27,.25);border-top-color:#05201b"></span>${U.esc(t('home.launching'))}</button>`;
    else if (running) launchBtn = `<button class="btn xl hero-launch running" data-action="home.stop" data-id="${U.esc(inst.id)}">${U.icon('stop')}${U.esc(t('home.stop'))}</button>`;
    else launchBtn = `<button class="btn primary xl hero-launch" data-action="home.launch" data-id="${U.esc(inst.id)}">${U.icon('play')}${U.esc(inst.quickJoin ? t('home.launchQuickJoin') : t('home.launch'))}</button>`;

    let note;
    if (inst.locked) note = t('home.noteLocked');
    else if (inst.quickJoin && !running) note = t('home.noteQuickJoin', { addr: inst.quickJoin });
    else if (!account) note = t('home.noAccountNote');
    else if (!java) note = t('home.noJavaNote');
    else note = t('home.readyNote', { account: account.name, java: `Java ${java.major || '?'}` });
    const lastExit = state.lastExit && state.lastExit.instanceId === inst.id && state.lastExit.abnormal ? state.lastExit : null;

    const visibleTabs = instances.slice(0, 8);
    if (!visibleTabs.some(x => x.id === inst.id)) visibleTabs[visibleTabs.length - 1] = inst;
    const hero = `<section class="hero ${installing ? 'creating' : ''}" style="--hero-bg:${U.esc(bgUrl)}">
      <div class="hero-bg" style="background-image:url('${U.esc(bgUrl)}')"></div><div class="hero-veil"></div>
      <div class="hero-inner">
        <div class="hero-top">
          <div class="hero-switch" role="tablist" aria-label="${U.esc(t('home.switchInstance'))}">
            ${visibleTabs.map((x) => `<button class="hero-pick ${x.id === inst.id ? 'active' : ''}" role="tab" aria-selected="${x.id === inst.id}" data-action="home.switch" data-id="${U.esc(x.id)}" title="${U.esc(x.name)}"><span class="emoji">${U.esc(x.icon || '📦')}</span><span class="ellipsis">${U.esc(x.name)}</span>${x.playing ? '<i class="dot green"></i>' : ''}</button>`).join('')}
          </div>
          <button class="btn ghost sm" data-action="nav" data-route="instances">${U.icon('box')}${U.esc(t('home.manageInstances'))}</button>
        </div>
        <div class="hero-main">
          <div class="hero-emoji">${U.esc(inst.icon || '📦')}</div>
          <div class="grow">
            <div class="hero-badges">
              <span class="badge accent">${U.esc(inst.versionId || '—')}</span>
              <span class="badge">${U.icon('puzzle')}${U.esc(U.loaderText(inst.loader))}</span>
              ${inst.versionType && inst.versionType !== 'release' ? `<span class="badge">${U.esc(U.instanceTypeLabel(inst.versionType))}</span>` : ''}
              ${inst.favorite ? `<span class="badge gold">${U.icon('star')}${U.esc(t('inst.favorite'))}</span>` : ''}
              ${inst.locked ? `<span class="badge amber">${U.icon('lock')}${U.esc(t('inst.locked'))}</span>` : ''}
              ${inst.quickJoin ? `<span class="badge sky">${U.icon('server')}${U.esc(inst.quickJoin)}</span>` : ''}
              ${installing ? `<span class="badge amber">${U.icon('download')}${U.esc(t('home.installing'))}</span>` : ''}
              ${running ? `<span class="badge green"><i class="dot green"></i>${U.esc(t('home.running'))}</span>` : ''}
            </div>
            <h1 class="hero-name">${U.esc(inst.name)}</h1>
            <div class="hero-sub">${U.esc(inst.category || t('home.heroSub'))}${inst.tags && inst.tags.length ? ' · ' + U.esc(inst.tags.slice(0, 4).join(' · ')) : ''}</div>
            <div class="hero-meta">
              <span class="hm">${U.avatarHtml(account ? account.name : '?', 'sm')}${U.esc(account ? account.name : t('home.noAccountShort'))}</span>
              <span class="hm ${java ? '' : 'warn'}">${U.icon('cpu')}${U.esc(java ? `Java ${java.major || '?'} · ${java.vendor || 'Java'}` : t('home.javaMissing'))}</span>
              <span class="hm">${U.icon('puzzle')}${U.esc(t('home.modCount', { n: inst.modCount ?? 0 }))}</span>
              <span class="hm">${U.icon('clock')}${U.esc(inst.lastPlayed ? t('home.lastPlayed', { when: U.fmtRelative(inst.lastPlayed, state.lang) }) : t('home.neverPlayed'))}</span>
            </div>
          </div>
        </div>
        <div class="hero-foot">
          ${launchBtn}
          <div class="hero-launch-note">${lastExit ? `<b style="color:var(--amber)">${U.esc(t('home.abnormalTitle', { code: lastExit.code ?? '?' }))}</b><br>` : ''}${U.esc(note)}</div>
        </div>
      </div>
      ${installing ? `<div class="hero-loadbar"><i></i></div>` : ''}
    </section>`;

    const runCount = new Set([...instances.filter((x) => x.playing).map((x) => x.id), ...U.safeArr(state.boot.system?.runningInstances)]).size;
    const totalMods = instances.reduce((a, x) => a + (Number(x.modCount) || 0), 0);
    const stats = `<div class="stats-row stagger">
      ${statCard('box', '', instances.length, t('home.stat.instances'))}
      ${statCard('activity', 'rose', runCount, t('home.stat.running'))}
      ${statCard('puzzle', 'gold', totalMods, t('home.stat.mods'))}
      ${statCard('heart', 'sky', (state.boot.favorites || []).length, t('home.stat.favorites'))}
    </div>`;

    const recents = [...instances].sort((a, b) => {
      const ta = new Date(a.lastPlayed || a.updatedAt || 0).getTime() || 0, tb = new Date(b.lastPlayed || b.updatedAt || 0).getTime() || 0;
      return tb - ta;
    }).slice(0, 4);

    const recentList = recents.map((x) => `<div class="inst-mini" data-action="home.openInstance" data-id="${U.esc(x.id)}" role="button" tabindex="0">
        <span class="emoji-av sm">${U.esc(x.icon || '📦')}</span>
        <div class="grow"><div class="im-name ellipsis">${U.esc(x.name)}</div><div class="im-meta ellipsis">${U.esc(x.versionId)} · ${U.esc(U.loaderText(x.loader))} · ${U.esc(x.lastPlayed ? U.fmtRelative(x.lastPlayed, state.lang) : t('home.neverPlayed'))}</div></div>
        ${x.playing ? `<span class="playing-pulse"><i class="dot green"></i>${U.esc(t('home.running'))}</span>` : ''}
        ${x.installing ? `<span class="badge amber">${U.icon('download')}${U.esc(t('home.installing'))}</span>` : `<button class="btn sm soft" data-action="home.launchInstance" data-id="${U.esc(x.id)}">${U.icon('play')}${U.esc(t('home.launch'))}</button>`}
      </div>`).join('');

    const quick = [
      ['plus', t('home.quick.new'), t('home.quick.newSub'), 'instance.newWizard'],
      ['layers', t('home.quick.versions'), t('home.quick.versionsSub'), 'nav', 'versions'],
      ['grid', t('home.quick.resources'), t('home.quick.resourcesSub'), 'nav', 'resources'],
      ['upload', t('home.quick.mods'), t('home.quick.modsSub'), 'nav', 'mods'],
      ['user', t('home.quick.accounts'), t('home.quick.accountsSub'), 'nav', 'accounts'],
      ['activity', t('home.quick.diagnostics'), t('home.quick.diagnosticsSub'), 'nav', 'diagnostics'],
    ].map(([ic, label, sub, action, route]) => `<button class="quick-btn" data-action="${action}" ${route ? `data-route="${route}"` : ''}>${U.icon(ic)}<span>${U.esc(label)}<small>${U.esc(sub)}</small></span></button>`).join('');

    const recs = s.recs || { loading: false, loaded: false, error: '', hits: [] };
    let recBody;
    if (recs.loading && !recs.hits?.length) recBody = U.skeletonCards(4, 140);
    else if (recs.error) recBody = U.errorState(recs.error, 'home.retryRecs');
    else if (!recs.hits || !recs.hits.length) recBody = `<div class="rec-empty">${U.esc(t('home.recEmpty'))}</div>`;
    else recBody = `<div class="rec-scroll">${recs.hits.slice(0, 6).map((r) => `<div class="rec-card" data-action="res.open" data-source="${U.esc(r.source)}" data-project-id="${U.esc(r.projectId)}" data-project-type="${U.esc(r.projectType || 'modpack')}" role="button" tabindex="0">
        ${U.resIcon(r)}
        <div class="grow"><div class="rc-name ellipsis">${U.esc(r.name)}</div><div class="rc-meta ellipsis">${U.esc(r.author || '—')} · ${U.esc(t('res.downloadsShort', { n: U.fmtNum(r.downloads) }))}</div></div>
      </div>`).join('')}</div>`;

    const favBody = favEntries.length ? `<div class="recent-list">${favEntries.map((r) => `<div class="rec-card" data-action="res.open" data-source="${U.esc(r.source)}" data-project-id="${U.esc(r.projectId)}" data-project-type="${U.esc(r.projectType || 'mod')}" role="button" tabindex="0">
        ${U.resIcon(r)}
        <div class="grow"><div class="rc-name ellipsis">${U.esc(r.name)}</div><div class="rc-meta ellipsis">${U.esc(r.author || '—')} · ${U.esc(U.projectTypeLabel(r.projectType))}</div></div>
        <button class="icon-btn sm danger" data-action="fav.toggle" data-key="${U.esc(r.key || r.source + ':' + r.projectId)}" title="${U.esc(t('res.unfavorite'))}">${U.icon('heart')}</button>
      </div>`).join('')}</div>` : `<div class="rec-empty">${U.esc((state.boot.favorites || []).length ? t('home.favUncached', { n: (state.boot.favorites || []).length }) : t('home.noFavorites'))}</div>`;

    const notices = noticeCards(ctx);

    return `
    ${hero}${stats}
    ${homeSetupHtml(ctx, inst)}
    <div class="home-cols">
      <div class="home-main">
        ${U.sectionHead(t('home.recentInstances'), `<button class="link-btn" data-action="nav" data-route="instances">${U.esc(t('home.viewAll'))}${U.icon('arrow-right')}</button>`, 'history')}
        <div class="recent-list">${recentList}</div>
        ${U.sectionHead(t('home.quickActions'), '', 'sparkles')}
        <div class="quick-grid">${quick}</div>
        ${U.sectionHead(t('home.recommend'), `<button class="link-btn" data-action="nav" data-route="resources">${U.esc(t('home.viewAll'))}${U.icon('arrow-right')}</button>`, 'sparkles')}
        <div class="card pad" style="padding:14px">
          <div class="row between mb-12 wrap"><span class="tiny faint">${U.esc(t('home.recFromHint', { version: inst.versionId }))}</span><button class="icon-btn sm" data-action="home.retryRecs" title="${U.esc(t('common.refresh'))}">${U.icon('refresh')}</button></div>
          ${recBody}
        </div>
      </div>
      <aside class="home-side">
        <div class="card pad">
          <div class="row between"><div class="card-title">${U.icon('terminal')}${U.esc(t('home.gameStatus'))}</div><span class="badge ${running ? 'green' : ''}"><i class="dot ${running ? 'green' : ''}"></i>${U.esc(running ? t('home.running') : t('home.idle'))}</span></div>
          <div class="home-log mt-12">
            <div class="hl-head"><span>${U.esc(t('home.liveLog', { name: inst.name }))}</span><span>${U.esc(running ? t('home.streaming') : t('home.lastLines'))}</span></div>
            <div class="hl-body" id="home-log-body" data-instance-id="${U.esc(inst.id)}">${logs.length ? logs.slice(-14).map((l) => `<div>${U.esc(l)}</div>`).join('') : `<span class="empty-line">${U.esc(t('home.noLogs'))}</span>`}</div>
          </div>
          ${lastExit ? `<div class="warn-box mt-12">${U.icon('alert')}<div class="grow">${U.esc(t('home.abnormalMsg', { code: lastExit.code ?? '?' }))}<div class="mt-4"><button class="btn sm" data-action="nav" data-route="diagnostics">${U.icon('activity')}${U.esc(t('home.runDiagnostics'))}</button></div></div></div>` : ''}
        </div>
        <div class="card pad">
          <div class="row between"><div class="card-title">${U.icon('heart')}${U.esc(t('home.favorites'))}</div><button class="link-btn" data-action="nav" data-route="resources">${U.esc(t('home.browseResources'))}${U.icon('arrow-right')}</button></div>
          <div class="mt-12">${favBody}</div>
        </div>
        <div class="card pad">
          <div class="card-title">${U.icon('bell')}${U.esc(t('home.notices'))}</div>
          <div class="notice-list mt-12">${notices}</div>
        </div>
      </aside>
    </div>`;
  },

  actions: {
    'home.switch': (ctx, el) => { const s = ui('home', { recs: null, launching: '' }); s.instanceId = el.dataset.id || ''; ctx.rerender(); },
    'home.openInstance': (ctx, el) => { ctx.openLayer('instance-detail', { id: el.dataset.id, tab: 'overview' }); },
    'home.launch': async (ctx, el) => { await launchInstance(ctx, el.dataset.id); },
    'home.launchInstance': async (ctx, el) => { await launchInstance(ctx, el.dataset.id); },
    'home.stop': async (ctx, el) => {
      const id = el.dataset.id; const inst = ctx.instanceById(id); if (!inst) return;
      const ok = await ctx.confirm({ title: t('home.stopTitle'), message: t('home.stopMsg', { name: inst.name }), confirmLabel: t('home.stop'), danger: true, icon: 'stop' });
      if (!ok) return;
      try { await api.call('instances.kill', { id }); ctx.toast('success', t('toast.gameStopped', { name: inst.name })); inst.playing = false; ctx.rerender(); } catch (err) { ctx.toast('error', err.message); }
    },
    'home.retryRecs': async (ctx) => { const s = ui('home', { recs: null }); if (s.recs) { s.recs.loaded = false; s.recs.error = ''; } await PAGE.load(ctx, { force: true }); },
    'home.javaDownload': (ctx) => {
      const s = ui('home', { recs: null, launching: '' });
      const instanceId = ctx.pickInstance(s);
      ctx.openLayer('java-download', { imageType: 'jre', items: [], loading: true, loaded: false, error: '', instanceId });
      loadJavaCatalog(ctx);
    },
    'home.openSaves': async (ctx, el) => {
      try { await api.call('app.openFolder', { kind: 'saves', instanceId: el.dataset.id || '' }); }
      catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'java.retryCatalog': (ctx) => loadJavaCatalog(ctx),
    'java.download': async (ctx, el) => {
      const d = state.layer?.data;
      const major = Number(el.dataset.major) || 0;
      if (!d || !major || el.disabled) return;
      el.disabled = true;
      try {
        await api.call('java.install', { major, imageType: d.imageType || 'jre', instanceId: d.instanceId || '', setDefault: true });
        ctx.openLayer('tasks', {});
        ctx.toast('info', t('java.downloadStarted', { major }));
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
    },
  },
};

async function launchInstance(ctx, id) {
  const s = ui('home', { recs: null, launching: '' });
  const inst = ctx.instanceById(id);
  if (!inst) { ctx.toast('warning', t('toast.instanceMissing')); return; }
  if (inst.installing) { ctx.toast('warning', t('toast.instanceInstalling')); return; }
  if (inst.playing) { ctx.navigate('home'); return; }
  if (s.launching) return;
  s.launching = id;
  if (state.route === 'home') { s.instanceId = id; ctx.rerender(); }
  try {
    await api.call('instances.launch', { id });
    inst.playing = true;
    ctx.toast('success', t('toast.launching', { name: inst.name }));
  } catch (err) {
    const e = err;
    ctx.toast('error', e?.message || String(e));
    if (e && typeof e === 'object') e.__toasted = true;
    throw err;
  } finally {
    s.launching = '';
    ctx.rerender();
  }
}

function statCard(ic, cls, value, label) {
  return `<div class="card stat-card"><span class="stat-ico ${cls}">${U.icon(ic)}</span><div><div class="stat-value">${U.esc(value)}</div><div class="stat-label">${U.esc(label)}</div></div></div>`;
}

function noticeCards(ctx) {
  const version = state.boot.system?.appVersion || '—';
  const latest = state.boot.manifest?.latestRelease || '—';
  return [
    `<div class="notice-item"><span class="n-ico">${U.icon('sparkles')}</span><div><div class="n-title">${U.esc(t('home.notice.welcomeTitle'))}</div><div class="n-text">${U.esc(t('home.notice.welcomeText', { version }))}</div></div></div>`,
    `<div class="notice-item gold"><span class="n-ico">${U.icon('info')}</span><div><div class="n-title">${U.esc(t('home.notice.versionTitle'))}</div><div class="n-text">${U.esc(t('home.notice.versionText', { latest }))}</div></div></div>`,
    `<div class="notice-item rose"><span class="n-ico">${U.icon('shield')}</span><div><div class="n-title">${U.esc(t('home.notice.tipTitle'))}</div><div class="n-text">${U.esc(t('home.notice.tipText'))}</div></div></div>`,
  ].join('');
}

function renderOnboarding(ctx, s) {
  const bgUrl = ctx.backgroundUrlFor(state.settings);
  const steps = [
    ['1', t('home.onboard.step1Title'), t('home.onboard.step1Text')],
    ['2', t('home.onboard.step2Title'), t('home.onboard.step2Text')],
    ['3', t('home.onboard.step3Title'), t('home.onboard.step3Text')],
  ].map(([n, title, text]) => `<div class="step-tile"><div class="st-n">${n}</div><div class="st-title">${U.esc(title)}</div><div class="st-desc">${U.esc(text)}</div></div>`).join('');
  return `
    <section class="hero" style="min-height:360px">
      <div class="hero-bg" style="background-image:url('${U.esc(bgUrl)}')"></div><div class="hero-veil"></div>
      <div class="hero-inner" style="justify-content:center">
        <div class="hero-badges"><span class="badge accent">${U.icon('sparkles')}${U.esc(t('home.onboard.badge'))}</span></div>
        <h1 class="hero-name" style="font-size:clamp(30px,3.8vw,48px)">${U.esc(t('home.onboard.title'))}</h1>
        <p class="hero-sub" style="font-size:14.5px">${U.esc(t('home.onboard.sub'))}</p>
        <div class="hero-foot">
          <button class="btn primary xl hero-launch" data-action="instance.newWizard">${U.icon('plus')}${U.esc(t('home.onboard.create'))}</button>
          <button class="btn ghost lg" data-action="nav" data-route="versions" style="color:#f2f7fb">${U.icon('layers')}${U.esc(t('home.onboard.browse'))}</button>
        </div>
      </div>
    </section>
    <section class="home-intro">
      ${U.sectionHead(t('home.onboard.how'), '', 'sparkles')}
      <div class="steps-wide stagger">${steps}</div>
    </section>
    ${homeSetupHtml(ctx, null)}
    <div class="home-start">
      <div class="card pad">
        <div class="card-title">${U.icon('box')}${U.esc(t('home.onboard.noInstancesTitle'))}</div>
        <p class="card-desc">${U.esc(t('home.onboard.noInstancesText'))}</p>
        <div class="action-tiles mt-16">
          <button class="action-tile" data-action="instance.newWizard">${U.icon('plus')}<span>${U.esc(t('home.quick.new'))}<small>${U.esc(t('home.quick.newSub'))}</small></span></button>
          <button class="action-tile" data-action="nav" data-route="mods">${U.icon('upload')}<span>${U.esc(t('home.quick.mods'))}<small>${U.esc(t('home.quick.modsSub'))}</small></span></button>
          <button class="action-tile" data-action="nav" data-route="accounts">${U.icon('user')}<span>${U.esc(t('home.quick.accounts'))}<small>${U.esc(t('home.quick.accountsSub'))}</small></span></button>
        </div>
      </div>
      <div class="card pad">
        <div class="card-title">${U.icon('bell')}${U.esc(t('home.notices'))}</div>
        <div class="notice-list mt-12">${noticeCards(ctx)}</div>
      </div>
    </div>`;
}

const JAVA_MAJORS = [8, 11, 17, 21, 25];
let javaCatalogReq = 0;

async function loadJavaCatalog(ctx) {
  if (state.layer?.name !== 'java-download') return;
  const d = state.layer.data;
  const my = ++javaCatalogReq;
  d.loading = true; d.error = '';
  ctx.renderLayer();
  try {
    const res = await api.call('java.catalog', { majors: JAVA_MAJORS, imageType: d.imageType || 'jre' });
    if (my !== javaCatalogReq || state.layer?.name !== 'java-download' || state.layer.data !== d) return;
    d.items = Array.isArray(res?.items) ? res.items : [];
    d.loaded = true; d.loading = false;
    ctx.renderLayer();
  } catch (err) {
    if (my !== javaCatalogReq || state.layer?.name !== 'java-download' || state.layer.data !== d) return;
    d.loading = false; d.error = err?.message || String(err); d.loaded = true;
    ctx.renderLayer();
  }
}

const JAVA_LAYER = {
  render(ctx, d) {
    let body;
    if (d.loading && !(d.items || []).length) {
      body = `<div class="row gap-10 muted" style="padding:28px 4px"><span class="spinner"></span>${U.esc(t('java.loading'))}</div>`;
    } else if (d.error) {
      body = U.errorState(d.error, 'java.retryCatalog');
    } else {
      const items = (d.items || []).filter((x) => x.available !== false);
      const failed = (d.items || []).filter((x) => x.available === false);
      body = `<div class="java-download-list">${items.map((it) => {
        const installed = (state.boot.javas || []).find((j) => j.managed && Number(j.major) === Number(it.major));
        return `<div class="java-option">
          <span class="java-major">Java ${U.esc(it.major)}</span>
          <div class="grow"><div class="strong">${U.esc(it.version || '—')}</div>
            <div class="tiny faint">Eclipse Temurin ${U.esc((d.imageType || 'jre').toUpperCase())} · x64 Windows · ${U.esc(U.fmtBytes(it.size || 0))}</div>
            <div class="tiny faint">${U.esc(it.releaseName || '')}${it.updatedAt ? ' · ' + U.esc(String(it.updatedAt).slice(0, 10)) : ''}${installed ? ' · ' + U.esc(t('java.installedAt', { version: installed.version || '' })) : ''}</div></div>
          <button class="btn ${installed ? 'soft' : 'primary'} sm" data-action="java.download" data-major="${U.esc(it.major)}" ${d.downloading ? 'disabled' : ''}>${U.icon(installed ? 'check-circle' : 'download')}${U.esc(installed ? t('java.useInstalled') : t('java.download'))}</button>
        </div>`;
      }).join('') || U.emptyState({ iconName: 'download', title: t('java.empty'), text: t('java.emptyHint'), compact: true })}</div>
      ${failed.length ? `<div class="warn-box mt-12">${U.icon('alert')}<div class="grow"><div>${U.esc(t('java.someUnavailable'))}</div>${failed.map((x) => `<div class="tiny mt-4">Java ${U.esc(x.major)}：${U.esc(x.error || t('java.unavailable'))}</div>`).join('')}</div></div>` : ''}`;
    }
    return `<div class="modal wide" role="dialog" aria-modal="true" aria-label="${U.esc(t('java.title'))}">
      <div class="layer-head"><div class="layer-titles"><h2>${U.icon('cpu')} ${U.esc(t('java.title'))}</h2><div class="layer-sub">${U.esc(t('java.sub'))}</div></div><button class="icon-btn layer-x" data-action="layer.close" aria-label="${U.esc(t('common.close'))}">${U.icon('x')}</button></div>
      <div class="layer-body">${body}
        <div class="info-box mt-16">${U.icon('shield')}<div>${U.esc(t('java.sourceNote'))}</div></div>
      </div>
      <div class="layer-foot"><div class="foot-left tiny faint">${U.icon('download')}<span>${U.esc(t('java.footNote'))}</span></div><button class="btn ghost" data-action="layer.close">${U.esc(t('common.close'))}</button></div>
    </div>`;
  },
};

function homeSetupHtml(ctx, inst) {
  const settings = state.settings || {};
  const javas = state.boot.javas || [];
  const selected = inst ? (inst.javaPath || '') : '';
  const globalJava = javas.find((j) => j.path === settings.javaPath) || javas.find((j) => j.isDefault) || javas[0] || null;
  const activeJava = javas.find((j) => j.path === (inst?.javaPath || settings.javaPath)) || javas.find((j) => j.isDefault) || javas[0] || null;
  const globalLabel = globalJava ? `Java ${globalJava.major || '?'} · ${globalJava.vendor || 'Java'}` : t('home.java.autoDetect');
  const options = javas.map((j) => `<option value="${U.esc(j.path)}" ${selected === j.path ? 'selected' : ''}>Java ${U.esc(j.major || '?')} · ${U.esc(j.vendor || 'Java')}${j.managed ? ' · ' + U.esc(t('home.java.downloaded')) : ''}</option>`).join('');
  const customSelected = selected && !javas.some((j) => j.path === selected)
    ? `<option value="${U.esc(selected)}" selected>${U.esc(t('home.java.customPath'))} · ${U.esc(shortPath(selected, 34))}</option>` : '';
  const javaSelect = inst ? `<select class="select" id="home-java-select" data-focus="home-java-select" data-change="home.javaSelect" aria-label="${U.esc(t('home.java.select'))}"><option value="" ${selected === '' ? 'selected' : ''}>${U.esc(t('home.java.followGlobal', { name: globalLabel }))}</option>${customSelected}${options}</select>` : `<div class="info-box">${U.icon('info')}<div>${U.esc(t('home.java.noInstanceHint'))}</div></div>`;

  const recommendedMax = Number(state.boot.system?.recommendedMaxMb) || 4096;
  const hasInstMax = inst && inst.memoryMaxMb != null && Number.isFinite(Number(inst.memoryMaxMb));
  const hasInstMin = inst && inst.memoryMinMb != null && Number.isFinite(Number(inst.memoryMinMb));
  let effMax = settings.autoMemory !== false && !hasInstMax ? recommendedMax : Number(settings.memoryMaxMb) || 4096;
  if (hasInstMax) effMax = Number(inst.memoryMaxMb);
  let effMin = settings.autoMemory !== false && !hasInstMin ? Math.min(512, effMax) : Number(settings.memoryMinMb) || 512;
  if (hasInstMin) effMin = Number(inst.memoryMinMb);
  if (effMin > effMax) effMin = effMax;
  if (settings.lockMemory) effMin = effMax;
  const gamePath = inst?.gameDir || t('home.tools.noInstance');
  const savesNote = inst?.gameDir ? `${inst.gameDir.replace(/[\\/]+$/, '')}\\saves` : '';

  return `<div class="home-tools">
    <section class="card pad home-tool">
      <div class="ht-head"><span class="ht-ico">${U.icon('folder')}</span><div><div class="card-title">${U.esc(t('home.tools.mcTitle'))}</div><div class="ht-desc">${U.esc(t('home.tools.mcDesc'))}</div></div></div>
      <div class="path-box ht-path" title="${U.esc(gamePath)}"><span class="grow ellipsis">${U.esc(gamePath)}</span></div>
      <div class="ht-actions">
        <button class="btn primary sm" data-action="instance.newWizard" data-custom-dir="1">${U.icon('plus')}${U.esc(t('home.tools.newMc'))}</button>
        ${inst ? `<button class="btn ghost sm" data-action="home.openSaves" data-id="${U.esc(inst.id)}">${U.icon('save')}${U.esc(t('home.tools.openSaves'))}</button>` : ''}
        <span class="badge green">${U.icon('shield')}${U.esc(t('home.tools.savesIsolated'))}</span>
      </div>
      <div class="hint ht-note">${U.esc(t('home.tools.mcHint'))}${savesNote ? `<div class="ellipsis" title="${U.esc(savesNote)}">${U.esc(shortPath(savesNote, 42))}</div>` : ''}</div>
    </section>
    <section class="card pad home-tool">
      <div class="ht-head"><span class="ht-ico">${U.icon('cpu')}</span><div><div class="card-title">${U.esc(t('home.tools.javaTitle'))}</div><div class="ht-desc">${U.esc(t('home.tools.javaDesc'))}</div></div></div>
      ${javaSelect}
      <div class="ht-actions">
        <button class="btn sm" data-action="home.javaDownload">${U.icon('download')}${U.esc(t('home.tools.javaDownload'))}</button>
        <span class="badge ${activeJava ? 'green' : 'amber'}">${U.icon('cpu')}<span class="ellipsis" title="${U.esc(activeJava?.vendor || '')}">${U.esc(activeJava ? `Java ${activeJava.major || '?'} · ${activeJava.vendor || 'Java'}` : t('home.javaMissing'))}</span></span>
      </div>
      <div class="hint ht-note">${U.esc(t('home.java.hint'))}</div>
    </section>
    <section class="card pad home-tool">
      <div class="ht-head"><span class="ht-ico">${U.icon('memory')}</span><div><div class="card-title">${U.esc(t('home.tools.memTitle'))}</div><div class="ht-desc">${U.esc(t('home.tools.memDesc'))}</div></div></div>
      <div class="ht-checks">
        <label class="check"><input type="checkbox" data-change="home.memAuto" ${settings.autoMemory !== false ? 'checked' : ''}><span>${U.esc(t('home.mem.auto'))}</span></label>
        <label class="check"><input type="checkbox" data-change="home.memOptimize" ${settings.memoryOptimize !== false ? 'checked' : ''}><span>${U.esc(t('home.mem.optimize'))}</span></label>
        <label class="check"><input type="checkbox" data-change="home.memLock" ${settings.lockMemory ? 'checked' : ''}><span>${U.esc(t('home.mem.lock'))}</span></label>
      </div>
      <div class="ht-mem"><span class="badge accent">${U.icon('memory')}${U.esc(t('home.mem.effective', { min: Math.round(effMin), max: Math.round(effMax) }))}</span><span class="tiny faint">${U.esc(t('home.mem.hint'))}</span></div>
    </section>
  </div>`;
}

function shortPath(path, max = 36) {
  const s = String(path || '');
  if (s.length <= max) return s;
  return `${s.slice(0, 10)}…${s.slice(-(max - 11))}`;
}

PAGE.changes = {
  'home.javaSelect': async (ctx, el) => {
    const s = ui('home', { recs: null, launching: '' });
    const inst = ctx.instanceById(ctx.pickInstance(s));
    if (!inst) return;
    try {
      await api.call('instances.update', { id: inst.id, patch: { javaPath: el.value || '' } });
      await ctx.refreshBootstrap();
      ctx.toast('success', t('toast.javaSelected'));
    } catch (err) { ctx.toast('error', err?.message || String(err)); ctx.rerender(); }
  },
  'home.memAuto': async (ctx, el) => { try { await ctx.persistSettings({ autoMemory: !!el.checked }, { rerender: true }); } catch { /* toast handled */ } },
  'home.memOptimize': async (ctx, el) => { try { await ctx.persistSettings({ memoryOptimize: !!el.checked }, { rerender: true }); } catch { /* toast handled */ } },
  'home.memLock': async (ctx, el) => { try { await ctx.persistSettings({ lockMemory: !!el.checked }, { rerender: true }); } catch { /* toast handled */ } },
};

PAGE.layers = { 'java-download': JAVA_LAYER };

export default PAGE;
