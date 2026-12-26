// Accounts — multi-account cards, offline / Microsoft / Yggdrasil add flows
// (device-code + legacy password + profile picker) and per-instance auth.
import { api } from '../api.js';
import { state, ui } from '../store.js';
import { t } from '../i18n.js';
import * as U from '../ui.js';

const pollers = new Map();
let ticker = null;

function acctDefaults() {
  return {
    step: 'choose', busy: false, error: '',
    offlineName: '', offlineError: '',
    flowKind: '', flowId: '', userCode: '', verificationUri: '', expiresIn: 0, interval: 5,
    message: '', deadlineAt: 0, status: '', account: null, msMode: 'device',
    tab: 'connect', server: '', yggClientId: '', email: '', password: '', profiles: [], serverName: '',
  };
}

function openAccountAdd(ctx) {
  state.layer = { name: 'account-add', data: acctDefaults() };
  ctx.renderLayer();
}

function stopPoller(flowId) {
  const p = pollers.get(flowId);
  if (p) { clearInterval(p.interval); clearTimeout(p.timeout); pollers.delete(flowId); }
  for (const [id, val] of [...pollers.entries()]) {
    if (id !== flowId) { clearInterval(val.interval); clearTimeout(val.timeout); pollers.delete(id); }
  }
}

function ensureTicker(ctx) {
  if (ticker) return;
  ticker = setInterval(() => {
    const el = document.querySelector('[data-auth-remaining]'); if (!el) return;
    const d = state.layer?.name === 'account-add' ? state.layer.data : null; if (!d || !d.deadlineAt) return;
    el.textContent = U.fmtClock(Math.max(0, Math.ceil((d.deadlineAt - Date.now()) / 1000)));
  }, 500);
}

function startPolling(ctx, flowId, kind, intervalSec) {
  stopPoller(flowId);
  const ivMs = Math.max(2000, (Number(intervalSec) || 5) * 1000);
  const poll = async () => {
    try {
      const res = await api.call(kind === 'ms' ? 'accounts.msStatus' : 'accounts.yggStatus', { flowId });
      handleAuthStatus(ctx, flowId, res?.status || 'pending', res?.error || '', res?.account || null, 'poll');
    } catch (err) { /* transient polling errors are expected; keep trying until the countdown expires */ }
  };
  const interval = setInterval(poll, ivMs);
  const capMs = (Number(kind === 'ygg' ? 900 : 900)) * 1000;
  const timeout = setTimeout(() => { stopPoller(flowId); handleAuthStatus(ctx, flowId, 'expired', t('auth.expired'), null, 'poll'); }, capMs);
  pollers.set(flowId, { interval, timeout, kind });
}

function applyAccountsResult(res) {
  if (!res) return;
  if (Array.isArray(res.accounts)) state.boot.accounts = res.accounts;
  if (res.activeAccountId !== undefined) state.boot.activeAccountId = res.activeAccountId;
  if (res.account) {
    const i = state.boot.accounts.findIndex((a) => a.id === res.account.id);
    if (i >= 0) state.boot.accounts[i] = { ...state.boot.accounts[i], ...res.account }; else state.boot.accounts.push(res.account);
  }
  if (state.boot.accounts.length && (!state.boot.activeAccountId || !state.boot.accounts.some((a) => a.id === state.boot.activeAccountId))) state.boot.activeAccountId = state.boot.accounts[0].id;
}

async function finishAccount(ctx, d, account) {
  if (d) { d.step = 'done'; d.account = account || d.account || null; d.status = 'success'; d.error = ''; d.busy = false; d.flowId = ''; }
  ctx.toast('success', t('toast.accountAdded', { name: account?.name || '' }));
  try { await ctx.refreshBootstrap(); } catch { /* already toasted */ }
  if (d && state.boot.accounts.length && !state.boot.accounts.some((a) => a.id === (account?.id || d.account?.id))) {
    if (account) state.boot.accounts.push(account);
  }
  if (state.layer?.name === 'account-add' && state.layer.data === d) ctx.renderLayer();
}

function handleAuthStatus(ctx, flowId, status, error, account, source) {
  const d = state.layer?.name === 'account-add' ? state.layer.data : null;
  const matches = !!(d && d.flowId && d.flowId === flowId);
  const st = String(status || '').toLowerCase();
  if (st === 'pending' || st === 'waiting' || st === 'authorization_pending') {
    if (matches && d.status !== 'pending') { d.status = 'pending'; if (state.layer?.data === d) ctx.renderLayer(); }
    return;
  }
  if (st === 'success' || st === 'ok' || st === 'complete' || st === 'completed') {
    stopPoller(flowId);
    if (matches) { finishAccount(ctx, d, account); return; }
    if (account) { ctx.toast('success', t('toast.accountAdded', { name: account.name })); }
    ctx.refreshBootstrap();
    return;
  }
  // error / expired / cancelled
  if (st === 'error' || st === 'expired' || st === 'cancelled' || st === 'canceled' || st === 'denied') {
    stopPoller(flowId);
    if (matches) {
      d.status = st; d.busy = false;
      d.error = error || (st === 'expired' ? t('auth.expired') : st === 'cancelled' ? t('auth.cancelled') : t('auth.failed'));
      if (state.layer?.data === d) ctx.renderLayer();
    }
  }
}

