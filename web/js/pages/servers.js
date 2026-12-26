import { api } from '../api.js';
import { state } from '../store.js';
import { t } from '../i18n.js';
import { esc, icon, pageHead } from '../ui.js';

const messages = {
  'zh-CN': ['原版 Java 正式版 · 仅允许正版账户加入。退出启动器前请先停服并等待世界保存。','创建服务器','服务器名称','游戏版本','端口','最大内存 (MB)','仅本机','局域网','局域网会监听所有网卡，请确保网络可信并检查防火墙。','我同意 Minecraft EULA','我已阅读隐私声明','下载并启动','我的服务器','尚未创建服务器','启动','停止','目录','日志','等待日志…','正在启动','运行中','正在保存','已停止','进程已退出','请选择版本并确认两项条款','自动匹配已安装的 Java；缺少时可在首页下载。','正在提交…','请检查名称、端口和内存。'],
  'zh-TW': ['原版 Java 正式版 · 僅允許正版帳戶加入。結束啟動器前請先停止並等待存檔。','建立伺服器','伺服器名稱','遊戲版本','連接埠','最大記憶體 (MB)','僅本機','區域網路','將監聽所有網路介面，請確認網路可信並檢查防火牆。','我同意 Minecraft EULA','我已閱讀隱私權聲明','下載並啟動','我的伺服器','尚未建立伺服器','啟動','停止','資料夾','記錄','等待記錄…','啟動中','執行中','儲存中','已停止','程序已結束','請選擇版本並確認兩項條款','自動比對已安裝的 Java；缺少時可在首頁下載。','提交中…','請檢查名稱、連接埠和記憶體。'],
  'en-US': ['Vanilla Java releases · Online accounts only. Stop servers and wait for worlds to save before quitting.','New server','Server name','Game version','Port','Max RAM (MB)','Local only','LAN','LAN listens on all interfaces. Use a trusted network and check your firewall.','I agree to the Minecraft EULA','I have read the privacy statement','Download and start','My servers','No servers yet','Start','Stop','Folder','Logs','Waiting for output…','Starting','Running','Saving','Stopped','Exited','Choose a version and confirm both terms.','Matches installed Java automatically. Install missing runtimes on Home.','Submitting…','Check the name, port and memory.'],
  'ja-JP': ['Java 版の正式リリース · 正規アカウント限定。終了前に停止し、ワールドの保存を待ってください。','サーバーを作成','サーバー名','バージョン','ポート','最大メモリ (MB)','この PC のみ','LAN','すべてのインターフェイスで待ち受けます。ネットワークとファイアウォールを確認してください。','Minecraft EULA に同意する','プライバシー声明を確認した','ダウンロードして起動','サーバー一覧','サーバーはありません','起動','停止','フォルダー','ログ','ログ待機中…','起動中','実行中','保存中','停止済み','終了','バージョンを選択し両方の項目を確認してください。','Java を自動選択します。必要な場合はホームでインストールしてください。','送信中…','名前、ポートとメモリを確認してください。'],
};
const labels = () => messages[state.lang] || messages['en-US'];
const form = { name: 'HBC Server', version: '', port: '25565', maxRamMb: '2048', lan: false, eulaAccepted: false, privacyAccepted: false };
const links = { eulaAccepted: 'https://www.minecraft.net/en-us/eula', privacyAccepted: 'https://privacy.microsoft.com/privacystatement' };
let versions = [], servers = [], selected = '', lines = [], after = 0, timer, generation = 0, busy = false;
const statusIndex = { starting: 19, running: 20, stopping: 21, stopped: 22, exited: 23 };
function select(id) { selected = id; lines = []; after = 0; }
function listHtml() {
  const l = labels();
  return servers.map(s => {
    const active = ['running', 'starting', 'stopping'].includes(s.status);
    const button = (op, glyph, label) => `<button class="btn sm" data-action="srv.command" data-id="${esc(s.id)}" data-op="${op}" ${op === 'stop' && s.status === 'stopping' ? 'disabled' : ''}>${icon(glyph)}${label}</button>`;
    return `<div class="srv-row ${selected === s.id ? 'active' : ''}"><span class="srv-mark">${icon('server')}</span><div class="srv-info"><h3>${esc(s.name)}</h3><div class="srv-notice">${esc(s.version)} · ${s.lan ? 'LAN' : '127.0.0.1'}:${s.port} · ${s.maxRamMb} MB</div><span class="badge ${s.status === 'running' ? 'green' : ''}">${esc(l[statusIndex[s.status]] || s.status)}</span></div><div class="srv-actions">${active ? button('stop','pause',l[15]) : button('start','play',l[14])}${button('logs','server',l[17])}${button('openFolder','folder',l[16])}</div></div>`;
  }).join('') || `<div class="srv-empty">${icon('server')}${l[13]}</div>`;
}
function patch() {
  const list = document.querySelector('[data-srv-list]'), log = document.querySelector('[data-srv-log]');
  if (!list || !log) return;
  const html = listHtml();
  if (list._html !== html) { list.innerHTML = html; list._html = html; }
  document.querySelector('[data-srv-title]').textContent = servers.find(s => s.id === selected)?.name || '';
  const text = lines.join('\n') || labels()[18];
  if (text !== log.textContent) {
    const bottom = log.scrollTop + log.clientHeight >= log.scrollHeight - 24;
    log.textContent = text;
    if (bottom) log.scrollTop = log.scrollHeight;
  }
}
async function refresh() {
  clearTimeout(timer);
  const stamp = ++generation;
  const current = () => stamp === generation && state.route === 'servers';
  if (!current()) return;
  try {
    const data = await api.call('servers.list', {});
    if (!current()) return;
    servers = data.servers;
    if (!servers.some(s => s.id === selected)) select(servers[0]?.id || '');
    const server = servers.find(s => s.id === selected);
    if (server && server.logCount !== after) {
      const log = await api.call('servers.logs', { id: selected, after });
      if (!current() || server.id !== selected) return;
      lines = (log.truncated ? [] : lines).concat(log.lines.map(line => line.text)).slice(-800);
      after = log.next;
    }
    patch();
  } catch (e) {
    const box = document.querySelector('[data-srv-list]');
    if (current() && box) { box.textContent = e.message; box._html = null; }
  } finally { if (current()) timer = setTimeout(refresh, 1800); }
}
export default {
  title: 'nav.servers', icon: 'server',
  async load(ctx) {
    try {
      const data = await api.call('versions.list', { type: 'release', limit: 200 });
      versions = data.versions.map(v => v.id);
      if (!form.version) form.version = versions[0] || '';
    } catch (e) { ctx.toast('error', e.message); }
  },
  afterRender() { patch(); refresh(); },
  render() {
    const l = labels();
    const field = (key, name, attrs) => `<label class="field"><span class="label">${name}</span><input class="input" data-focus="srv-${key}" data-input="srv.field" data-key="${key}" value="${esc(form[key])}" ${attrs}></label>`;
    const check = (key, text) => `<div class="row gap-8"><label class="check"><input type="checkbox" data-change="srv.check" data-key="${key}" ${form[key] ? 'checked' : ''}>${text}</label><button class="icon-btn sm" data-action="srv.link" data-key="${key}" aria-label="${text}">${icon('external')}</button></div>`;
    return `${pageHead('VANILLA / JAVA EDITION', t('nav.servers'), l[0], `<button class="btn" data-action="tasks.open">${esc(t('tasks.title'))}</button>`)}
    <div class="srv-grid"><section class="card pad srv-stack"><div class="card-title">${icon('plus')}${l[1]}</div>
    <fieldset class="srv-form" ${busy ? 'disabled' : ''}>
    ${field('name',l[2],'maxlength="32"')}
    <label class="field"><span class="label">${l[3]}</span><input class="input" list="srv-versions" value="${esc(form.version)}" data-input="srv.field" data-key="version" data-focus="srv-version" placeholder="1.21.1"><datalist id="srv-versions">${versions.map(v => `<option value="${esc(v)}"></option>`).join('')}</datalist></label>
    <div class="srv-notice">${l[25]}</div>
    <div class="srv-pair">${field('port',l[4],'type="number" min="1" max="65535"')}${field('maxRamMb',l[5],'type="number" min="512" max="65536"')}</div>
    <div class="srv-network">${[false,true].map((lan,i) => `<label class="check"><input type="radio" name="srv-access" data-change="srv.access" value="${lan}" ${form.lan === lan ? 'checked' : ''}>${l[i+6]}</label>`).join('')}</div>
    <div class="srv-notice" data-srv-warning ${form.lan ? '' : 'hidden'}>${l[8]}</div>
    <div class="srv-terms">${check('eulaAccepted',l[9])}${check('privacyAccepted',l[10])}</div>
    <button class="btn primary" data-action="srv.create">${icon('play')}${busy ? l[26] : l[11]}</button></fieldset></section>
    <div class="srv-stack"><section class="card pad"><div class="card-title">${icon('server')}${l[12]}</div><div data-srv-list>${listHtml()}</div></section>
    <section class="card pad srv-console"><div class="card-title">${l[17]} <span class="hint ellipsis" data-srv-title></span></div><pre data-srv-log></pre></section></div></div>`;
  },
  inputs: { 'srv.field': (_,el) => { form[el.dataset.key] = el.value; } },
  changes: {
    'srv.check': (_,el) => { form[el.dataset.key] = el.checked; },
    'srv.access': (_,el) => { form.lan = el.value === 'true'; document.querySelector('[data-srv-warning]').hidden = !form.lan; },
  },
  actions: {
    'srv.link': (_,el) => api.call('app.openExternal', { target: links[el.dataset.key] }),
    'srv.command': async (ctx,el) => {
      const { id, op } = el.dataset;
      if (op === 'logs') { select(id); patch(); }
      else if (['start','stop','openFolder'].includes(op)) {
        el.disabled = true;
        try { await api.call('servers.' + op, { id }); if (op === 'start') select(id); }
        catch (e) { ctx.toast('error', e.message); }
        finally { el.disabled = false; }
      }
      refresh();
    },
    'srv.create': async ctx => {
      if (busy) return;
      if (!form.version.trim() || !form.eulaAccepted || !form.privacyAccepted) return ctx.toast('error',labels()[24]);
      const port = Number(form.port), maxRamMb = Number(form.maxRamMb);
      if (!form.name.trim() || !Number.isInteger(port) || port<1 || port>65535 || !Number.isInteger(maxRamMb) || maxRamMb<512 || maxRamMb>65536) return ctx.toast('error',labels()[27]);
      busy = true; ctx.renderMain();
      try {
        await api.call('servers.create', { ...form, version: form.version.trim(), port, maxRamMb });
        form.eulaAccepted = form.privacyAccepted = form.lan = false;
        if (state.route === 'servers') ctx.openLayer('tasks', {});
      } catch (e) { ctx.toast('error', e.message); }
      finally { busy = false; if (state.route === 'servers') ctx.renderMain(); }
    },
  },
  onTaskFinished(_, task) { if (task.type === 'server' && task.result?.id) { select(task.result.id); refresh(); } },
};
