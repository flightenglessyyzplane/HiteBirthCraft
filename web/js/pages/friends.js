// Friends & LAN play — room scan, room-code create/join, friend list with
// TCP latency checks and troubleshooting help.
import { api } from '../api.js';
import { state, ui, normalizeInstance } from '../store.js';
import { t } from '../i18n.js';
import * as U from '../ui.js';

const DEFAULTS = { instanceId: '', scanning: false, scanMs: 3000, scanResult: null, scanError: '', roomPort: '25565', creating: false, createError: '', room: null, joinCode: '', joining: false, joinError: '', form: { name: '', address: '', note: '' }, adding: false, addError: '', pings: {}, pingingAll: false };

function getF() {
  const f = ui('friends');
  for (const k of Object.keys(DEFAULTS)) {
    if (f[k] === undefined) f[k] = (DEFAULTS[k] && typeof DEFAULTS[k] === 'object') ? JSON.parse(JSON.stringify(DEFAULTS[k])) : DEFAULTS[k];
  }
  if (!f.form) f.form = { name: '', address: '', note: '' };
  if (!f.pings) f.pings = {};
  return f;
}

function upsertInstance(inst) {
  if (!inst?.id) return;
  const list = state.boot.instances; const i = list.findIndex((x) => x.id === inst.id);
  if (i >= 0) list[i] = normalizeInstance({ ...list[i], ...inst }); else list.push(normalizeInstance(inst));
}

async function launchInstance(ctx, inst) {
  if (inst.playing) { ctx.toast('info', t('toast.alreadyRunning', { name: inst.name })); return; }
  try {
    await api.call('instances.launch', { id: inst.id });
    inst.playing = true;
    ctx.toast('success', t('toast.launching', { name: inst.name }));
    ctx.renderShell();
  } catch (err) { ctx.toast('error', err?.message || String(err)); }
  if (state.route === 'friends') ctx.renderMain();
}

async function pingFriend(ctx, fr) {
  const f = getF();
  f.pings[fr.id] = { loading: true, online: false, latencyMs: 0, error: '' };
  ctx.renderMain();
  try {
    const res = await api.call('friends.ping', { address: fr.address });
    f.pings[fr.id] = { loading: false, online: !!res?.online, latencyMs: res?.latencyMs || 0, error: res?.error || '' };
  } catch (err) {
    f.pings[fr.id] = { loading: false, online: false, latencyMs: 0, error: err?.message || String(err) };
  }
  if (state.route === 'friends') ctx.renderMain();
  return f.pings[fr.id];
}

