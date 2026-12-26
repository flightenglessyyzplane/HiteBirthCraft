import { api } from '../api.js';
import { state } from '../store.js';
import { t } from '../i18n.js';
import { esc, icon, pageHead } from '../ui.js';
import { propertiesHtml, propertiesActions, propertiesInputs, propertiesChanges } from '../server-properties.js';
import { frpHtml, frpActions, frpInputs, frpChanges } from '../server-frp.js';

const messages = {
  'zh-CN': ['Java 版 · 仅允许正版账户加入。退出启动器前请先停服并等待世界保存。','创建服务器','服务器名称','游戏版本','端口','最大内存 (MB)','仅本机','局域网','局域网会监听所有网卡，请确保网络可信并检查防火墙。','我同意 Minecraft EULA','我已阅读隐私声明','下载并启动','我的服务器','尚未创建服务器','启动','停止','目录','日志','等待日志…','正在启动','运行中','正在保存','已停止','进程已退出','请选择版本并确认两项条款','自动匹配已安装的 Java；缺少时可在首页下载。','正在提交…','请检查名称、端口和内存。'],
  'zh-TW': ['Java 版 · 僅允許正版帳戶加入。結束啟動器前請先停止並等待存檔。','建立伺服器','伺服器名稱','遊戲版本','連接埠','最大記憶體 (MB)','僅本機','區域網路','將監聽所有網路介面，請確認網路可信並檢查防火牆。','我同意 Minecraft EULA','我已閱讀隱私權聲明','下載並啟動','我的伺服器','尚未建立伺服器','啟動','停止','資料夾','記錄','等待記錄…','啟動中','執行中','儲存中','已停止','程序已結束','請選擇版本並確認兩項條款','自動比對已安裝的 Java；缺少時可在首頁下載。','提交中…','請檢查名稱、連接埠和記憶體。'],
  'en-US': ['Java Edition · Online accounts only. Stop servers and wait for worlds to save before quitting.','New server','Server name','Game version','Port','Max RAM (MB)','Local only','LAN','LAN listens on all interfaces. Use a trusted network and check your firewall.','I agree to the Minecraft EULA','I have read the privacy statement','Download and start','My servers','No servers yet','Start','Stop','Folder','Logs','Waiting for output…','Starting','Running','Saving','Stopped','Exited','Choose a version and confirm both terms.','Matches installed Java automatically. Install missing runtimes on Home.','Submitting…','Check the name, port and memory.'],
  'ja-JP': ['Java 版の正式リリース · 正規アカウント限定。終了前に停止し、ワールドの保存を待ってください。','サーバーを作成','サーバー名','バージョン','ポート','最大メモリ (MB)','この PC のみ','LAN','すべてのインターフェイスで待ち受けます。ネットワークとファイアウォールを確認してください。','Minecraft EULA に同意する','プライバシー声明を確認した','ダウンロードして起動','サーバー一覧','サーバーはありません','起動','停止','フォルダー','ログ','ログ待機中…','起動中','実行中','保存中','停止済み','終了','バージョンを選択し両方の項目を確認してください。','Java を自動選択します。必要な場合はホームでインストールしてください。','送信中…','名前、ポートとメモリを確認してください。'],
};
const labels = () => messages[state.lang] || messages['en-US'];
const words = {
  vanilla: ['原版','原版','Vanilla','バニラ'], plugins: ['插件','外掛','Plugins','プラグイン'],
  mods: ['模组','模組','Mods','MOD'], hybrid: ['混合','混合','Hybrid','ハイブリッド'],
  engine: ['服务端核心','伺服器核心','Server software','サーバーコア'],
  properties: ['服务器配置','伺服器設定','Settings','サーバー設定'],
  frp: ['FRP 穿透','FRP 穿透','FRP tunnel','FRP トンネル'],
  auto: ['自动下载','自動下載','Auto-download','自動ダウンロード'],
  local: ['本地 JAR','本機 JAR','Local JAR','ローカル JAR'],
  pick: ['选择服务端 JAR','選擇伺服器 JAR','Choose server JAR','サーバー JAR を選択'],
  jar: ['请选择与游戏版本匹配且能独立运行的服务端 JAR。不支持安装器或依赖启动脚本的核心。','請選擇符合遊戲版本且能獨立執行的伺服器 JAR。不支援安裝程式或依賴啟動指令碼的核心。','Choose a standalone server JAR for this game version. Installers and builds that require startup scripts are not supported.','ゲームのバージョンに合った単体で実行できるサーバー JAR を選んでください。インストーラーや起動スクリプトが必要なものは非対応です。'],
  location: ['安装文件夹','安裝資料夾','Install folder','インストール先'],
  chooseLocation: ['选择安装文件夹','選擇安裝資料夾','Choose install folder','インストール先を選択'],
  locationPlaceholder: ['留空使用默认位置，或选择空文件夹','留空使用預設位置，或選擇空資料夾','Blank for the default; or choose an empty folder','空欄で既定の場所、または空のフォルダーを選択'],
  locationHint: ['可自由选择服务器文件的安装文件夹，必须为空文件夹；留空则使用启动器默认位置。','可自由選擇伺服器檔案的安裝資料夾，必須為空；留空則使用啟動器預設位置。','Choose the exact folder for server files. It must be empty. Leave blank for the launcher default.','サーバーファイルのインストール先を自由に選択できます。空のフォルダーが必要です。空欄ならランチャーの既定の場所です。'],
  defaultLocation: ['默认位置：启动器服务器目录下自动创建的文件夹','預設位置：啟動器伺服器目錄下自動建立的資料夾','Default: a generated folder under the launcher server directory','既定：ランチャーのサーバーディレクトリ内に自動作成されるフォルダー'],
  accept: ['我同意所选第三方核心的许可条款，并信任其来源及运行的代码','我同意所選第三方核心的授權條款，並信任其來源及執行的程式碼','I accept the third-party license and trust the source and code of this server software.','選択した外部コアのライセンスに同意し、配布元と実行コードを信頼します'],
  trust: ['请确认第三方许可与信任声明。','請確認第三方授權與信任聲明。','Confirm the third-party license and trust statement.','外部コアのライセンスと信頼性を確認してください。'],
  import: ['导入并启动','匯入並啟動','Import and start','取り込んで起動'],
  vanillaInfo: ['Mojang 官方服务端，保留原版玩法，不加载插件或模组。','Mojang 官方伺服器，保留原版玩法，不載入外掛或模組。','Official Mojang server for unmodified gameplay, without plugins or mods.','Mojang 公式サーバー。プラグインや MOD なしで遊べます。'],
  paperInfo: ['性能优化的插件服，支持 Paper、Spigot 和 Bukkit 插件。','注重效能的外掛伺服器，支援 Paper、Spigot 和 Bukkit 外掛。','Performance-focused server for Paper, Spigot and Bukkit plugins.','パフォーマンス重視。Paper・Spigot・Bukkit プラグインに対応。'],
  purpurInfo: ['基于 Paper，提供更多生物行为和玩法设置。','以 Paper 為基礎，提供更多生物行為和玩法設定。','Built on Paper with additional mob and gameplay settings.','Paper をベースに、モブの動作やゲーム設定を細かく調整できます。'],
  fabricInfo: ['轻量级模组加载器。将兼容的服务端模组放入 mods 文件夹。','輕量級模組載入器。將相容的伺服器模組放入 mods 資料夾。','Lightweight mod loader. Put compatible server mods in the mods folder.','軽量な MOD ローダー。対応するサーバー MOD は mods フォルダーに入れます。'],
  forgeInfo: ['适用于 Minecraft 1.18+ 的 Forge 模组。','適用於 Minecraft 1.18+ 的 Forge 模組。','For Forge mods on Minecraft 1.18+.','Minecraft 1.18 以降の Forge MOD 向け。'],
  neoforgeInfo: ['适用于 Minecraft 1.20.2+ 的 NeoForge 模组。','適用於 Minecraft 1.20.2+ 的 NeoForge 模組。','For NeoForge mods on Minecraft 1.20.2+.','Minecraft 1.20.2 以降の NeoForge MOD 向け。'],
  installer: ['将自动下载并运行官方安装器。','將自動下載並執行官方安裝程式。','The official installer will be downloaded and run automatically.','公式インストーラーを自動でダウンロードして実行します。'],
  install: ['安装并启动','安裝並啟動','Install and start','インストールして起動'],
  arclightInfo: ['同时加载模组与 Bukkit 插件。自动下载采用 Forge 稳定构建。','同時載入模組與 Bukkit 外掛。自動下載採用 Forge 穩定版本。','Combines mods and Bukkit plugins. Auto-download uses stable Forge builds.','MOD と Bukkit プラグインを併用できます。自動取得は Forge 安定版です。'],
  mohistInfo: ['搭配 Forge 模组与 Bukkit 插件，建议先测试兼容性。','搭配 Forge 模組與 Bukkit 外掛，建議先測試相容性。','Combines Forge mods and Bukkit plugins. Test compatibility first.','Forge MOD と Bukkit プラグインを併用できます。事前に互換性を確認してください。'],
  bannerInfo: ['面向 Fabric 模组和 Bukkit 插件。普通模组 JAR 不能直接开服。','適用於 Fabric 模組和 Bukkit 外掛。一般模組 JAR 無法直接開服。','For Fabric mods and Bukkit plugins. A mod JAR alone cannot launch a server.','Fabric MOD と Bukkit プラグイン向け。通常の MOD 単体では起動できません。'],
};
const word = key => words[key][({ 'zh-CN': 0, 'zh-TW': 1, 'ja-JP': 3 })[state.lang] ?? 2];
const categories = {
  vanilla: { icon: 'box', engines: ['vanilla'] }, plugins: { icon: 'puzzle', engines: ['paper','purpur'] },
  mods: { icon: 'layers', engines: ['fabric','forge','neoforge'] }, hybrid: { icon: 'grid', engines: ['arclight','mohist','banner'] },
};
const engineName = engine => engine === 'neoforge' ? 'NeoForge' : engine[0].toUpperCase() + engine.slice(1);
const usesInstaller = engine => ['forge','neoforge'].includes(engine);
const autoOnly = engine => engine === 'vanilla' || usesInstaller(engine);
const drafts = Object.fromEntries(Object.entries(categories).map(([key, group]) => [key, {
  name: 'HBC Server', version: '', port: '25565', maxRamMb: '2048', lan: false,
  eulaAccepted: false, privacyAccepted: false, coreAccepted: false,
  engine: group.engines[0], local: false, jarPath: '', installDir: '',
}]));
let category = 'vanilla', form = drafts.vanilla, panel = 'logs';
const links = { eulaAccepted: 'https://www.minecraft.net/en-us/eula', privacyAccepted: 'https://privacy.microsoft.com/privacystatement' };
let versions = [], servers = [], selected = '', lines = [], after = 0, timer, generation = 0, busy = false;
const statusIndex = { starting: 19, running: 20, stopping: 21, stopped: 22, exited: 23 };
const requiresJar = engine => ['mohist', 'banner'].includes(engine);
function defaultServerLocation() {
  const base = String(state.boot.system?.dataDir || '').trim().replace(/[\\/]+$/, '');
  return base ? `${base}\\servers` : '';
}
function select(id) {
  if (selected !== id) { selected = id; lines = []; after = 0; }
}
function optionsHtml() {
  const { engine, local, jarPath } = form;
  const engines = categories[category].engines;
  const source = autoOnly(engine) || requiresJar(engine)
    ? `<span class="badge accent">${icon(local ? 'folder' : 'download')}${word(local ? 'local' : 'auto')}</span>`
    : `<div class="srv-source">${['auto','local'].map(key => `<button data-action="srv.source" data-source="${key}" aria-pressed="${local === (key === 'local')}">${icon(key === 'auto' ? 'download' : 'folder')}${word(key)}</button>`).join('')}</div>`;
  return `<div class="srv-options">
    <div class="row between wrap"><span class="label">${word('engine')}</span>
      ${engines.length === 1 ? `<strong>${engineName(engine)}</strong>` : `<div class="srv-engines">${engines.map(e => `<button data-action="srv.engine" data-engine="${e}" aria-pressed="${e === engine}">${engineName(e)}</button>`).join('')}</div>`}
    </div>
    <p class="srv-notice">${word(engine + 'Info')} ${usesInstaller(engine) ? `<b>${word('installer')}</b>` : ''}</p>${source}
    ${local ? `<button class="btn sm" data-action="srv.jar">${icon('folder')}${word('pick')}</button>
      ${jarPath ? `<div class="srv-notice srv-file">${esc(jarPath)}</div>` : ''}<p class="srv-notice">${word('jar')}</p>` : ''}
  </div>`;
}
function statusHtml(server) {
  const color = { running: 'green', starting: 'sky', stopping: 'amber', exited: 'rose' }[server.status] || '';
  return `<span class="badge round srv-status ${color}">${esc(labels()[statusIndex[server.status]] || server.status)}</span>`;
}
function listHtml() {
  const l = labels();
  return servers.map(s => {
    const active = ['running', 'starting', 'stopping'].includes(s.status);
    const button = (op, glyph, label) => `<button class="btn sm" data-action="srv.command" data-id="${esc(s.id)}" data-op="${op}" ${op === 'stop' && s.status === 'stopping' ? 'disabled' : ''}>${icon(glyph)}${label}</button>`;
    return `<div class="srv-row ${selected === s.id ? 'active' : ''}">
      <button class="srv-info" data-action="srv.command" data-op="select" data-id="${esc(s.id)}" aria-pressed="${selected === s.id}">
        <span class="srv-mark">${icon(selected === s.id ? 'check' : 'server')}</span>
        <span><span class="row wrap"><strong>${esc(s.name)}</strong>${statusHtml(s)}</span>
          <span class="srv-notice"><b>${esc(engineName(s.engine || 'vanilla'))}</b>${s.build ? ` · ${esc(s.build)}` : ''} · ${esc(s.version)}</span>
          <span class="srv-notice">${s.lan ? 'LAN' : '127.0.0.1'}:${esc(s.port)} · ${esc(s.maxRamMb)} MB</span>
          <span class="srv-notice srv-path" title="${esc(s.directory || '')}">${icon('folder')} ${esc(s.directory || '')}</span></span>
      </button><div class="srv-actions">${active ? button('stop','stop',l[15]) : button('start','play',l[14])}${button('logs','terminal',l[17])}${button('openFolder','folder',l[16])}</div></div>`;
  }).join('') || `<div class="srv-empty">${icon('server')}${l[13]}</div>`;
}
function detailsHtml(server) {
  if (!server) return '';
  const tabs = [['logs','terminal',labels()[17]], ['properties','sliders',word('properties')], ['frp','globe',word('frp')]];
  return `<div class="row between"><div class="card-title ellipsis">${icon('server')}${esc(server.name)}</div>${statusHtml(server)}</div>
    <div class="srv-tabs">${tabs.map(([key,glyph,text]) => `<button data-action="srv.panel" data-panel="${key}" aria-pressed="${key === panel}">${icon(glyph)}${text}</button>`).join('')}</div>
    ${panel === 'properties' ? propertiesHtml(server) : panel === 'frp' ? frpHtml(server) : '<pre data-srv-log></pre>'}`;
}
// Never replace an editor for log output or an unchanged poll.
const detailsKey = server => JSON.stringify([server?.id, server?.name, server?.status, server?.port, panel]);
function patch() {
  const list = document.querySelector('[data-srv-list]'), details = document.querySelector('[data-srv-details]');
  if (!list || !details) return;
  const html = listHtml();
  if (list._html !== html) { list.innerHTML = html; list._html = html; }
  const server = servers.find(s => s.id === selected);
  const key = detailsKey(server);
  if (details.dataset.key !== key) {
    details.hidden = !server;
    details.innerHTML = detailsHtml(server);
    details.dataset.key = key;
  }
  const log = details.querySelector('[data-srv-log]');
  if (!log) return;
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
    patch();
    if (panel === 'logs' && server && server.logCount !== after) {
      const log = await api.call('servers.logs', { id: selected, after });
      if (!current() || server.id !== selected) return;
      lines = (log.truncated ? [] : lines).concat(log.lines.map(line => line.text)).slice(-800);
      after = log.next;
      patch();
    }
  } catch (e) {
    const box = document.querySelector('[data-srv-list]');
    if (current() && box) { box.textContent = e.message; box._html = null; }
  } finally { if (current()) timer = setTimeout(refresh, 1800); }
}
function creationHtml() {
    const l = labels();
    const field = (key, name, attrs) => `<label class="field"><span class="label">${name}</span><input class="input" data-focus="srv-${key}" data-input="srv.field" data-key="${key}" value="${esc(form[key])}" ${attrs}></label>`;
    const check = (key, text) => `<div class="row gap-8"><label class="check"><input type="checkbox" data-change="srv.check" data-key="${key}" ${form[key] ? 'checked' : ''}>${text}</label><button class="icon-btn sm" data-action="srv.link" data-key="${key}" aria-label="${text}">${icon('external')}</button></div>`;
    return `<fieldset class="srv-form" ${busy ? 'disabled' : ''}>
    <div class="srv-tabs srv-kinds">${Object.entries(categories).map(([key,group]) => `<button data-action="srv.kind" data-kind="${key}" aria-pressed="${key === category}">${icon(group.icon)}${word(key)}</button>`).join('')}</div>
    ${optionsHtml()}
    ${field('name',l[2],'maxlength="32"')}
    <label class="field"><span class="label">${l[3]}</span><input class="input" list="srv-versions" value="${esc(form.version)}" data-input="srv.field" data-key="version" data-focus="srv-version" placeholder="1.21.1"><datalist id="srv-versions">${versions.map(v => `<option value="${esc(v)}"></option>`).join('')}</datalist></label>
    <div class="field">
      <label class="label" for="srv-install-dir">${icon('folder')} ${word('location')}</label>
      <div class="srv-dir-row">
        <input class="input mono grow srv-dir-input" id="srv-install-dir" type="text" spellcheck="false" autocomplete="off" data-focus="srv-installDir" data-input="srv.field" data-key="installDir" value="${esc(form.installDir)}" placeholder="${esc(word('locationPlaceholder'))}" aria-label="${esc(word('location'))}">
        <button type="button" class="btn" data-action="srv.chooseDir">${icon('folder')}${word('chooseLocation')}</button>
      </div>
      <div class="path-box srv-dir-preview mt-8"><span class="grow ellipsis" data-srv-dir-preview title="${esc(form.installDir.trim() || defaultServerLocation())}">${esc(form.installDir.trim() || defaultServerLocation() || word('locationPlaceholder'))}</span></div>
      <div class="hint mt-8">${word('locationHint')}</div>
    </div>
    <div class="srv-notice">${l[25]}</div>
    <div class="srv-pair">${field('port',l[4],'type="number" min="1" max="65535"')}${field('maxRamMb',l[5],'type="number" min="512" max="65536"')}</div>
    <div class="srv-network">${[false,true].map((lan,i) => `<label class="check"><input type="radio" name="srv-access" data-change="srv.access" value="${lan}" ${form.lan === lan ? 'checked' : ''}>${l[i+6]}</label>`).join('')}</div>
    <div class="srv-notice" data-srv-warning ${form.lan ? '' : 'hidden'}>${l[8]}</div>
    <div class="srv-terms">${check('eulaAccepted',l[9])}${check('privacyAccepted',l[10])}
      ${form.engine !== 'vanilla' ? `<label class="check"><input type="checkbox" data-change="srv.check" data-key="coreAccepted" ${form.coreAccepted ? 'checked' : ''}>${word('accept')}</label>` : ''}</div>
    <button class="btn primary" data-action="srv.create">${icon('play')}${busy ? l[26] : form.local ? word('import') : usesInstaller(form.engine) ? word('install') : l[11]}</button></fieldset>`;
}
function updateCreation() {
  const box = document.querySelector('[data-srv-creation]');
  if (!box) return;
  const action = box.contains(document.activeElement) && document.activeElement.dataset.action;
  box.innerHTML = creationHtml();
  if (['srv.kind','srv.engine','srv.source'].includes(action)) {
    box.querySelector(`[data-action="${action}"][aria-pressed=true]`)?.focus({ preventScroll: true });
  }
}
function setSource(engine, local, jarPath = '') {
  Object.assign(form, { engine, local, jarPath, coreAccepted: false });
  updateCreation();
}
export default {
  title: 'nav.servers', icon: 'server',
  async load(ctx) {
    try {
      const data = await api.call('versions.list', { type: 'release', limit: 200 });
      versions = data.versions.map(v => v.id);
      for (const draft of Object.values(drafts)) if (!draft.version) draft.version = versions[0] || '';
    } catch (e) { ctx.toast('error', e.message); }
  },
  afterRender() { patch(); refresh(); },
  render() {
    const l = labels(), server = servers.find(s => s.id === selected);
    return `${pageHead('SERVER / JAVA EDITION', t('nav.servers'), l[0], `<button class="btn" data-action="tasks.open">${esc(t('tasks.title'))}</button>`)}
    <div class="srv-grid"><section class="card pad srv-stack"><div class="card-title">${icon('plus')}${l[1]}</div>
      <div data-srv-creation>${creationHtml()}</div></section>
    <div class="srv-stack"><section class="card pad"><div class="card-title">${icon('server')}${l[12]}</div><div data-srv-list>${listHtml()}</div></section>
    <section class="card pad srv-console" data-srv-details data-key="${esc(detailsKey(server))}" ${server ? '' : 'hidden'}>${detailsHtml(server)}</section></div></div>`;
  },
  inputs: { ...propertiesInputs, ...frpInputs, 'srv.field': (_,el) => {
    form[el.dataset.key] = el.value;
    if (el.dataset.key === 'installDir') {
      const value = el.value.trim() || defaultServerLocation() || word('locationPlaceholder');
      const preview = document.querySelector('[data-srv-dir-preview]');
      if (preview) { preview.textContent = value; preview.title = value; }
    }
  } },
  changes: {
    ...propertiesChanges, ...frpChanges,
    'srv.check': (_,el) => { form[el.dataset.key] = el.checked; },
    'srv.access': (_,el) => { form.lan = el.value === 'true'; document.querySelector('[data-srv-warning]').hidden = !form.lan; },
  },
  actions: {
    ...propertiesActions, ...frpActions,
    'srv.kind': (_,el) => {
      const key = el.dataset.kind;
      if (busy || category === key || !Object.hasOwn(drafts, key)) return;
      category = key; form = drafts[key]; updateCreation();
    },
    'srv.engine': (_,el) => {
      const engine = el.dataset.engine;
      if (!busy && engine !== form.engine && categories[category].engines.includes(engine)) setSource(engine, requiresJar(engine));
    },
    'srv.source': (_,el) => {
      const local = el.dataset.source === 'local';
      if (!busy && form.local !== local && !autoOnly(form.engine) && !requiresJar(form.engine)) setSource(form.engine, local);
    },
    'srv.chooseDir': async (ctx) => {
      if (busy) return;
      try {
        const res = await api.call('app.chooseFolder', { title: word('chooseLocation') });
        if (res && !res.cancelled && res.path) {
          form.installDir = res.path;
          updateCreation();
          document.getElementById('srv-install-dir')?.focus({ preventScroll: true });
        }
      } catch (e) { ctx.toast('error', e.message); }
    },
    'srv.jar': async (ctx,el) => {
      if (busy || !form.local) return;
      el.disabled = true;
      try {
        const file = await api.call('dialog.openFile', { kind: 'serverJar' });
        if (!busy && el.isConnected && !file.cancelled && file.path) setSource(form.engine, true, file.path);
      } catch (e) { ctx.toast('error', e.message); }
      finally { el.disabled = false; }
    },
    'srv.panel': (_,el) => {
      if (panel === el.dataset.panel) return;
      panel = el.dataset.panel; patch(); refresh();
      document.querySelector('[data-action="srv.panel"][aria-pressed=true]')?.focus({ preventScroll: true });
    },
    'srv.link': (_,el) => api.call('app.openExternal', { target: links[el.dataset.key] }),
    'srv.command': async (ctx,el) => {
      const { id, op } = el.dataset;
      if (op === 'logs' || op === 'select') {
        if (op === 'logs') panel = 'logs';
        select(id); patch();
        document.querySelector('[data-srv-details]')?.scrollIntoView({ block: 'nearest' });
      }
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
      if ((form.local || requiresJar(form.engine)) && !form.jarPath) return ctx.toast('error',word('jar'));
      if (!form.version.trim() || !form.eulaAccepted || !form.privacyAccepted) return ctx.toast('error',labels()[24]);
      if (form.engine !== 'vanilla' && !form.coreAccepted) return ctx.toast('error',word('trust'));
      const port = Number(form.port), maxRamMb = Number(form.maxRamMb);
      if (!form.name.trim() || !Number.isInteger(port) || port<1 || port>65535 || !Number.isInteger(maxRamMb) || maxRamMb<512 || maxRamMb>65536) return ctx.toast('error',labels()[27]);
      busy = true; updateCreation();
      try {
        const { local, jarPath, ...params } = form;
        await api.call('servers.create', { ...params, version: form.version.trim(), installDir: form.installDir.trim(), port, maxRamMb, ...(local ? { jarPath } : {}) });
        form.coreAccepted = form.eulaAccepted = form.privacyAccepted = form.lan = false;
        form.installDir = '';
        if (state.route === 'servers') ctx.openLayer('tasks', {});
      } catch (e) { ctx.toast('error', e.message); }
      finally { busy = false; updateCreation(); }
    },
  },
  onTaskFinished(_, task) { if (task.type === 'server' && task.result?.id && panel === 'logs') { select(task.result.id); refresh(); } },
};
