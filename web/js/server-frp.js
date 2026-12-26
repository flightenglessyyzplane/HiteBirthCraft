import { api } from './api.js';
import { esc } from './ui.js';
import { state } from './store.js';

const drafts = new Map();
const chinese = () => state.lang?.startsWith('zh');
const msg = (cn, en) => chinese() ? cn : en;
const panel = el => el.closest('[data-frp-id]');
function draft(id) {
  if (!drafts.has(id)) drafts.set(id, { host: '', serverPort: '7000', remotePort: '25565', frpcPath: '' });
  return drafts.get(id);
}

function paint(root, result) {
  const running = !!result?.running;
  const badge = root.querySelector('[data-frp-state]');
  badge.classList.toggle('amber', running);
  badge.textContent = !result ? msg('状态未知', 'Unknown') : running ? msg('frpc 运行中', 'frpc running') :
    result.exitCode != null ? `${msg('frpc 已退出', 'frpc exited')} (${result.exitCode})` : msg('未运行', 'Stopped');
  root.querySelector('[data-frp-address]').textContent = running ? result.address : '—';
  root.querySelector('fieldset').disabled = running || !!root.busy;
  root.querySelector('[data-action="frp.start"]').disabled = !result || running || !!root.busy || root.dataset.ready !== 'true';
  root.querySelector('[data-action="frp.stop"]').disabled = !!root.busy || (!!result && !running);
}

async function poll(root) {
  if (!root?.isConnected) return;
  if (!root.busy) {
    const revision = root.revision;
    const result = await api.call('servers.frp', { id: root.dataset.frpId, action: 'status' }).catch(() => null);
    if (root.isConnected && revision === root.revision) paint(root, result);
  }
  if (root.isConnected) setTimeout(() => poll(root), 3000);
}

let serial = 0;
export function frpHtml(server) {
  if (!server) return '';
  const id = String(server.id), data = draft(id), ready = server.status === 'running';
  const uid = `frp-panel-${++serial}`;
  queueMicrotask(() => poll(document.getElementById(uid)));
  const field = (key, label, type = 'number') => `<label class="field"><span class="label">${label}</span>
    <input class="input" type="${type}" required autocomplete="off" spellcheck="false" data-frp-field="${key}"
      ${type === 'number' ? 'min="1" max="65535"' : 'maxlength="253" placeholder="frp.example.com"'}
      data-input="frp.field" data-change="frp.field" value="${esc(data[key])}"></label>`;
  return `<section id="${uid}" class="card pad frp-panel" data-frp-id="${esc(id)}" data-ready="${ready}">
    <div class="row between wrap gap-8"><div class="card-title">${msg('自建 FRP 映射', 'Self-hosted FRP')} · TCP</div>
      <span class="badge" data-frp-state aria-live="polite">${msg('检查中…', 'Checking…')}</span></div>
    <div class="card-desc">${msg('仅连接你管理的 frps。映射将向公网开放本服，请开启正版验证和白名单。', 'Use your own frps only. This exposes the game publicly. Enable online mode and the allowlist.')}</div>
    <fieldset>
      <div class="frp-client"><button type="button" class="btn sm" data-action="frp.choose">${msg('选择官方 frpc.exe', 'Choose official frpc.exe')}</button>
        <span data-frp-path>${esc(data.frpcPath || msg('尚未选择', 'Not selected'))}</span></div>
      <div class="frp-fields">${field('host', msg('frps 域名或 IPv4', 'frps host or IPv4'), 'text')}
        ${field('serverPort', msg('控制端口', 'Control port'))}${field('remotePort', msg('公网游戏端口', 'Public game port'))}</div>
      <label class="field"><span class="label">Token · ${msg('仅供本次启动，不保存', 'For this start only, not saved')}</span>
        <input class="input" type="password" autocomplete="new-password" maxlength="512" required data-frp-secret></label>
    </fieldset>
    <div class="sub-card frp-route"><code>127.0.0.1:${esc(server.port)}</code><span>→</span><code data-frp-address>—</code></div>
    <div class="card-desc">${ready ? msg('进程运行不代表映射成功。请从外网用 Minecraft Java 验证上方地址。', 'A running process does not prove connectivity. Test the address from another network in Minecraft Java.') : msg('请先在启动器中启动此 Java 服务器并等待就绪。', 'Start this Java server in the launcher and wait until ready.')}</div>
    <div class="row wrap gap-8"><button type="button" class="btn primary" disabled data-action="frp.start">${msg('启动映射', 'Start mapping')}</button>
      <button type="button" class="btn" disabled data-action="frp.stop">${msg('停止映射', 'Stop mapping')}</button></div>
  </section>`;
}

function record(_, el) {
  const key = el.dataset.frpField;
  if (['host', 'serverPort', 'remotePort'].includes(key)) draft(panel(el).dataset.frpId)[key] = el.value;
}
export const frpInputs = { 'frp.field': record };
export const frpChanges = { 'frp.field': record };

async function control(root, action) {
  if (root.busy) return;
  const id = root.dataset.frpId, params = { id, action };
  if (action === 'start') {
    const data = draft(id);
    if (!data.frpcPath) throw new Error(msg('请先选择官方 frpc.exe', 'Select official frpc.exe first'));
    for (const input of root.querySelectorAll('input')) if (!input.reportValidity()) return;
    const secret = root.querySelector('[data-frp-secret]');
    Object.assign(params, { frpcPath: data.frpcPath, host: data.host.trim(), serverPort: Number(data.serverPort),
      remotePort: Number(data.remotePort), token: secret.value });
    secret.value = '';
  }
  root.busy = true;
  root.revision = (root.revision || 0) + 1;
  root.querySelectorAll('button,fieldset').forEach(el => { el.disabled = true; });
  let result;
  try {
    const request = api.call('servers.frp', params);
    delete params.token; // Bridge serializes synchronously. Never keep the token in the draft.
    result = await request;
  } finally {
    root.busy = false;
    root.querySelector('[data-action="frp.choose"]').disabled = false;
    paint(root, result);
  }
}

export const frpActions = {
  'frp.choose': async (_, el) => {
    const root = panel(el), id = root.dataset.frpId;
    const file = await api.call('dialog.openFile', { kind: 'frpc' });
    if (!file?.path || file.cancelled) return;
    draft(id).frpcPath = file.path;
    root.querySelector('[data-frp-path]').textContent = file.path;
  },
  'frp.start': (_, el) => control(panel(el), 'start'),
  'frp.stop': (_, el) => control(panel(el), 'stop'),
};