/* ============================================================ add layer UI */
function codeStepHtml(ctx, d, kind) {
  const remaining = d.deadlineAt ? Math.max(0, Math.ceil((d.deadlineAt - Date.now()) / 1000)) : 0;
  const failed = ['error', 'expired', 'cancelled', 'canceled', 'denied'].includes(d.status);
  const oauthMs = kind === 'ms' && d.msMode === 'oauth';
  const title = oauthMs ? t('acct.ms.oauthTitle') : (kind === 'ms' ? t('acct.ms.codeTitle') : t('acct.ygg.codeTitle'));
  const steps = kind === 'ms'
    ? (oauthMs ? [t('acct.ms.oauthStep1'), t('acct.ms.oauthStep2'), t('acct.ms.oauthStep3')]
               : [t('acct.ms.codeStep1'), t('acct.ms.codeStep2'), t('acct.ms.codeStep3')])
    : [t('acct.ygg.codeStep1'), t('acct.ygg.codeStep2'), t('acct.ygg.codeStep3')];
  const codeBlock = oauthMs
    ? `<div class="info-box mb-12">${U.icon('external')}<div>${U.esc(t('acct.ms.oauthAutoNote'))}</div></div>
       <div class="code-actions"><button class="btn primary" data-action="account.openVerify">${U.icon('external')}${U.esc(t('auth.openVerify'))}</button><button class="btn sm" data-action="account.copyLink">${U.icon('copy')}${U.esc(t('common.copy'))}</button></div>`
    : `<div class="code-display">
      <div class="code" aria-label="${U.esc(t('auth.userCode'))}">${U.esc(d.userCode || '—')}</div>
      <div class="code-actions"><button class="btn sm" data-action="account.copyCode">${U.icon('copy')}${U.esc(t('auth.copyCode'))}</button><button class="btn sm primary" data-action="account.openVerify">${U.icon('external')}${U.esc(t('auth.openVerify'))}</button></div>
    </div>`;
  return `<div>
    <div class="row gap-12 mb-12">${kind === 'ms' ? '<img src="assets/icon.svg" width="44" height="44" alt="">' : U.icon('server')}<div><div class="strong" style="font-size:14px">${kind === 'ms' ? 'Hite Birth Craft Launcher' : U.esc(title)}</div><div class="tiny faint">${U.esc(d.serverName ? t('acct.ygg.atServer', { server: d.serverName }) : title)}</div></div></div>
    <div class="auth-steps">${steps.map((s, i) => `<div class="auth-step"><span class="n">${i + 1}</span><span>${U.esc(s)}</span></div>`).join('')}</div>
    ${codeBlock}
    <div class="row between wrap gap-8 mt-8">
      <div class="auth-wait">${failed ? `${U.icon('alert')}<span class="hint err">${U.esc(d.error || t('auth.failed'))}</span>` : `<span class="spinner"></span><span>${U.esc(d.message || t('auth.waiting'))}</span>`}</div>
      <div class="tiny faint">${U.icon('clock')} ${U.esc(t('auth.expiresIn'))} <b class="mono" data-auth-remaining>${U.fmtClock(remaining)}</b></div>
    </div>
    ${failed ? `<div class="hint mt-12">${U.esc(t('auth.retryHint'))}</div>` : `<div class="hint mt-12">${U.esc(t('auth.autoNote'))}</div>`}
    ${d.verificationUri ? `<div class="path-box mt-12"><span class="grow">${U.esc(d.verificationUri)}</span></div>` : ''}
  </div>`;
}