/* ================================================================ page */
const PAGE = {
  title: 'nav.friends', icon: 'users',

  render(ctx) {
    const f = getF();
    const instances = state.boot.instances || [];
    const id = ctx.pickInstance(f);
    const inst = ctx.instanceById(id);
    const lang = state.lang;
    const sr = f.scanResult;
    const head = U.pageHead(t('friends.eyebrow'), t('friends.title'), t('friends.sub'), `
      <button class="btn primary ${f.scanning ? 'loading' : ''}" data-action="friends.scan" ${f.scanning ? 'disabled' : ''} data-focus="friends-scan">${f.scanning ? '<span class="spinner"></span>' : U.icon('radio')}${U.esc(f.scanning ? t('friends.scanning') : t('friends.scan'))}</button>`);

    const context = `<div class="card res-context">
      <span class="rc-label">${U.icon('box')}${U.esc(t('friends.currentInstance'))}</span>
      ${instances.length ? `<select class="select sm" data-change="friends.instance" aria-label="${U.esc(t('friends.currentInstance'))}">${instances.map((x) => `<option value="${U.esc(x.id)}" ${x.id === id ? 'selected' : ''}>${U.esc(x.icon || '📦')} ${U.esc(x.name)} · ${U.esc(x.versionId)} · ${U.esc(U.loaderText(x.loader))}</option>`).join('')}</select>
        ${inst?.quickJoin ? `<span class="badge sky">${U.icon('server')}quickJoin: ${U.esc(inst.quickJoin)}</span>` : ''}
        <span class="tiny faint">${U.esc(t('friends.instanceHint'))}</span>`
      : `<span class="tiny faint grow">${U.esc(t('friends.noInstances'))}</span><button class="btn sm primary" data-action="instance.newWizard">${U.icon('plus')}${U.esc(t('res.createInstance'))}</button>`}
    </div>`;

    // ---- LAN rooms
    let roomListHtml;
    if (f.scanning && !sr) roomListHtml = `<div style="margin-top:12px">${Array.from({ length: 3 }).map(() => `<div class="room-item"><span class="skeleton" style="width:38px;height:38px;border-radius:12px;flex:none"></span><div class="grow"><div class="skeleton sk-line" style="width:45%;height:14px"></div><div class="skeleton sk-line" style="width:65%;margin-bottom:0"></div></div></div>`).join('')}</div>`;
    else if (f.scanError) roomListHtml = `<div class="mt-12">${U.errorState(f.scanError, 'friends.scan')}</div>`;
    else if (sr) {
      const rooms = U.safeArr(sr.rooms);
      roomListHtml = rooms.length ? `<div class="room-list">${rooms.map((r) => `<div class="room-item">
          <span class="ri-ico">${U.icon('gamepad')}</span>
          <div class="grow"><div class="ri-motd">${U.esc(r.motd || t('friends.roomUnnamed'))}</div><div class="ri-addr">${U.esc(r.address || r.host || '')}:${U.esc(String(r.port ?? ''))}${r.host ? ` · ${U.esc(r.host)}` : ''}</div></div>
          <div class="ri-actions"><button class="btn sm primary" data-action="friends.joinLan" data-address="${U.esc(r.address || r.host || '')}" data-port="${U.esc(String(r.port ?? '25565'))}" ${inst ? '' : 'disabled title="' + U.esc(t('friends.needInstance')) + '"'}>${U.icon('login')}${U.esc(t('friends.joinLan'))}</button></div>
        </div>`).join('')}</div>`
        : `<div class="mt-12">${U.emptyState({ iconName: 'wifi', title: t('friends.noRoomsTitle'), text: t('friends.noRoomsText'), compact: true, actions: `<button class="btn sm" data-action="friends.scan">${U.icon('radio')}${U.esc(t('friends.scanAgain'))}</button>` })}</div>`;
      const ifaces = U.safeArr(sr.interfaces);
      roomListHtml += `<div class="iface-line">${U.icon('server')}<span>${U.esc(t('friends.interfaces'))}</span>${ifaces.length ? ifaces.map((x) => `<span class="badge">${U.esc(x.name || '')} ${U.esc(x.address || '')}</span>`).join('') : `<span class="badge">${U.esc(t('friends.noInterfaces'))}</span>`}</div>`;
    } else {
      roomListHtml = `<div class="mt-12"><div class="info-box accent">${U.icon('info')}<div>${U.esc(t('friends.scanIntro'))}</div></div></div>`;
    }

    const scanCard = `<div class="card pad">
      <div class="row between gap-8 wrap"><div class="card-title">${U.icon('wifi')}${U.esc(t('friends.lanTitle'))}</div><span class="badge ${sr ? 'accent' : ''}">${sr ? U.esc(t('friends.roomCount', { n: (sr.rooms || []).length })) : U.esc(t('friends.notScanned'))}</span></div>
      <p class="card-desc">${U.esc(t('friends.lanDesc'))}</p>
      <div class="row between mt-12 gap-8 wrap"><span class="tiny faint">${U.esc(t('friends.scanTimeout'))}</span><select class="select sm" style="width:auto" data-change="friends.scanMs" aria-label="${U.esc(t('friends.scanTimeout'))}">${[1500, 3000, 5000].map((v) => `<option value="${v}" ${f.scanMs === v ? 'selected' : ''}>${v / 1000}s</option>`).join('')}</select></div>
      ${roomListHtml}
    </div>`;

    // ---- create / join room
    const r = f.room;
    const roomCard = `<div class="card pad">
      <div class="card-title">${U.icon('server')}${U.esc(t('friends.roomsTitle'))}</div>
      <p class="card-desc">${U.esc(t('friends.roomsDesc'))}</p>
      <div class="room-form">
        <h4>${U.icon('plus')}${U.esc(t('friends.createTitle'))}</h4>
        <div class="inline"><input class="input mono" style="max-width:130px" type="number" min="1" max="65535" step="1" inputmode="numeric" data-focus="friends-port" data-input="friends.port" value="${U.esc(f.roomPort)}" placeholder="25565" aria-label="${U.esc(t('friends.port'))}"><button class="btn soft ${f.creating ? 'loading' : ''}" data-action="friends.createRoom" ${f.creating ? 'disabled' : ''}>${f.creating ? '<span class="spinner"></span>' : U.icon('radio')}${U.esc(t('friends.createRoom'))}</button></div>
        <span class="hint">${U.esc(t('friends.portHint'))}</span>
        ${f.createError ? `<div class="error-box">${U.icon('alert')}<div class="break">${U.esc(f.createError)}</div></div>` : ''}
        ${r ? `<div class="code-big">
            <div><div class="tiny faint">${U.esc(t('friends.roomCode'))}</div><div class="code">${U.esc(r.code)}</div></div>
            <div class="row gap-6"><button class="btn sm" data-action="friends.copyCode">${U.icon('copy')}${U.esc(t('friends.copyCode'))}</button><button class="btn sm primary" data-action="friends.launchSelected" ${inst ? '' : 'disabled title="' + U.esc(t('friends.needInstance')) + '"'}>${U.icon('play')}${U.esc(t('friends.openInstance'))}</button></div>
          </div>
          <div class="code-addr">${U.esc(t('friends.roomInfo', { address: r.address || '—', port: r.port ?? '—', local: r.localAddress || '—' }))}${r.message ? ' · ' + U.esc(r.message) : ''}</div>
          <div class="hint">${U.esc(t('friends.codeShareHint'))}</div>` : ''}
      </div>
      <div class="room-form">
        <h4>${U.icon('login')}${U.esc(t('friends.joinTitle'))}</h4>
        <div class="inline"><input class="input mono" type="text" maxlength="64" autocomplete="off" spellcheck="false" data-focus="friends-joincode" data-input="friends.joinCode" value="${U.esc(f.joinCode)}" placeholder="${U.esc(t('friends.joinPlaceholder'))}" aria-label="${U.esc(t('friends.joinPlaceholder'))}"><button class="btn primary ${f.joining ? 'loading' : ''}" data-action="friends.joinByCode" ${(f.joining || !inst) ? 'disabled title="' + U.esc(inst ? '' : t('friends.needInstance')) + '"' : ''}>${f.joining ? '<span class="spinner"></span>' : U.icon('arrow-right')}${U.esc(t('friends.joinButton'))}</button></div>
        <span class="hint">${U.esc(t('friends.joinHint'))}</span>
        ${f.joinError ? `<div class="error-box">${U.icon('alert')}<div class="break">${U.esc(f.joinError)}</div></div>` : ''}
      </div>
    </div>`;

    // ---- friends list
    const friends = state.boot.friends || [];
    const friendRows = friends.map((fr) => {
      const p = f.pings[fr.id];
      let pingHtml = `<span class="ping-res checking" style="opacity:.55">—</span>`;
      if (p?.loading) pingHtml = `<span class="ping-res checking"><span class="spinner" style="width:11px;height:11px"></span> ${U.esc(t('friends.pinging'))}</span>`;
      else if (p && p.online) pingHtml = `<span class="ping-res online"><i class="dot green"></i>${U.esc(String(p.latencyMs))} ms</span>`;
      else if (p) pingHtml = `<span class="ping-res offline" title="${U.esc(p.error || '')}"><i class="dot red"></i>${U.esc(t('friends.offline'))}</span>`;
      return `<div class="friend-row">
        ${U.avatarHtml(fr.name || '?')}
        <div class="grow"><div class="fr-name">${U.esc(fr.name || '—')} ${pingHtml}</div><div class="fr-addr">${U.esc(fr.address || '')}</div>${fr.note ? `<div class="fr-note">${U.esc(fr.note)}</div>` : ''}</div>
        <div class="fr-actions"><button class="btn sm ghost" data-action="friends.ping" data-id="${U.esc(fr.id)}" title="${U.esc(t('friends.ping'))}">${U.icon('radio')}${U.esc(t('friends.ping'))}</button><button class="icon-btn sm danger" data-action="friends.remove" data-id="${U.esc(fr.id)}" title="${U.esc(t('common.remove'))}">${U.icon('trash')}</button></div>
      </div>`;
    }).join('');
    const friendsCard = `<div class="card pad span-2">
      <div class="row between gap-8 wrap"><div class="card-title">${U.icon('users')}${U.esc(t('friends.listTitle'))} <span class="badge">${friends.length}</span></div><button class="btn sm ${f.pingingAll ? 'loading' : ''}" data-action="friends.pingAll" ${(friends.length && !f.pingingAll) ? '' : 'disabled'}>${f.pingingAll ? '<span class="spinner"></span>' : U.icon('activity')}${U.esc(f.pingingAll ? t('friends.checkingAll') : t('friends.checkAll'))}</button></div>
      <p class="card-desc">${U.esc(t('friends.listDesc'))}</p>
      ${friends.length ? `<div class="friend-grid-list">${friendRows}</div>` : `<div class="mt-12">${U.emptyState({ iconName: 'users', title: t('friends.noFriendsTitle'), text: t('friends.noFriendsText'), compact: true })}</div>`}
      <div class="friend-form">
        <input class="input" type="text" maxlength="32" autocomplete="off" data-focus="friend-name" data-input="friends.formName" value="${U.esc(f.form.name || '')}" placeholder="${U.esc(t('friends.formName'))}" aria-label="${U.esc(t('friends.formName'))}">
        <input class="input mono" style="flex:1.4" type="text" maxlength="128" autocomplete="off" spellcheck="false" data-focus="friend-address" data-input="friends.formAddress" value="${U.esc(f.form.address || '')}" placeholder="mc.example.com:25565" aria-label="${U.esc(t('friends.formAddress'))}">
        <input class="input" type="text" maxlength="64" autocomplete="off" data-focus="friend-note" data-input="friends.formNote" value="${U.esc(f.form.note || '')}" placeholder="${U.esc(t('friends.formNote'))}" aria-label="${U.esc(t('friends.formNote'))}">
        <button class="btn primary" data-action="friends.add" ${f.adding ? 'disabled' : ''}>${f.adding ? '<span class="spinner"></span>' : U.icon('plus')}${U.esc(t('friends.add'))}</button>
      </div>
      ${f.addError ? `<div class="error-box mt-8">${U.icon('alert')}<div>${U.esc(f.addError)}</div></div>` : ''}
    </div>`;

    const help = [
      ['wifi', t('friends.help.lanTitle'), t('friends.help.lanText')],
      ['globe', t('friends.help.portTitle'), t('friends.help.portText')],
      ['shield', t('friends.help.firewallTitle'), t('friends.help.firewallText')],
      ['radio', t('friends.help.codeTitle'), t('friends.help.codeText')],
      ['server', t('friends.help.quickJoinTitle'), t('friends.help.quickJoinText')],
      ['alert', t('friends.help.troubleTitle'), t('friends.help.troubleText')],
    ].map(([ic, title, text]) => `<div class="help-card"><div class="hc-title">${U.icon(ic)}${U.esc(title)}</div><p>${U.esc(text)}</p></div>`).join('');
    const helpCard = `<div class="card pad span-2"><div class="card-title mb-12">${U.icon('book')}${U.esc(t('friends.helpTitle'))}</div><div class="help-grid">${help}</div></div>`;

    return `${head}${context}
      <div class="friends-grid">
        ${scanCard}
        ${roomCard}
        ${friendsCard}
        ${helpCard}
      </div>`;
  },

  onTaskFinished() { /* friends view only depends on launch state */ },

  actions: {
    'friends.scan': async (ctx) => {
      const f = getF(); if (f.scanning) return;
      f.scanning = true; f.scanError = ''; ctx.renderMain();
      try {
        const res = await api.call('friends.scan', { timeoutMs: Number(f.scanMs) || 3000 });
        f.scanResult = { rooms: Array.isArray(res?.rooms) ? res.rooms : [], interfaces: Array.isArray(res?.interfaces) ? res.interfaces : [] };
        f.scanning = false;
        const n = f.scanResult.rooms.length;
        ctx.toast(n ? 'success' : 'info', n ? t('toast.roomsFound', { n }) : t('toast.noRooms'));
      } catch (err) { f.scanning = false; f.scanError = err?.message || String(err); ctx.toast('error', f.scanError); }
      if (state.route === 'friends') ctx.renderMain();
    },
    'friends.instance': (ctx, el) => { const f = getF(); f.instanceId = el.value || ''; ctx.renderMain(); },
    'friends.scanMs': (ctx, el) => { const f = getF(); f.scanMs = Number(el.value) || 3000; },
    'friends.joinLan': async (ctx, el) => {
      const f = getF(); const id = ctx.pickInstance(f); const inst = ctx.instanceById(id);
      if (!inst) { ctx.toast('warning', t('friends.needInstance')); return; }
      const address = el.dataset.address || ''; const port = el.dataset.port || '25565';
      if (!address) return;
      el.disabled = true;
      try {
        const res = await api.call('instances.update', { id, patch: { quickJoin: `${address}:${port}` } });
        if (res?.instance) upsertInstance(res.instance);
        ctx.toast('info', t('toast.quickJoinSet', { addr: `${address}:${port}`, name: inst.name }));
        const cur = ctx.instanceById(id) || inst;
        await launchInstance(ctx, cur);
      } catch (err) { el.disabled = false; ctx.toast('error', err?.message || String(err)); }
      if (state.route === 'friends') ctx.renderMain();
    },
    'friends.launchSelected': async (ctx) => {
      const f = getF(); const inst = ctx.instanceById(ctx.pickInstance(f));
      if (!inst) { ctx.toast('warning', t('friends.needInstance')); return; }
      await launchInstance(ctx, inst);
    },
    'friends.createRoom': async (ctx) => {
      const f = getF(); if (f.creating) return;
      const port = Number(String(f.roomPort).trim());
      if (!Number.isInteger(port) || port < 1 || port > 65535) { f.createError = t('friends.badPort'); ctx.renderMain(); return; }
      f.creating = true; f.createError = ''; ctx.renderMain();
      try {
        const res = await api.call('friends.createRoom', { port });
        f.creating = false;
        f.room = { code: res?.code || res?.room?.code || '', address: res?.address || '', port: res?.port ?? port, localAddress: res?.localAddress || '', message: res?.message || '' };
        ctx.toast('success', t('toast.roomCreated', { code: f.room.code }));
      } catch (err) { f.creating = false; f.createError = err?.message || String(err); ctx.toast('error', f.createError); }
      if (state.route === 'friends') ctx.renderMain();
    },
    'friends.copyCode': async (ctx) => { const f = getF(); if (!f.room?.code) return; try { await api.call('system.clipboardWrite', { text: f.room.code }); ctx.toast('success', t('toast.codeCopied')); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'friends.joinByCode': async (ctx, el) => {
      const f = getF(); if (f.joining) return;
      const code = (f.joinCode || '').trim(); const id = ctx.pickInstance(f); const inst = ctx.instanceById(id);
      if (!code) { f.joinError = t('friends.codeRequired'); ctx.renderMain(); return; }
      if (!inst) { ctx.toast('warning', t('friends.needInstance')); return; }
      f.joining = true; f.joinError = ''; ctx.renderMain();
      try {
        const res = await api.call('friends.joinRoom', { code, instanceId: id });
        if (res?.instance) upsertInstance(res.instance);
        f.joining = false; f.joinCode = '';
        ctx.toast('success', t('toast.joinedRoom', { address: res?.address || code }));
        const cur = ctx.instanceById(id) || inst;
        await launchInstance(ctx, cur);
      } catch (err) { f.joining = false; f.joinError = err?.message || String(err); ctx.toast('error', f.joinError); }
      if (state.route === 'friends') ctx.renderMain();
    },
    'friends.ping': async (ctx, el) => { const fr = (state.boot.friends || []).find((x) => x.id === el.dataset.id); if (fr) await pingFriend(ctx, fr); },
    'friends.pingAll': async (ctx) => {
      const f = getF(); const list = state.boot.friends || []; if (f.pingingAll || !list.length) return;
      f.pingingAll = true;
      const results = await Promise.all(list.map((fr) => pingFriend(ctx, fr)));
      f.pingingAll = false;
      const online = results.filter((r) => r?.online).length;
      ctx.toast('info', t('toast.pingSummary', { online, total: list.length }));
      if (state.route === 'friends') ctx.renderMain();
    },
    'friends.add': async (ctx) => {
      const f = getF(); if (f.adding) return;
      const name = (f.form.name || '').trim(), address = (f.form.address || '').trim(), note = (f.form.note || '').trim();
      if (!name || !address) { f.addError = t('friends.formRequired'); ctx.renderMain(); return; }
      f.adding = true; f.addError = ''; ctx.renderMain();
      try {
        const res = await api.call('friends.add', { name, address, note });
        if (Array.isArray(res?.friends)) state.boot.friends = res.friends;
        f.adding = false; f.form = { name: '', address: '', note: '' };
        ctx.toast('success', t('toast.friendAdded', { name }));
      } catch (err) { f.adding = false; f.addError = err?.message || String(err); ctx.toast('error', f.addError); }
      if (state.route === 'friends') ctx.renderMain();
    },
    'friends.remove': async (ctx, el) => {
      const fr = (state.boot.friends || []).find((x) => x.id === el.dataset.id); if (!fr) return;
      const ok = await ctx.confirm({ title: t('friends.removeTitle'), message: t('friends.removeMsg', { name: fr.name }), confirmLabel: t('common.remove'), danger: true, icon: 'trash' });
      if (!ok) return;
      try {
        const res = await api.call('friends.remove', { id: fr.id });
        if (Array.isArray(res?.friends)) state.boot.friends = res.friends;
        const f = getF(); delete f.pings[fr.id];
        ctx.toast('success', t('toast.friendRemoved', { name: fr.name }));
        if (state.route === 'friends') ctx.renderMain();
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
  },

  inputs: {
    'friends.port': (ctx, el) => { getF().roomPort = el.value; },
    'friends.joinCode': (ctx, el) => { getF().joinCode = el.value; },
    'friends.formName': (ctx, el) => { getF().form.name = el.value; },
    'friends.formAddress': (ctx, el) => { getF().form.address = el.value; },
    'friends.formNote': (ctx, el) => { getF().form.note = el.value; },
  },

  changes: {
    'friends.instance': (ctx, el) => { const f = getF(); f.instanceId = el.value || ''; ctx.renderMain(); },
    'friends.scanMs': (ctx, el) => { const f = getF(); f.scanMs = Number(el.value) || 3000; },
  },
};

export default PAGE;
