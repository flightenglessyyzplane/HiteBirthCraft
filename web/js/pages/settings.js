// Settings — global memory/Java/launch args, download sources & keys,
// integration toggles, about/system info and explicit save with feedback.
import { api } from '../api.js';
import { state, ui } from '../store.js';
import { t } from '../i18n.js';
import * as U from '../ui.js';

function markDirtyDom() {
  const ui_ = state.ui.settings; if (ui_) ui_.dirty = true;
  const bar = document.querySelector('[data-save-info]'); if (bar) { bar.classList.add('dirty'); bar.innerHTML = `<i class="dot amber"></i>${U.esc(t('settings.dirty'))}`; }
}

function val(form, name) {
  const el = form.querySelector(`[name="${name}"]`);
  if (!el) return '';
  if (el.type === 'checkbox') return !!el.checked;
  return el.value;
}

const PAGE = {
  title: 'nav.settings', icon: 'settings',

  render(ctx) {
    const s = state.settings;
    const sys = state.boot.system || {};
    const javas = state.boot.javas || [];
    const paths = sys.paths || {};
    const selectedJava = (s.javaPath || '').trim();
    const javaRows = javas.length ? javas.map((j) => `<div class="java-row ${selectedJava && selectedJava === j.path ? 'selected' : ''}" data-java-row data-path="${U.esc(j.path)}">
        <span class="jr-ico">${U.icon('cpu')}</span>
        <div class="jr-main"><div class="jr-name">Java ${U.esc(String(j.major ?? '?'))} · ${U.esc(j.vendor || 'Java')} · ${U.esc(j.version || '')} <span class="badge">${U.esc(j.arch || '')}</span>${j.isDefault ? `<span class="badge accent">${U.esc(t('settings.javaDefault'))}</span>` : ''}</div><div class="jr-path">${U.esc(j.path || '')}</div></div>
        <button type="button" class="btn sm" data-action="settings.useJava" data-path="${U.esc(j.path)}">${U.icon('check')}${U.esc(t('settings.javaUse'))}</button>
      </div>`).join('') : `<div class="info-box">${U.icon('info')}<div>${U.esc(t('settings.noJavaDetected'))}</div></div>`;

    const setRow = (label, desc, control) => `<div class="set-row"><div><div class="sr-label">${U.esc(label)}</div>${desc ? `<div class="sr-desc">${U.esc(desc)}</div>` : ''}</div><div class="sr-control">${control}</div></div>`;
    const switchRow = (name, label, desc, checked) => setRow(label, desc, `<label class="switch"><input type="checkbox" name="${name}" data-change="settings.dirty" ${checked ? 'checked' : ''} aria-label="${U.esc(label)}"></label>`);

    const aboutItem = (k, v, mono = false) => `<div class="about-item"><div class="k">${U.esc(k)}</div><div class="v ${mono ? 'mono' : ''}">${U.esc(v ?? '—')}</div></div>`;

    return `${U.pageHead(t('settings.eyebrow'), t('settings.title'), t('settings.sub'), `<span class="badge green">${U.icon('shield')}${U.esc(t('settings.localOnly'))}</span>`)}
      <div id="settings-form">
        <div class="settings-grid">
          <div class="settings-col">
            <section class="card set-card">
              <div class="set-head"><span class="sh-ico">${U.icon('memory')}</span><div><h3>${U.esc(t('settings.memoryTitle'))}</h3><p>${U.esc(t('settings.memoryDesc'))}</p></div></div>
              ${switchRow('f-autoMemory', t('settings.autoMemory'), t('settings.autoMemoryDesc'), s.autoMemory !== false)}
              <div class="mem-inputs">
                <div class="field"><label class="label" for="set-mem-min">${U.esc(t('settings.memoryMin'))}</label><div class="input-suffix"><input class="input" id="set-mem-min" name="f-memoryMinMb" type="number" min="128" step="128" value="${U.esc(String(s.memoryMinMb ?? 512))}" data-focus="set-memory-min" data-input="settings.dirty"><span class="unit">MB</span></div></div>
                <div class="field"><label class="label" for="set-mem-max">${U.esc(t('settings.memoryMax'))}</label><div class="input-suffix"><input class="input" id="set-mem-max" name="f-memoryMaxMb" type="number" min="256" step="128" value="${U.esc(String(s.memoryMaxMb ?? 4096))}" data-focus="set-memory-max" data-input="settings.dirty"><span class="unit">MB</span></div></div>
              </div>
              <div class="hint mt-8">${U.esc(t('settings.memoryHint', { total: sys.totalMemMb || '—' }))}</div>
            </section>

            <section class="card set-card">
              <div class="set-head"><span class="sh-ico">${U.icon('cpu')}</span><div><h3>${U.esc(t('settings.javaTitle'))}</h3><p>${U.esc(t('settings.javaDesc'))}</p></div></div>
              <div class="label">${U.esc(t('settings.javaDetected'))} <span class="badge">${javas.length}</span></div>
              <div class="java-detected">${javaRows}</div>
              <div class="field mt-12"><label class="label" for="set-java-path">${U.esc(t('settings.javaPath'))} <span class="opt">${U.esc(t('settings.javaPathHint'))}</span></label>
                <div class="input-group"><input class="input mono" id="set-java-path" name="f-javaPath" list="set-java-list" type="text" data-focus="set-java-path" data-input="settings.dirty" value="${U.esc(s.javaPath || '')}" placeholder="${U.esc(t('settings.javaAuto'))}"><button type="button" class="btn sm" data-action="settings.browseJava">${U.icon('folder')}${U.esc(t('common.browse'))}</button><button type="button" class="btn sm ghost" data-action="settings.autoJava">${U.icon('refresh')}${U.esc(t('settings.javaAuto'))}</button></div>
                <datalist id="set-java-list">${javas.map((j) => `<option value="${U.esc(j.path)}">${U.esc('Java ' + (j.major ?? '?') + ' · ' + (j.vendor || ''))}</option>`).join('')}</datalist></div>
              <div class="form-grid mt-12">
                <div class="field"><label class="label" for="set-javaw">${U.esc(t('settings.javaWindow'))}</label><select class="select" id="set-javaw" name="f-javaWindow" data-change="settings.dirty"><option value="javaw" ${s.javaWindow !== 'java' ? 'selected' : ''}>javaw</option><option value="java" ${s.javaWindow === 'java' ? 'selected' : ''}>java</option></select><span class="hint">${U.esc(t('settings.javaWindowHint'))}</span></div>
              </div>
              <div class="field mt-12"><label class="label" for="set-jvm">${U.esc(t('settings.jvmArgs'))} <span class="opt">${U.esc(t('settings.argsHint'))}</span></label><textarea class="textarea mono" id="set-jvm" name="f-jvmArgs" rows="2" data-focus="set-jvm-args" data-input="settings.dirty" placeholder="-XX:+UseG1GC">${U.esc(s.jvmArgs || '')}</textarea></div>
              <div class="field mt-12"><label class="label" for="set-game">${U.esc(t('settings.gameArgs'))} <span class="opt">${U.esc(t('settings.argsHint'))}</span></label><textarea class="textarea mono" id="set-game" name="f-gameArgs" rows="2" data-focus="set-game-args" data-input="settings.dirty" placeholder="--fullscreen">${U.esc(s.gameArgs || '')}</textarea></div>
            </section>

            <section class="card set-card">
              <div class="set-head"><span class="sh-ico">${U.icon('download')}</span><div><h3>${U.esc(t('settings.downloadTitle'))}</h3><p>${U.esc(t('settings.downloadDesc'))}</p></div></div>
              <div class="set-row"><div><div class="sr-label">${U.esc(t('settings.mirror'))}</div><div class="sr-desc">${U.esc(t('settings.mirrorDesc'))}</div></div><div class="sr-control"><select class="select" name="f-downloadMirror" data-change="settings.dirty" aria-label="${U.esc(t('settings.mirror'))}"><option value="bmclapi" ${s.downloadMirror !== 'official' ? 'selected' : ''}>BMCLAPI</option><option value="official" ${s.downloadMirror === 'official' ? 'selected' : ''}>${U.esc(t('settings.official'))}</option></select></div></div>
              ${setRow(t('settings.threads'), t('settings.threadsDesc'), `<input class="input" style="width:96px" name="f-downloadThreads" type="number" min="1" max="32" step="1" value="${U.esc(String(s.downloadThreads ?? 16))}" data-focus="set-threads" data-input="settings.dirty" aria-label="${U.esc(t('settings.threads'))}">`)}
              <div class="info-box mt-12">${U.icon('key')}<div><b>${U.esc(t('settings.zeroConfigTitle'))}</b><br><span class="hint">${U.esc(t('settings.zeroConfigHint'))}</span></div></div>
              <div class="success-box mt-12">${U.icon('check-circle')}<div><b>CurseForge · MCIMirror</b><br><span class="hint">${U.esc(t('settings.zeroConfigCf'))}</span></div></div>
              <div class="success-box mt-12">${U.icon('shield')}<div><b>Microsoft · OAuth 2.0 PKCE</b><br><span class="hint">${U.esc(t('settings.zeroConfigMs'))}</span></div></div>
              <div class="success-box mt-12">${U.icon('server')}<div><b>Yggdrasil Connect · LittleSkin</b><br><span class="hint">${U.esc(t('settings.zeroConfigYgg'))}</span></div></div>
            </section>
          </div>

          <div class="settings-col">
            <section class="card set-card">
              <div class="set-head"><span class="sh-ico">${U.icon('sliders')}</span><div><h3>${U.esc(t('settings.integrationTitle'))}</h3><p>${U.esc(t('settings.integrationDesc'))}</p></div></div>
              <label class="field mt-12"><span class="label">${U.esc(t('settings.msClientId'))} · ${U.esc(t('common.optional'))}</span>
                <input class="input mono" name="f-msClientId" data-input="settings.dirty" data-focus="set-ms-client" value="${U.esc(s.microsoftClientId || '')}" autocomplete="off" spellcheck="false" placeholder="xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx">
                <span class="hint">${U.esc(t('acct.ms.registration'))}</span></label>
              ${switchRow('f-smtcEnabled', t('settings.smtc'), t('settings.smtcDesc'), s.smtcEnabled !== false)}
              ${switchRow('f-checkUpdatesOnStart', t('settings.checkUpdates'), t('settings.checkUpdatesDesc'), s.checkUpdatesOnStart !== false)}
              ${switchRow('f-showSnapshots', t('settings.showSnapshots'), t('settings.showSnapshotsDesc'), !!s.showSnapshots)}
              ${switchRow('f-closeToTray', t('settings.closeToTray'), t('settings.closeToTrayDesc'), s.closeToTray !== false)}
            </section>

            <section class="card set-card">
              <div class="set-head"><span class="sh-ico">${U.icon('info')}</span><div><h3>${U.esc(t('settings.aboutTitle'))}</h3><p>${U.esc(t('settings.aboutDesc'))}</p></div></div>
              <div class="row gap-12 mb-12"><img src="./assets/icon.svg" alt="" width="48" height="48" style="border-radius:14px;box-shadow:var(--shadow-sm)"><div><div class="strong" style="font-size:15px">Hite Birth Craft Launcher</div><div class="tiny faint">${U.esc(t('settings.aboutTagline'))}</div></div><span class="badge accent" style="margin-left:auto">v${U.esc(sys.appVersion || '—')}</span></div>
              <div class="about-grid">
                ${aboutItem(t('settings.about.version'), sys.appVersion || '—')}
                ${aboutItem(t('settings.about.os'), sys.os || '—')}
                ${aboutItem(t('settings.about.cpu'), sys.cpu || '—')}
                ${aboutItem(t('settings.about.totalMem'), U.fmtMegabytes(sys.totalMemMb || 0))}
                ${aboutItem(t('settings.about.webview'), sys.webviewVersion || '—')}
                ${aboutItem(t('settings.about.storage'), U.fmtMegabytes(sys.totalStorageUsedMb || 0))}
                ${aboutItem(t('settings.about.dataDir'), sys.dataDir || paths.shared || '—', true)}
                ${aboutItem(t('settings.about.webUrl'), sys.webUrl || '—', true)}
              </div>
              <div class="row gap-8 wrap mt-16">
                <button type="button" class="btn sm" data-action="settings.openFolder" data-kind="data">${U.icon('folder')}${U.esc(t('settings.openData'))}</button>
                <button type="button" class="btn sm" data-action="settings.openFolder" data-kind="instances">${U.icon('box')}${U.esc(t('settings.openInstances'))}</button>
                <button type="button" class="btn sm" data-action="settings.openFolder" data-kind="logs">${U.icon('terminal')}${U.esc(t('settings.openLogs'))}</button>
                <button type="button" class="btn sm" data-action="settings.openFolder" data-kind="exports">${U.icon('save')}${U.esc(t('settings.openExports'))}</button>
              </div>
              ${paths.shared ? `<div class="path-box mt-12"><span class="grow">${U.esc(paths.shared)}</span><button type="button" class="icon-btn sm" data-action="settings.copyPath" data-path="${U.esc(paths.shared)}" title="${U.esc(t('common.copy'))}">${U.icon('copy')}</button></div>` : ''}
            </section>

            <section class="card set-card">
              <div class="set-head"><span class="sh-ico">${U.icon('info')}</span><div><h3>${U.esc(t('settings.tipsTitle'))}</h3></div></div>
              <div class="info-box mb-8">${U.icon('memory')}<div>${U.esc(t('settings.tipMemory'))}</div></div>
              <div class="info-box mb-8">${U.icon('key')}<div>${U.esc(t('settings.tipKey'))}</div></div>
              <div class="info-box">${U.icon('shield')}<div>${U.esc(t('settings.tipLocal'))}</div></div>
            </section>
          </div>
        </div>
      </div>
      <div class="save-bar">
        <div class="sb-info" data-save-info><i class="dot"></i>${U.esc(t('settings.clean'))}</div>
        <button type="button" class="btn ghost" data-action="settings.reset">${U.icon('refresh')}${U.esc(t('common.reset'))}</button>
        <button type="button" class="btn primary lg" data-action="settings.save" data-focus="settings-save">${U.icon('save')}${U.esc(t('settings.save'))}</button>
      </div>`;
  },

  actions: {
    'settings.save': async (ctx, el) => {
      const form = document.getElementById('settings-form'); if (!form) return;
      const min = Number(val(form, 'f-memoryMinMb')), max = Number(val(form, 'f-memoryMaxMb')), threads = Number(val(form, 'f-downloadThreads'));
      if (!Number.isFinite(min) || min < 128 || !Number.isFinite(max) || max < 256) { ctx.toast('warning', t('settings.badMemory')); return; }
      if (min > max) { ctx.toast('warning', t('inst.memoryOrder')); return; }
      if (!Number.isInteger(threads) || threads < 1 || threads > 32) { ctx.toast('warning', t('settings.badThreads')); return; }
      const microsoftClientId = String(val(form, 'f-msClientId') || '').trim();
      if (microsoftClientId && !/^[\da-f]{8}-(?:[\da-f]{4}-){3}[\da-f]{12}$/i.test(microsoftClientId)) {
        ctx.toast('warning', `${t('settings.msClientId')}: xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx`);
        return;
      }
      const patch = {
        microsoftClientId,
        memoryMinMb: Math.round(min), memoryMaxMb: Math.round(max), autoMemory: !!val(form, 'f-autoMemory'),
        javaPath: String(val(form, 'f-javaPath') || '').trim(), javaWindow: val(form, 'f-javaWindow') === 'java' ? 'java' : 'javaw',
        jvmArgs: String(val(form, 'f-jvmArgs') || ''), gameArgs: String(val(form, 'f-gameArgs') || ''),
        downloadMirror: val(form, 'f-downloadMirror') === 'official' ? 'official' : 'bmclapi', downloadThreads: threads,
        smtcEnabled: !!val(form, 'f-smtcEnabled'), checkUpdatesOnStart: !!val(form, 'f-checkUpdatesOnStart'),
        showSnapshots: !!val(form, 'f-showSnapshots'), closeToTray: !!val(form, 'f-closeToTray'),
      };
      el.disabled = true;
      try {
        await ctx.persistSettings(patch, { rerender: true });
        if (state.ui.settings) state.ui.settings.dirty = false;
        ctx.toast('success', t('toast.settingsSaved'));
      } catch (err) { el.disabled = false; if (!err?.__toasted) ctx.toast('error', err?.message || String(err)); }
    },
    'settings.reset': (ctx) => { ctx.rerender(); ctx.toast('info', t('toast.formReset')); },
    'settings.browseJava': async (ctx) => {
      try { const res = await api.call('dialog.openFile', { kind: 'java' }); if (res && !res.cancelled && res.path) { const inp = document.getElementById('set-java-path'); if (inp) { inp.value = res.path; inp.focus(); } markDirtyDom(); } }
      catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'settings.useJava': (ctx, el) => {
      const inp = document.getElementById('set-java-path'); if (!inp) return; inp.value = el.dataset.path || '';
      document.querySelectorAll('[data-java-row]').forEach((row) => row.classList.toggle('selected', row.dataset.path === el.dataset.path));
      markDirtyDom(); inp.focus();
    },
    'settings.autoJava': (ctx) => { const inp = document.getElementById('set-java-path'); if (inp) { inp.value = ''; inp.focus(); } document.querySelectorAll('[data-java-row]').forEach((row) => row.classList.remove('selected')); markDirtyDom(); },
    'settings.toggleCF': (ctx, el) => { const inp = document.getElementById('set-cf-key'); if (!inp) return; const show = inp.type === 'password'; inp.type = show ? 'text' : 'password'; el.innerHTML = U.icon(show ? 'eye-off' : 'eye'); el.classList.toggle('active', show); el.title = show ? t('settings.hideKey') : t('settings.showKey'); },
    'settings.openFolder': async (ctx, el) => { try { await api.call('app.openFolder', { kind: el.dataset.kind || 'data' }); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
    'settings.copyPath': async (ctx, el) => { try { await api.call('system.clipboardWrite', { text: el.dataset.path || '' }); ctx.toast('success', t('toast.copied')); } catch (err) { ctx.toast('error', err?.message || String(err)); } },
  },

  inputs: { 'settings.dirty': () => markDirtyDom() },
  changes: { 'settings.dirty': () => markDirtyDom() },
};

export default PAGE;