function addLayerRender(ctx, d) {
  let title = t('acct.add.title'), sub = t('acct.add.sub'), body = '', foot = '';
  const closeBtn = `<button class="icon-btn layer-x" data-action="layer.close" aria-label="${U.esc(t('common.close'))}">${U.icon('x')}</button>`;
  const errBox = d.error ? `<div class="error-box mb-12">${U.icon('alert')}<div class="break">${U.esc(d.error)}</div></div>` : '';

  if (d.step === 'choose') {
    body = `<div class="choice-grid">
      <button class="choice-card" data-action="account.choose" data-kind="offline"><span class="cc-ico">${U.icon('user')}</span><span class="cc-name">${U.esc(t('acct.type.offline'))}</span><span class="cc-desc">${U.esc(t('acct.add.offlineDesc'))}</span></button>
      <button class="choice-card ms" data-action="account.choose" data-kind="microsoft"><span class="cc-ico">${U.icon('shield')}</span><span class="cc-name">${U.esc(t('acct.type.microsoft'))}</span><span class="cc-desc">${U.esc(t('acct.add.msDesc'))}</span></button>
      <button class="choice-card ygg" data-action="account.choose" data-kind="yggdrasil"><span class="cc-ico">${U.icon('server')}</span><span class="cc-name">${U.esc(t('acct.type.yggdrasil'))}</span><span class="cc-desc">${U.esc(t('acct.add.yggDesc'))}</span></button>
    </div>
    <div class="info-box mt-16">${U.icon('shield')}<div>${U.esc(t('acct.add.securityNote'))}</div></div>`;
    foot = `<button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button>`;
  } else if (d.step === 'offline') {
    title = t('acct.offline.title'); sub = t('acct.offline.sub');
    body = `<div class="field"><label class="label" for="acc-offline-name">${U.esc(t('acct.offline.name'))}</label>
        <input class="input" id="acc-offline-name" type="text" maxlength="16" autocomplete="off" spellcheck="false" data-focus="acc-offline-name" data-input="account.offlineName" value="${U.esc(d.offlineName)}" placeholder="${U.esc(t('acct.offline.placeholder'))}">
        <span class="hint">${U.esc(t('acct.offline.hint'))}</span></div>
      ${d.offlineError ? `<div class="error-box mt-12">${U.icon('alert')}<div>${U.esc(d.offlineError)}</div></div>` : ''}
      <div class="info-box mt-16">${U.icon('info')}<div>${U.esc(t('acct.offline.note'))}</div></div>`;
    foot = `<div class="foot-left"><button class="btn ghost" data-action="account.back">${U.icon('chevron-left')}${U.esc(t('wizard.back'))}</button></div><button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button><button class="btn primary ${d.busy ? 'loading' : ''}" data-action="account.addOffline" ${d.busy ? 'disabled' : ''} data-focus="acc-offline-submit">${U.icon('plus')}${U.esc(t('acct.offline.submit'))}</button>`;
  } else if (d.step === 'microsoft') {
    title = t('acct.ms.title'); sub = t('acct.ms.sub');
    body = `<div class="auth-steps"><div class="auth-step"><span class="n">1</span><span>${U.esc(t('acct.ms.intro1'))}</span></div><div class="auth-step"><span class="n">2</span><span>${U.esc(t('acct.ms.intro2'))}</span></div><div class="auth-step"><span class="n">3</span><span>${U.esc(t('acct.ms.intro3'))}</span></div></div>
      <div class="info-box mb-12"><img src="assets/icon.svg" width="40" height="40" alt=""><div><strong>Hite Birth Craft Launcher</strong><br>${U.esc(t('acct.ms.registration'))}</div></div>
      ${errBox}
      <div class="info-box">${U.icon('info')}<div>${U.esc(t('acct.ms.privacyNote'))}</div></div>`;
    const customOauth = !!(state.settings.microsoftClientId || '').trim();
    const customOauthBtn = customOauth
      ? `<button class="btn ghost" data-action="account.msStart" data-mode="oauth" ${d.busy ? 'disabled' : ''}>${U.icon('external')}${U.esc(t('acct.ms.startCustomBrowser'))}</button>`
      : '';
    foot = `<div class="foot-left"><button class="btn ghost" data-action="account.back">${U.icon('chevron-left')}${U.esc(t('wizard.back'))}</button></div><button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button>${customOauthBtn}<button class="btn primary ${d.busy ? 'loading' : ''}" data-action="account.msStart" data-mode="device" ${d.busy ? 'disabled' : ''} data-focus="acc-ms-start">${d.busy ? '<span class="spinner"></span>' : U.icon('shield')}${U.esc(t('acct.ms.startDevice'))}</button>`;
  } else if (d.step === 'mscode') {
    title = t('acct.ms.title'); sub = t(d.msMode === 'oauth' ? t('acct.ms.oauthSub') : t('acct.ms.codeSub'));
    body = codeStepHtml(ctx, d, 'ms');
    const failed = ['error', 'expired', 'cancelled', 'canceled'].includes(d.status);
    foot = `<div class="foot-left">${U.icon('shield')}<span>${U.esc(t('acct.ms.footHint'))}</span></div><button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button>${failed ? `<button class="btn primary" data-action="account.restartFlow">${U.icon('refresh')}${U.esc(t('auth.restart'))}</button>` : ''}`;
  } else if (d.step === 'yggdrasil') {
    title = t('acct.ygg.title'); sub = t('acct.ygg.sub');
    const tabs = U.segmented([{ value: 'connect', label: t('acct.ygg.tabConnect') }, { value: 'legacy', label: t('acct.ygg.tabLegacy') }], d.tab, 'account.yggTab', { small: true });
    let panel = '';
    if (d.tab === 'legacy') {
      panel = `<div class="field mb-12"><label class="label" for="acc-ygg-server">${U.esc(t('acct.ygg.server'))}</label><input class="input mono" id="acc-ygg-server" type="text" autocomplete="off" spellcheck="false" data-focus="acc-ygg-server" data-input="account.yggServer" value="${U.esc(d.server)}" placeholder="https://auth.example.com"></div>
        <div class="form-grid"><div class="field"><label class="label" for="acc-ygg-email">${U.esc(t('acct.ygg.email'))}</label><input class="input" id="acc-ygg-email" type="text" autocomplete="off" spellcheck="false" data-focus="acc-ygg-email" data-input="account.yggEmail" value="${U.esc(d.email)}" placeholder="email@example.com"></div>
        <div class="field"><label class="label" for="acc-ygg-pass">${U.esc(t('acct.ygg.password'))}</label><div class="secret-wrap"><input class="input" id="acc-ygg-pass" type="password" autocomplete="off" data-focus="acc-ygg-pass" data-input="account.yggPassword" value="${U.esc(d.password)}" placeholder="••••••••"><button type="button" class="icon-btn sm" data-action="account.togglePwd" aria-label="${U.esc(t('acct.ygg.showPassword'))}">${U.icon('eye')}</button></div></div></div>
        <div class="info-box mt-12">${U.icon('info')}<div>${U.esc(t('acct.ygg.legacyNote'))}</div></div>`;
    } else {
      panel = `<div class="field mb-12"><label class="label" for="acc-ygg-server">${U.esc(t('acct.ygg.server'))}</label><input class="input mono" id="acc-ygg-server" type="text" autocomplete="off" spellcheck="false" data-focus="acc-ygg-server" data-input="account.yggServer" value="${U.esc(d.server)}" placeholder="${U.esc(t('acct.ygg.connectPlaceholder'))}"><span class="hint">${U.esc(t('acct.ygg.connectHint'))}</span></div>
        <details class="sub-card mb-12" ${d.yggClientId ? 'open' : ''}><summary class="small strong" style="cursor:pointer">${U.esc(t('acct.ygg.clientIdOptional'))}</summary>
          <div class="field mt-12"><label class="label" for="acc-ygg-client">Client ID <span class="opt">${U.esc(t('common.optional'))}</span></label><input class="input mono" id="acc-ygg-client" type="text" autocomplete="off" spellcheck="false" data-focus="acc-ygg-client" data-input="account.yggClientId" value="${U.esc(d.yggClientId || '')}" placeholder="${U.esc(t('acct.ygg.clientIdPlaceholder'))}"><span class="hint">${U.esc(t('acct.ygg.clientIdHint'))}</span></div>
        </details>
        <div class="info-box">${U.icon('shield')}<div>${U.esc(t('acct.ygg.connectNote'))}</div></div>`;
    }
    body = `<div class="mb-12">${tabs}</div>${errBox}${d.clientIdRequired ? `<div class="hint warn mb-12">${U.esc(t('acct.ygg.clientIdRequiredHint'))}</div>` : ''}${panel}`;
    const primaryAction = d.tab === 'legacy' ? 'account.yggLogin' : 'account.yggConnectStart';
    const primaryLabel = d.tab === 'legacy' ? t('acct.ygg.login') : t('acct.ygg.connectStart');
    foot = `<div class="foot-left"><button class="btn ghost" data-action="account.back">${U.icon('chevron-left')}${U.esc(t('wizard.back'))}</button></div><button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button><button class="btn primary ${d.busy ? 'loading' : ''}" data-action="${primaryAction}" ${d.busy ? 'disabled' : ''} data-focus="acc-ygg-submit">${d.busy ? '<span class="spinner"></span>' : U.icon(d.tab === 'legacy' ? 'login' : 'shield')}${U.esc(primaryLabel)}</button>`;
  } else if (d.step === 'yggcode') {
    title = t('acct.ygg.title'); sub = t('acct.ygg.codeSub');
    body = codeStepHtml(ctx, d, 'ygg');
    const failed = ['error', 'expired', 'cancelled', 'canceled'].includes(d.status);
    foot = `<div class="foot-left">${U.icon('server')}<span>${U.esc(d.serverName || d.server || '')}</span></div><button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button>${failed ? `<button class="btn primary" data-action="account.restartFlow">${U.icon('refresh')}${U.esc(t('auth.restart'))}</button>` : ''}`;
  } else if (d.step === 'yggprofiles') {
    title = t('acct.ygg.profileTitle'); sub = t('acct.ygg.profileSub');
    body = `${errBox}<div class="tiny faint mb-8">${U.esc(d.serverName || d.server || '')}</div>
      <div class="profile-list">${(d.profiles || []).map((p) => `<button type="button" class="profile-option" data-action="account.yggPickProfile" data-id="${U.esc(p.id)}" ${d.busy ? 'disabled' : ''}>${U.avatarHtml(p.name || '?')}<span class="grow"><span class="strong" style="font-size:13px;display:block">${U.esc(p.name || p.id)}</span><span class="tiny faint mono">${U.esc(p.id)}</span></span>${U.icon('arrow-right')}</button>`).join('') || `<div class="rel-empty-group">${U.esc(t('acct.ygg.noProfiles'))}</div>`}</div>`;
    foot = `<div class="foot-left">${U.icon('info')}<span>${U.esc(t('acct.ygg.profileFoot'))}</span></div><button class="btn ghost" data-action="layer.close">${U.esc(t('common.cancel'))}</button>`;
  } else if (d.step === 'done') {
    title = t('acct.done.title'); sub = t('acct.done.sub');
    const acc = d.account || null;
    body = `<div class="create-result"><div class="big-check">${U.icon('check', 'xl')}</div><h3 style="font-size:18px;font-weight:670">${U.esc(t('acct.done.heading', { name: acc?.name || '' }))}</h3>
      <p class="muted small mt-8">${U.esc(t('acct.done.text'))}</p>
      ${acc ? `<div class="row gap-10 mt-16" style="justify-content:center">${U.avatarHtml(acc.name)}<div style="text-align:left"><div class="strong">${U.esc(acc.name)}</div><div class="tiny faint">${U.esc(U.accountTypeLabel(acc.type))}${acc.server ? ' · ' + U.esc(acc.server) : ''}</div></div></div>` : ''}</div>`;
    foot = `<button class="btn" data-action="account.addAnother">${U.icon('plus')}${U.esc(t('acct.done.another'))}</button><button class="btn primary" data-action="layer.close" data-focus="acc-done">${U.icon('check')}${U.esc(t('common.done'))}</button>`;
  }

  return `<div class="modal ${d.step === 'mscode' || d.step === 'yggcode' ? 'narrow' : ''}" role="dialog" aria-modal="true" aria-label="${U.esc(title)}" style="${d.step === 'mscode' || d.step === 'yggcode' ? 'width:min(520px,100%)' : ''}">
    <div class="layer-head"><div class="layer-titles"><h2>${U.icon('user')} ${U.esc(title)}</h2><div class="layer-sub">${U.esc(sub)}</div></div>${closeBtn}</div>
    <div class="layer-body">${body}</div>
    <div class="layer-foot">${foot}</div>
  </div>`;
}

