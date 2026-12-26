import { api } from './api.js';
import { state } from './store.js';
import { esc } from './ui.js';

const drafts = new Map();
const zh = () => state.lang?.startsWith('zh');
const text = (cn, en) => zh() ? cn : en;
const labels = { true: '开启', false: '关闭', survival: '生存', creative: '创造', adventure: '冒险', spectator: '旁观', peaceful: '和平', easy: '简单', normal: '普通', hard: '困难' };
const types = { boolean: '布尔', integer: '整数', text: '文本', enum: '枚举' };
const dirty = d => Object.keys(d.changes).length;

function fieldHtml(id, d, f) {
  const key = f.key, value = d.changes[key] ?? d.data.values[key];
  const attrs = `data-id="${esc(id)}" data-key="${esc(key)}" data-focus="srv-prop-${esc(key)}"`;
  let control;
  if (f.choices) {
    const options = f.choices.map(v => `<option value="${esc(v)}" ${value === v ? 'selected' : ''}>${zh() ? labels[v] + ' · ' : ''}${esc(v)}</option>`);
    if (!f.choices.includes(value)) options.unshift(`<option selected disabled>${esc(value)} (${text('原值', 'original')})</option>`);
    control = `<select class="select" data-change="srv.prop" ${attrs}>${options.join('')}</select>`;
  } else if (f.type === 'text') {
    control = `<textarea class="input" rows="2" maxlength="${f.max}" data-input="srv.prop" ${attrs}>\n${esc(value)}</textarea>`;
  } else {
    control = `<input class="input" type="number" min="${f.min}" max="${f.max}" required step="1" data-input="srv.prop" ${attrs} value="${esc(value)}">`;
  }
  const range = f.choices?.join(' / ') ?? `${f.min}–${f.max}${f.type === 'text' ? text(' 个 UTF-16 单元', ' UTF-16 units') : ''}`;
  return `<label class="srv-prop-field${Object.hasOwn(d.changes, key) ? ' modified' : ''}">
    <span class="label">${zh() ? esc(f.title) : esc(key)} ${zh() ? `<code>${esc(key)}</code>` : ''}</span>
    ${control}<span>${esc(zh() ? f.zh : f.en)}</span><small>${esc(text(types[f.type], f.type))} · ${esc(range)}</small></label>`;
}

export function propertiesHtml(server) {
  if (!server) return '';
  const { id, status } = server;
  if (!['stopped', 'exited'].includes(status)) return `<div class="srv-notice">${text('请先停服，等待世界保存完成后再载入配置。', 'Stop the server and wait for the world to save before loading settings.')}</div>`;
  const d = drafts.get(id) || { changes: {} };
  const button = (op, label, primary = false) => `<button class="btn sm ${primary ? 'primary' : ''}" data-action="srv.props.${op}" data-id="${esc(id)}" ${d.busy ? 'disabled' : ''}>${label}</button>`;
  const save = () => button('save', text('保存更改', 'Save changes'), true);
  return `<div class="srv-props">
    <div class="srv-prop-bar"><strong>server.properties</strong>
      <button type="button" class="btn sm ghost" data-action="srv.props.wiki">Minecraft Wiki ↗</button>
      ${button('load', d.busy ? text('处理中…', 'Working…') : d.data ? text('重新载入', 'Reload') : text('载入配置', 'Load settings'), !d.data)}
      ${d.data ? save() : ''}</div>
    <div class="srv-notice">${text('保存后下次启动生效。启动器管理正版验证、绑定地址和端口，并禁用 RCON、Query、JMX 及远程管理接口。', 'Changes apply on next start. The launcher maintains online mode, address and port, and disables RCON, Query, JMX and remote management.')}</div>
    ${d.error ? `<div class="srv-prop-error" role="alert">${esc(d.error)}</div>` : ''}
    ${d.confirm ? `<div class="srv-prop-bar">${text('放弃未保存的修改？', 'Discard unsaved changes?')}${button('discard', text('放弃并重载', 'Discard and reload'))}${button('cancel', text('取消', 'Cancel'))}</div>` : ''}
    ${d.data ? `<div class="srv-notice">${text('下列范围为编辑器限制。缺失项显示参考默认值，仅修改后写入；不同版本支持的选项可能不同。', 'Editor limits shown. Missing settings show suggested defaults and are written only if changed. Support varies by version.')}</div>
    <fieldset class="srv-prop-grid" ${d.busy ? 'disabled' : ''}>${d.data.fields.map(f => fieldHtml(id, d, f)).join('')}</fieldset>
    <div class="srv-prop-bar">${save()}</div>` : ''}
  </div>`;
}

function edit(_, el) {
  const { id, key } = el.dataset, d = drafts.get(id);
  if (!d?.data || d.busy || !Object.hasOwn(d.data.values, key)) return;
  if (el.value === d.data.values[key]) delete d.changes[key];
  else d.changes[key] = el.value;
  el.closest('.srv-prop-field')?.classList.toggle('modified', Object.hasOwn(d.changes, key));
}

async function request(ctx, el, op) {
  const id = el.dataset.id;
  const d = drafts.get(id) || { changes: {} };
  if (d.busy) return;
  drafts.set(id, d);
  d.confirm = op === 'load' && dirty(d) > 0;
  if (d.confirm || op === 'cancel') return ctx.renderMain();
  const params = { id };
  if (op === 'save') {
    if (!d.data || !dirty(d)) return ctx.toast('info', text('没有需要保存的修改。', 'No changes to save.'));
    for (const f of d.data.fields) {
      const v = d.changes[f.key];
      if (v != null && f.type === 'integer' && (!/^\d+$/.test(v) || +v < f.min || +v > f.max)) {
        return ctx.toast('error', `${text(f.title, f.key)} · ${text('请输入整数', 'Enter an integer')} ${f.min}–${f.max}`);
      }
    }
    Object.assign(params, { revision: d.data.revision, changes: { ...d.changes } });
  }
  d.busy = true; d.error = ''; ctx.renderMain();
  try {
    d.data = await api.call('servers.properties', params);
    d.changes = {};
    if (op === 'save') ctx.toast('success', text('已保存，下次启动生效。', 'Saved for the next start.'));
  } catch (e) {
    d.error = e.code === 'SERVER_PROPERTIES_CONFLICT' ? text('文件已在外部修改。请记下修改，再重新载入。', 'File changed on disk. Note your changes before reloading.') : e.message;
  } finally {
    d.busy = false;
    if (state.route === 'servers') ctx.renderMain();
  }
}

export const propertiesActions = {
  'srv.props.wiki': () => api.call('app.openExternal', { target: zh() ? 'https://zh.minecraft.wiki/w/Server.properties' : 'https://minecraft.wiki/w/Server.properties' }),
  'srv.props.load': (ctx, el) => request(ctx, el, 'load'),
  'srv.props.save': (ctx, el) => request(ctx, el, 'save'),
  'srv.props.discard': (ctx, el) => request(ctx, el, 'discard'),
  'srv.props.cancel': (ctx, el) => request(ctx, el, 'cancel'),
};
export const propertiesInputs = { 'srv.prop': edit };
export const propertiesChanges = { 'srv.prop': edit };
