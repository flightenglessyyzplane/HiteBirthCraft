// User-initiated handoff only. Search terms stay in memory; only the preferred player is persisted.
import { api } from './api.js';
import { state } from './store.js';
import { t } from './i18n.js';
import { esc, icon } from './ui.js';

const labels = {
  'zh-CN': {
    title: '外部播放器', detect: '检测播放器', yes: '协议已注册', no: '未注册协议',
    hint: '使用播放器中已配置的音源与播放列表。请先安装并启动一次播放器。',
    query: '歌曲名或歌手', search: '在洛雪中搜索', copy: '复制搜索词', toggle: '播放 / 暂停',
    ceru: '澜音支持切歌和播放控制。搜索时请复制关键词，再粘贴到澜音。',
    copied: '已复制，请在澜音搜索框中粘贴', sent: '已向播放器发送指令',
    missing: '未检测到播放器协议，请安装并启动一次播放器后重试。',
  },
  'zh-TW': {
    title: '外部播放器', detect: '偵測播放器', yes: '通訊協定已註冊', no: '尚未註冊',
    hint: '使用播放器已設定的音源與播放清單。請先安裝並啟動一次播放器。',
    query: '曲名或歌手', search: '在洛雪中搜尋', copy: '複製搜尋詞', toggle: '播放 / 暫停',
    ceru: '瀾音支援切歌與播放控制。搜尋時請複製關鍵字，再貼到瀾音。',
    copied: '已複製，請貼到瀾音搜尋框', sent: '已傳送指令給播放器', missing: '尚未註冊通訊協定，請安裝並啟動一次播放器。',
  },
  'en-US': {
    title: 'External player', detect: 'Check players', yes: 'Protocol registered', no: 'Not registered',
    hint: 'Uses the sources and queue configured in your player. Install and launch it once first.',
    query: 'Song or artist', search: 'Search in LX', copy: 'Copy search text', toggle: 'Play / pause',
    ceru: 'Ceru supports playback controls. To search, copy the text and paste it in Ceru Music.',
    copied: 'Copied. Paste in Ceru Music search.', sent: 'Command sent to player', missing: 'Protocol not registered. Install and launch the player first.',
  },
  'ja-JP': {
    title: '外部プレーヤー', detect: 'プレーヤーを確認', yes: 'プロトコル登録済み', no: '未登録',
    hint: '外部プレーヤーの音源と再生リストを使用します。先にインストールして一度起動してください。',
    query: '曲名・アーティスト', search: 'LX で検索', copy: '検索語をコピー', toggle: '再生 / 一時停止',
    ceru: 'Ceru は再生操作に対応しています。検索語をコピーし、Ceru に貼り付けてください。',
    copied: 'コピーしました。Ceru の検索欄に貼り付けてください。', sent: '操作を送信しました', missing: 'プロトコル未登録です。プレーヤーをインストールして一度起動してください。',
  },
};
const text = () => labels[state.lang] || labels['en-US'];
const preference = 'hbc.externalPlayer';
let player = 'lx', query = '', registration = null;
try { if (localStorage.getItem(preference) === 'ceru') player = 'ceru'; } catch { /* session only */ }

export async function musicBridgeStatus() {
  registration = await api.call('music.bridge', { action: 'status' });
  return registration;
}

export function musicBridgeHtml() {
  const l = text();
  const lx = player === 'lx';
  const controls = [['prev', 'skip-back', t('bgm.prev')], ['toggle', 'play', l.toggle], ['next', 'skip-forward', t('bgm.next')]];
  return `<section class="card pad" data-music-bridge>
    <div class="row between gap-8 wrap"><div class="card-title">${icon('music')}${esc(l.title)}</div>
      <button type="button" class="btn sm ghost" data-action="externalMusic.check">${icon('refresh')}${esc(l.detect)}</button></div>
    <div class="card-desc">${esc(l.hint)}</div>
    <div class="row gap-8 wrap mt-12">
      <select class="select grow" data-change="externalMusic.player" aria-label="${esc(l.title)}" data-focus="external-player">
        <option value="lx" ${lx ? 'selected' : ''}>洛雪音乐助手 · LX Music</option>
        <option value="ceru" ${lx ? '' : 'selected'}>澜音 · Ceru Music</option>
      </select>${registration ? `<span class="badge ${registration[player] ? 'green' : 'amber'}">${esc(registration[player] ? l.yes : l.no)}</span>` : ''}
    </div>
    <div class="row gap-8 wrap mt-12">${controls.map(([cmd, glyph, label]) => `<button type="button" class="btn sm ${cmd === 'toggle' ? 'soft' : ''}" data-action="externalMusic.send" data-cmd="${cmd}">${icon(glyph)}${esc(label)}</button>`).join('')}</div>
    <div class="row gap-8 wrap mt-12"><input class="input grow" data-focus="external-search" data-input="externalMusic.query" value="${esc(query)}" placeholder="${esc(l.query)}" aria-label="${esc(l.query)}" maxlength="128" autocomplete="off">
      <button type="button" class="btn sm primary" data-action="externalMusic.send" data-cmd="search">${icon(lx ? 'search' : 'copy')}${esc(lx ? l.search : l.copy)}</button></div>
    ${lx ? '' : `<div class="hint mt-8">${esc(l.ceru)}</div>`}
  </section>`;
}

export const musicBridgeInputs = { 'externalMusic.query': (_, el) => { query = el.value; } };
export const musicBridgeChanges = {
  'externalMusic.player': (ctx, el) => {
    player = el.value === 'ceru' ? 'ceru' : 'lx';
    try { localStorage.setItem(preference, player); } catch { /* session only */ }
    ctx.renderMain();
  },
};
export const musicBridgeActions = {
  'externalMusic.check': async (ctx) => {
    await musicBridgeStatus();
    if (document.querySelector('[data-music-bridge]')) ctx.renderMain();
  },
  'externalMusic.send': async (ctx, el) => {
    const l = text(), action = el.dataset.cmd;
    if (action === 'search' && !query.trim()) {
      document.querySelector('[data-focus="external-search"]')?.focus();
      return;
    }
    el.disabled = true;
    try {
      if (action === 'search' && player === 'ceru') {
        await api.call('system.clipboardWrite', { text: query.trim() });
        ctx.toast('success', l.copied);
      } else {
        await api.call('music.bridge', { player, action, ...(action === 'search' ? { query: query.trim() } : {}) });
        ctx.toast('info', l.sent);
      }
    } catch (err) {
      ctx.toast('error', err?.code === 'MUSIC_NOT_REGISTERED' ? l.missing : err?.message || String(err));
    } finally { el.disabled = false; }
  },
};