const ADD_LAYER = {
  render: (ctx, d) => addLayerRender(ctx, d),
  afterRender(ctx, d) { if (d.step === 'mscode' || d.step === 'yggcode') ensureTicker(ctx); },
  onClose(ctx, d) {
    if (!d) return;
    const fid = d.flowId;
    if (fid) {
      stopPoller(fid);
      if (['mscode', 'yggcode', 'yggprofiles'].includes(d.step)) { d.flowId = ''; api.call('accounts.cancelFlow', { flowId: fid }).catch(() => {}); }
    }
    if (d.step === 'choose' || d.step === 'offline' || d.step === 'done') { const pending = pollers.keys(); for (const id of [...pending]) stopPoller(id); }
  },
};

/* ================================================================ page */
const PAGE = {
  title: 'nav.accounts', icon: 'user',

  onEvent(ctx, ev, data) {
    if (ev === 'auth.status') handleAuthStatus(ctx, data?.flowId, data?.status, data?.message, null, 'event');
    else if (ev === 'auth.complete') {
      if (data?.ok) handleAuthStatus(ctx, data?.flowId, 'success', '', data?.account || null, 'event');
      else handleAuthStatus(ctx, data?.flowId, 'error', data?.error || t('auth.failed'), null, 'event');
    }
  },

  render(ctx) {
    const accounts = state.boot.accounts || [];
    const instances = state.boot.instances || [];
    const activeId = state.boot.activeAccountId;
    const activeAcc = accounts.find((a) => a.id === activeId) || accounts[0] || null;
    const head = U.pageHead(t('accounts.eyebrow'), t('accounts.title'), t('accounts.sub'), `<button class="btn primary" data-action="account.openAdd" data-focus="acct-add">${U.icon('plus')}${U.esc(t('acct.add.title'))}</button>`);

    const cards = accounts.map((a) => {
      const active = a.id === state.boot.activeAccountId;
      const status = a.status || 'ok';
      const profilesTxt = (a.profiles || []).length ? `${(a.profiles || []).find((p) => p.id === a.selectedProfileId)?.name || a.profiles[0].name} (${(a.profiles || []).length})` : '—';
      return `<article class="card acct-card ${active ? 'active' : ''}">
        ${active ? `<span class="acct-ribbon">${U.esc(t('acct.primary'))}</span>` : ''}
        <div class="acct-top">${U.avatarHtml(a.name, 'round')}<div class="grow"><div class="acct-name">${U.esc(a.name || '—')}</div><div class="acct-badges"><span class="badge ${a.type === 'microsoft' ? 'sky' : a.type === 'offline' ? '' : 'rose'}">${U.icon(a.type === 'microsoft' ? 'shield' : a.type === 'offline' ? 'user' : 'server')}${U.esc(U.accountTypeLabel(a.type))}</span>${U.accountStatusBadge(a)}</div></div></div>
        <div class="acct-info">
          ${a.email ? `<div class="ai-row"><span class="ai-k">${U.esc(t('acct.email'))}</span><span class="ai-v">${U.esc(a.email)}</span></div>` : ''}
          ${a.server ? `<div class="ai-row"><span class="ai-k">${U.esc(t('acct.server'))}</span><span class="ai-v">${U.esc(a.server)}</span></div>` : ''}
          <div class="ai-row"><span class="ai-k">UUID</span><span class="ai-v">${U.esc(U.shortUuid(a.uuid))}</span></div>
          ${(a.profiles || []).length ? `<div class="ai-row"><span class="ai-k">${U.esc(t('acct.profile'))}</span><span class="ai-v">${U.esc(profilesTxt)}</span></div>` : ''}
          ${a.expiresAt ? `<div class="ai-row"><span class="ai-k">${U.esc(t('acct.expires'))}</span><span class="ai-v">${U.esc(U.fmtDate(new Date(a.expiresAt).toISOString(), state.lang))}</span></div>` : ''}
          <div class="ai-row"><span class="ai-k">${U.esc(t('acct.lastUsed'))}</span><span class="ai-v">${U.esc(a.lastUsed ? U.fmtRelative(a.lastUsed, state.lang) : '—')}</span></div>
        </div>
        <div class="acct-foot">
          ${active ? `<span class="badge accent">${U.icon('check')}${U.esc(t('acct.primary'))}</span>` : `<button class="btn sm soft" data-action="account.setActive" data-id="${U.esc(a.id)}">${U.icon('login')}${U.esc(t('acct.setActive'))}</button>`}
          <span class="grow"></span>
          <button class="btn sm ghost danger" data-action="account.remove" data-id="${U.esc(a.id)}">${U.icon('trash')}${U.esc(t('acct.remove'))}</button>
        </div>
      </article>`;
    }).join('');

    const accountsSection = accounts.length
      ? `<div class="acct-grid stagger">${cards}</div>`
      : U.emptyState({ iconName: 'user', title: t('accounts.emptyTitle'), text: t('accounts.emptyText'), actions: `<button class="btn primary lg" data-action="account.openAdd">${U.icon('plus')}${U.esc(t('acct.add.title'))}</button>` });

    const rows = instances.map((inst) => {
      const eff = inst.authProfileId ? accounts.find((a) => a.id === inst.authProfileId) : activeAcc;
      return `<div class="auth-row">
        <div class="ar-inst"><span class="emoji-av sm" style="width:30px;height:30px;font-size:16px;border-radius:9px">${U.esc(inst.icon || '📦')}</span><div class="min-w-0"><div class="ar-name ellipsis">${U.esc(inst.name)}</div><div class="tiny faint ellipsis">${U.esc(inst.versionId)} · ${U.esc(eff ? `${t('acct.effective')}: ${eff.name}` : t('acct.noAccountShort'))}</div></div></div>
        <select class="select" data-change="account.setInstanceAuth" data-id="${U.esc(inst.id)}" aria-label="${U.esc(t('acct.authMode'))}"><option value="" ${!inst.authProfileId ? 'selected' : ''}>${U.esc(t('inst.inheritGlobal'))}${activeAcc ? ` (${U.esc(activeAcc.name)})` : ''}</option>${accounts.map((a) => `<option value="${U.esc(a.id)}" ${inst.authProfileId === a.id ? 'selected' : ''}>${U.esc(a.name)} · ${U.esc(U.accountTypeLabel(a.type))}</option>`).join('')}</select>
        <label class="row gap-6" style="justify-content:flex-end;cursor:pointer" title="${U.esc(t('acct.lockHint'))}"><span class="tiny faint">${U.esc(t('acct.locked'))}</span><span class="switch sm"><input type="checkbox" data-change="account.setInstanceAuthLocked" data-id="${U.esc(inst.id)}" ${inst.authLocked ? 'checked' : ''} aria-label="${U.esc(t('acct.locked'))}"></span></label>
      </div>`;
    }).join('');

    const authSection = `<div class="section-head"><h2>${U.icon('shield')}${U.esc(t('acct.instanceAuthTitle'))}</h2><span class="hint">${U.esc(t('acct.instanceAuthHint'))}</span></div>
      ${instances.length ? `<div class="card auth-table">
        <div class="auth-head"><span>${U.esc(t('acct.col.instance'))}</span><span>${U.esc(t('acct.col.account'))}</span><span style="text-align:right">${U.esc(t('acct.col.locked'))}</span></div>
        ${rows}
      </div>` : U.emptyState({ iconName: 'box', title: t('acct.noInstancesTitle'), text: t('acct.noInstancesText'), compact: true, actions: `<button class="btn" data-action="nav" data-route="instances">${U.icon('box')}${U.esc(t('nav.instances'))}</button>` })}
      <div class="info-box mt-12">${U.icon('info')}<div>${U.esc(t('acct.authInfo'))}</div></div>`;

    return `${head}${accountsSection}${authSection}`;
  },

  actions: {
    'account.openAdd': (ctx) => openAccountAdd(ctx),
    'account.choose': (ctx, el) => { const d = state.layer?.data; if (!d) return; const kind = el.dataset.kind; d.error = ''; d.busy = false; d.step = kind === 'offline' ? 'offline' : kind === 'microsoft' ? 'microsoft' : 'yggdrasil'; ctx.renderLayer(); },
    'account.back': (ctx) => {
      const d = state.layer?.data; if (!d) return;
      if (d.flowId) { stopPoller(d.flowId); if (['mscode', 'yggcode', 'yggprofiles'].includes(d.step)) { api.call('accounts.cancelFlow', { flowId: d.flowId }).catch(() => {}); } d.flowId = ''; }
      d.error = ''; d.offlineError = ''; d.busy = false; d.status = ''; d.userCode = ''; d.verificationUri = '';
      d.step = ['microsoft', 'mscode'].includes(d.step) ? 'microsoft' : ['yggdrasil', 'yggcode', 'yggprofiles'].includes(d.step) ? 'yggdrasil' : 'choose';
      if (d.step === 'choose') d.step = 'choose';
      ctx.renderLayer();
    },
    'account.restartFlow': (ctx) => {
      const d = state.layer?.data; if (!d) return;
      if (d.flowId) { stopPoller(d.flowId); api.call('accounts.cancelFlow', { flowId: d.flowId }).catch(() => {}); }
      d.flowId = ''; d.userCode = ''; d.verificationUri = ''; d.status = ''; d.error = ''; d.busy = false; d.deadlineAt = 0;
      d.step = d.flowKind === 'ygg' ? 'yggdrasil' : 'microsoft';
      ctx.renderLayer();
    },
    'account.addAnother': (ctx) => { const d = state.layer?.data; if (!d) return; stopPoller(d.flowId || ''); Object.assign(d, acctDefaults()); ctx.renderLayer(); },
    'account.addOffline': async (ctx) => {
      const d = state.layer?.data; if (!d || d.busy) return;
      const name = (d.offlineName || '').trim();
      if (!/^[A-Za-z0-9_]{3,16}$/.test(name)) { d.offlineError = t('acct.offline.invalid'); ctx.renderLayer(); return; }
      d.busy = true; d.offlineError = ''; ctx.renderLayer();
      try {
        const res = await api.call('accounts.addOffline', { name });
        applyAccountsResult(res);
        d.busy = false; ctx.renderShell();
        await finishAccount(ctx, d, res?.account || { id: '', name, type: 'offline' });
      } catch (err) { d.busy = false; d.offlineError = err?.message || String(err); ctx.renderLayer(); }
    },
    'account.msStart': async (ctx, el) => {
      const d = state.layer?.data; if (!d || d.busy) return;
      const mode = el?.dataset?.mode === 'oauth' ? 'oauth' : 'device';
      d.busy = true; d.error = ''; ctx.renderLayer();
      try {
        const res = await api.call('accounts.msStart', { mode });
        d.busy = false; d.flowKind = 'ms'; d.msMode = res?.mode || mode; d.flowId = res?.flowId || ''; d.userCode = res?.userCode || ''; d.verificationUri = res?.verificationUri || '';
        d.expiresIn = Number(res?.expiresIn) || 900; d.interval = Number(res?.interval) || 5; d.message = res?.message || ''; d.deadlineAt = Date.now() + d.expiresIn * 1000; d.status = 'pending'; d.error = ''; d.step = 'mscode';
        ctx.renderLayer();
        if (d.flowId) startPolling(ctx, d.flowId, 'ms', d.interval);
      } catch (err) { d.busy = false; d.error = err?.message || String(err); ctx.renderLayer(); }
    },
    'account.yggConnectStart': async (ctx) => {
      const d = state.layer?.data; if (!d || d.busy) return;
      const server = (d.server || '').trim(); if (!server) { d.error = t('acct.ygg.serverRequired'); ctx.renderLayer(); return; }
      d.busy = true; d.error = ''; d.clientIdRequired = false; ctx.renderLayer();
      try {
        const params = { server }; const clientId = (d.yggClientId || '').trim(); if (clientId) params.clientId = clientId;
        const res = await api.call('accounts.yggConnectStart', params);
        d.busy = false; d.flowKind = 'ygg'; d.flowId = res?.flowId || ''; d.userCode = res?.userCode || ''; d.verificationUri = res?.verificationUri || '';
        d.expiresIn = Number(res?.expiresIn) || 900; d.interval = Number(res?.interval) || 5; d.message = res?.message || ''; d.deadlineAt = Date.now() + d.expiresIn * 1000; d.status = 'pending'; d.error = ''; d.step = 'yggcode'; d.serverName = res?.serverName || '';
        ctx.renderLayer();
        if (d.flowId) startPolling(ctx, d.flowId, 'ygg', d.interval);
      } catch (err) { d.busy = false; d.error = err?.message || String(err); d.clientIdRequired = err?.code === 'YGG_CLIENT_ID_REQUIRED'; ctx.renderLayer(); if (d.clientIdRequired) setTimeout(() => { const el = document.getElementById('acc-ygg-client'); if (el) { el.focus(); el.closest('details')?.setAttribute('open', ''); } }, 40); }
    },
    'account.yggLogin': async (ctx) => {
      const d = state.layer?.data; if (!d || d.busy) return;
      const server = (d.server || '').trim(), email = (d.email || '').trim(), password = d.password || '';
      if (!server || !email || !password) { d.error = t('acct.ygg.fieldsRequired'); ctx.renderLayer(); return; }
      d.busy = true; d.error = ''; ctx.renderLayer();
      try {
        const res = await api.call('accounts.yggLogin', { server, email, password });
        d.busy = false;
        if (res?.needsProfile) { d.flowId = res.flowId || ''; d.profiles = Array.isArray(res.profiles) ? res.profiles : []; d.serverName = res.serverName || d.serverName || server; d.step = 'yggprofiles'; d.error = ''; ctx.renderLayer(); return; }
        d.flowId = '';
        applyAccountsResult(res); ctx.renderShell();
        await finishAccount(ctx, d, res?.account || null);
      } catch (err) { d.busy = false; d.error = err?.message || String(err); ctx.renderLayer(); }
    },
    'account.yggPickProfile': async (ctx, el) => {
      const d = state.layer?.data; if (!d || d.busy || !d.flowId) return;
      d.busy = true; d.error = ''; ctx.renderLayer();
      try {
        const res = await api.call('accounts.yggSelect', { flowId: d.flowId, profileId: el.dataset.id || '' });
        d.busy = false; d.flowId = ''; applyAccountsResult(res); ctx.renderShell();
        await finishAccount(ctx, d, res?.account || null);
      } catch (err) { d.busy = false; d.error = err?.message || String(err); ctx.renderLayer(); }
    },
    'account.yggTab': (ctx, el) => { const d = state.layer?.data; if (!d) return; d.tab = el.dataset.value === 'legacy' ? 'legacy' : 'connect'; d.error = ''; ctx.renderLayer(); },
    'account.togglePwd': (ctx, el) => { const inp = document.getElementById('acc-ygg-pass'); if (!inp) return; const show = inp.type === 'password'; inp.type = show ? 'text' : 'password'; el.innerHTML = U.icon(show ? 'eye-off' : 'eye'); el.classList.toggle('active', show); },
    'account.copyCode': async (ctx) => { const d = state.layer?.data; if (!d?.userCode) return; try { await api.call('system.clipboardWrite', { text: d.userCode }); ctx.toast('success', t('toast.codeCopied')); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'account.copyLink': async (ctx) => { const d = state.layer?.data; if (!d?.verificationUri) return; try { await api.call('system.clipboardWrite', { text: d.verificationUri }); ctx.toast('success', t('toast.linkCopied')); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'account.openVerify': async (ctx) => {
      const d = state.layer?.data; if (!d) return;
      try {
        if (d.userCode) await api.call('system.clipboardWrite', { text: d.userCode });
        if (!d.verificationUri) throw new Error(t('auth.noVerifyUrl'));
        await api.call('app.openExternal', { target: d.verificationUri });
        ctx.toast('info', t('toast.verifyOpened'));
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'account.gotoClientId': (ctx) => { ctx.closeLayer(); state.focusAfter = '[data-focus="set-ms-client-id"]'; ctx.navigate('settings'); },
    'account.setActive': async (ctx, el) => {
      try {
        const res = await api.call('accounts.setActive', { id: el.dataset.id });
        state.boot.activeAccountId = res?.activeAccountId || el.dataset.id;
        if (res?.account) applyAccountsResult({ account: res.account });
        ctx.toast('success', t('toast.accountSwitched', { name: res?.account?.name || '' }));
        ctx.rerender();
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'account.remove': async (ctx, el) => {
      const id = el.dataset.id; const acc = (state.boot.accounts || []).find((a) => a.id === id); if (!acc) return;
      const ok = await ctx.confirm({ title: t('acct.removeTitle'), message: t('acct.removeMsg', { name: acc.name }), confirmLabel: t('acct.remove'), danger: true, icon: 'trash' });
      if (!ok) return;
      try {
        const res = await api.call('accounts.remove', { id });
        if (Array.isArray(res?.accounts)) state.boot.accounts = res.accounts;
        if (res?.activeAccountId !== undefined) state.boot.activeAccountId = res.activeAccountId;
        ctx.toast('success', t('toast.accountRemoved', { name: acc.name }));
        ctx.rerender();
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
  },

  inputs: {
    'account.offlineName': (ctx, el) => { const d = state.layer?.data; if (d) { d.offlineName = el.value; d.offlineError = ''; } },
    'account.yggServer': (ctx, el) => { const d = state.layer?.data; if (d) d.server = el.value; },
    'account.yggClientId': (ctx, el) => { const d = state.layer?.data; if (d) d.yggClientId = el.value; },
    'account.yggEmail': (ctx, el) => { const d = state.layer?.data; if (d) d.email = el.value; },
    'account.yggPassword': (ctx, el) => { const d = state.layer?.data; if (d) d.password = el.value; },
  },

  changes: {
    'account.setInstanceAuth': async (ctx, el) => {
      const id = el.dataset.id; const inst = ctx.instanceById(id); if (!inst) return;
      try {
        const res = await api.call('instances.update', { id, patch: { authProfileId: el.value || '' } });
        if (Array.isArray(res?.instances)) state.boot.instances = res.instances; else if (res?.instance) Object.assign(inst, res.instance);
        ctx.toast('success', t('toast.instanceAuthUpdated', { name: inst.name }));
        ctx.renderShell(); if (state.route === 'accounts') ctx.renderMain();
      } catch (err) { ctx.toast('error', err?.message || String(err)); ctx.renderMain(); }
    },
    'account.setInstanceAuthLocked': async (ctx, el) => {
      const id = el.dataset.id; const inst = ctx.instanceById(id); if (!inst) return;
      try {
        const res = await api.call('instances.update', { id, patch: { authLocked: !!el.checked } });
        if (Array.isArray(res?.instances)) state.boot.instances = res.instances; else if (res?.instance) Object.assign(inst, res.instance);
        ctx.toast('success', t('toast.instanceAuthUpdated', { name: inst.name }));
        if (state.layer?.name === 'instance-detail') ctx.renderLayer();
      } catch (err) { ctx.toast('error', err?.message || String(err)); ctx.renderMain(); }
    },
  },

  layers: { 'account-add': ADD_LAYER },
};

export default PAGE;
