// Appearance — background gallery, live glass/effects preview, theme, accent,
// layout, language and the BGM player / playlist management.
import { api } from '../api.js';
import { state } from '../store.js';
import { t, LANGS } from '../i18n.js';
import * as U from '../ui.js';
import { musicBridgeHtml, musicBridgeActions, musicBridgeInputs, musicBridgeChanges } from '../music-bridge.js';

const PRESETS = ['voxel-dawn', 'voxel-falls', 'voxel-pines', 'voxel-night', 'aurora', 'sakura', 'ocean', 'dusk', 'forest', 'galaxy', 'dawn'];
const THEMES = {
  dark: ['#142136', '#a1b1d1'], light: ['#f5f7fd', '#83a4cd'], system: ['#1c293c', '#edf5ff'],
  fresh: ['#dafff1', '#4cb794'], cyberpunk: ['#14032e', '#ff38c5'], blossom: ['#47283d', '#ffb0ba'],
};
const ACCENTS = ['#62e3c5', '#7ec8f5', '#f3c98b', '#f39bb2', '#a9a2f5', '#62dba0', '#f58f6b', '#e7e9f2'];

function galleryEntries() {
  const fromBoot = state.boot.backgrounds || [];
  const out = [];
  for (const id of PRESETS) {
    const hit = fromBoot.find((b) => b.kind === 'preset' && b.id === id);
    out.push({ id, kind: 'preset', name: hit?.name || t('bg.' + id), url: hit?.url || `assets/backgrounds/${id}.svg`, preview: hit?.preview || hit?.url || `assets/backgrounds/${id}.svg` });
  }
  for (const b of fromBoot) {
    if (b.kind === 'custom' && !out.some((x) => x.kind === 'custom' && x.id === b.id)) out.push({ id: b.id, kind: 'custom', name: b.name || b.id, url: b.url, preview: b.preview || b.url });
    if (b.kind === 'preset' && !PRESETS.includes(b.id) && !out.some((x) => x.id === b.id)) out.push({ id: b.id, kind: 'preset', name: b.name || b.id, url: b.url, preview: b.preview || b.url });
  }
  return out;
}

function isCurrentBackground(s, e) {
  if (s.backgroundType === 'custom') return e.kind === 'custom' && e.id === s.backgroundFile;
  return e.kind === 'preset' && e.id === s.backgroundPreset;
}

const SLIDERS = [
  { key: 'backgroundBlur', min: 0, max: 24, unit: 'px' },
  { key: 'backgroundDim', min: 0, max: 80, unit: '%' },
  { key: 'glassOpacity', min: 20, max: 90, unit: '%' },
  { key: 'glassBlur', min: 0, max: 40, unit: 'px' },
];

function sliderRow(s, def) {
  const val = Number(s[def.key] ?? 0);
  const pct = Math.max(0, Math.min(100, ((val - def.min) / (def.max - def.min)) * 100));
  return `<div class="range-row">
    <span class="rr-label">${U.esc(t('appear.' + def.key))}</span><span class="rr-val" data-slider-val="${def.key}">${val}${def.unit}</span>
    <input type="range" min="${def.min}" max="${def.max}" step="1" value="${val}" style="--val:${pct}%" data-focus="appearance-${def.key}" data-input="appearance.slider" data-key="${def.key}" data-unit="${def.unit}" data-min="${def.min}" data-max="${def.max}" aria-label="${U.esc(t('appear.' + def.key))}">
  </div>`;
}

const PAGE = {
  title: 'nav.appearance', icon: 'palette',

  render(ctx) {
    const s = state.settings;
    const lang = state.lang;
    const entries = galleryEntries();
    const bgUrl = ctx.backgroundUrlFor(s);
    const themeItems = Object.entries(THEMES).map(([value, [base, trim]]) =>
      `<button type="button" class="theme-choice" data-action="appearance.theme" data-value="${value}" aria-pressed="${s.theme === value}"><span style="--sample:${base};--trim:${trim}"></span>${U.esc(t('appear.theme.' + value))}</button>`).join('');
    const layoutItems = [{ value: 'sidebar', label: t('appear.layout.sidebar'), icon: 'sidebar' }, { value: 'rail', label: t('appear.layout.rail'), icon: 'rail' }, { value: 'top', label: t('appear.layout.top'), icon: 'top' }];
    const densityItems = [{ value: 'comfortable', label: t('appear.density.comfortable') }, { value: 'compact', label: t('appear.density.compact') }];
    const tracks = state.boot.musicTracks || [];
    const tr = tracks.find((x) => x.id === settingsTrack()) || null;
    const volPct = Math.round(U.clamp(Number(s.musicVolume ?? 0.7), 0, 1) * 100);
    const playing = !!state.audio.playing;

    const tiles = entries.map((e) => `<button type="button" class="bg-tile ${isCurrentBackground(s, e) ? 'active' : ''}" data-action="appearance.bg" data-kind="${U.esc(e.kind)}" data-id="${U.esc(e.id)}" title="${U.esc(e.name)}">
        <img src="${U.esc(e.preview || e.url)}" alt="${U.esc(e.name)}" loading="lazy">
        <span class="bt-label"><span class="ellipsis">${U.esc(e.kind === 'preset' && PRESETS.includes(e.id) ? t('bg.' + e.id) : e.name)}</span>${e.kind === 'custom' ? `<span class="badge">${U.esc(t('appear.customBadge'))}</span>` : ''}</span>
        <span class="bt-check">${U.icon('check')}</span>
      </button>`).join('') + `<button type="button" class="bg-tile add-tile" data-action="appearance.chooseBg">${U.icon('plus')}<span>${U.esc(t('appear.chooseBg'))}</span></button>`;

    const swatches = ACCENTS.map((c) => `<button type="button" class="swatch ${s.accent?.toLowerCase() === c.toLowerCase() ? 'active' : ''}" style="--sw:${c}" data-action="appearance.accent" data-color="${c}" title="${c}" aria-label="${c}"></button>`).join('');

    const trackRows = tracks.length ? tracks.map((x) => `<div class="track-row ${tr && x.id === tr.id ? 'active' : ''}" data-action="bgm.pick" data-id="${U.esc(x.id)}" role="button" tabindex="0" data-track-id="${U.esc(x.id)}">
        <span class="tr-ico">${U.icon(tr && x.id === tr.id && state.audio.playing ? 'pause' : 'music')}</span>
        <span class="tr-name">${U.esc(x.name)}</span>
        ${x.builtin ? `<span class="badge accent">${U.esc(t('bgm.builtin'))}</span>` : `<span class="badge gold">${U.esc(t('bgm.custom'))}</span>`}
        <span class="tr-dur">${x.duration ? U.fmtClock(x.duration) : (x.builtin && x.id === 'builtin:daybreak' ? '00:48' : '')}</span>
        ${x.builtin ? '' : `<button type="button" class="icon-btn sm danger" data-action="appearance.removeTrack" data-id="${U.esc(x.id)}" title="${U.esc(t('bgm.remove'))}" aria-label="${U.esc(t('bgm.remove'))}">${U.icon('trash')}</button>`}
      </div>`).join('') : `<div class="rel-empty-group">${U.esc(t('bgm.noTracks'))}</div>`;

    return `${U.pageHead(t('appear.eyebrow'), t('appear.title'), t('appear.sub'), `<button class="btn" data-action="appearance.chooseBg">${U.icon('image')}${U.esc(t('appear.chooseBg'))}</button>`)}
      <div class="card pad mb-16">
        <div class="row between gap-8 wrap"><div><div class="card-title">${U.icon('image')}${U.esc(t('appear.galleryTitle'))} <span class="badge">${entries.length}</span></div><div class="card-desc">${U.esc(t('appear.galleryDesc'))}</div></div><span class="badge green">${U.icon('check')}${U.esc(t('appear.autoSave'))}</span></div>
        <div class="bg-gallery mt-16">${tiles}</div>
      </div>
      <div class="appear-cols">
        <div class="appear-col">
          <div class="card pad">
            <div class="card-title">${U.icon('sliders')}${U.esc(t('appear.effectsTitle'))}</div>
            <div class="card-desc">${U.esc(t('appear.effectsDesc'))}</div>
            <div class="preview-stage mt-16" style="background-image:url('${U.esc(bgUrl)}')">
              <div class="ps-veil"></div>
              <div class="ps-card"><span class="emoji-av sm" style="background:rgba(var(--accent-rgb),.2)">${U.icon('sparkles')}</span><div><div class="ps-title">${U.esc(t('appear.previewTitle'))}</div><div class="ps-sub">${U.esc(t('appear.previewSub'))}</div></div><span class="btn sm primary" style="pointer-events:none">${U.icon('play')}${U.esc(t('home.launch'))}</span></div>
            </div>
            <div class="mt-12">${SLIDERS.map((def) => sliderRow(s, def)).join('')}</div>
            <div class="hint mt-8">${U.esc(t('appear.effectsHint'))}</div>
          </div>
          <div class="card pad">
            <div class="card-title">${U.icon('palette')}${U.esc(t('appear.themeTitle'))}</div>
            <div class="card-desc">${U.esc(t('appear.themeDesc'))}</div>
            <div class="option-block"><span class="label">${U.esc(t('appear.themeMode'))}</span><div class="theme-grid">${themeItems}</div></div>
            <div class="option-block"><span class="label">${U.esc(t('appear.accent'))}</span>
              <div class="color-row">${swatches}<label class="swatch-custom">${U.icon('palette')}<input type="color" value="${U.esc(/^#[0-9a-f]{6}$/i.test(s.accent || '') ? s.accent : '#62e3c5')}" data-focus="appearance-accent-custom" data-input="appearance.accentCustom" aria-label="${U.esc(t('appear.accentCustom'))}">${U.esc(t('appear.accentCustom'))}</label></div>
              <div class="hint">${U.esc(t('appear.accentHint'))}</div>
            </div>
          </div>
        </div>
        <div class="appear-col">
          <div class="card pad">
            <div class="card-title">${U.icon('monitor')}${U.esc(t('appear.layoutTitle'))}</div>
            <div class="card-desc">${U.esc(t('appear.layoutDesc'))}</div>
            <div class="option-block"><span class="label">${U.esc(t('appear.layoutMode'))}</span>${U.segmented(layoutItems, s.layout, 'appearance.layout', { small: false })}</div>
            <div class="option-block"><span class="label">${U.esc(t('appear.densityMode'))}</span>${U.segmented(densityItems, s.density, 'appearance.density', { small: false })}</div>
            <div class="setting-line mt-12"><div><div class="sl-label">${U.esc(t('appear.animations'))}</div><div class="sl-desc">${U.esc(t('appear.animationsDesc'))}</div></div><label class="switch"><input type="checkbox" data-change="appearance.animations" ${s.animations !== false ? 'checked' : ''} aria-label="${U.esc(t('appear.animations'))}"></label></div>
          </div>
          <div class="card pad">
            <div class="card-title">${U.icon('globe')}${U.esc(t('appear.languageTitle'))}</div>
            <div class="card-desc">${U.esc(t('appear.languageDesc'))}</div>
            <div class="option-block"><select class="select" data-change="appearance.language" data-focus="appearance-language" aria-label="${U.esc(t('appear.language'))}">${(LANGS || []).map((l) => `<option value="${U.esc(l.code || l)}" ${(s.language || 'zh-CN') === (l.code || l) ? 'selected' : ''}>${U.esc(l.name || l)}</option>`).join('')}</select></div>
            <div class="hint mt-8">${U.esc(t('appear.languageHint'))}</div>
          </div>
          <div class="card pad">
            <div class="row between gap-8 wrap"><div class="card-title">${U.icon('music')}${U.esc(t('bgm.settingsTitle'))}</div><label class="switch" title="${U.esc(t('bgm.enable'))}"><input type="checkbox" data-change="appearance.musicEnabled" ${s.musicEnabled ? 'checked' : ''} aria-label="${U.esc(t('bgm.enable'))}"></label></div>
            <div class="card-desc">${U.esc(t('bgm.settingsDesc'))}</div>
            <div class="bgm-big">
              <span class="bgm-cover ${playing ? 'playing' : ''}" data-bgm-cover>${U.icon('disc')}</span>
              <div class="bb-meta"><div class="bb-title" data-bgm-title>${U.esc(tr?.name || t('bgm.noTrack'))}</div><div class="bb-sub"><span data-bgm-sub>${U.esc(playing ? t('bgm.playingNow') : t('bgm.nowPlaying'))}</span> · <span data-bgm-clock>${U.fmtClock(state.audio.currentTime)} / ${U.fmtClock(state.audio.duration)}</span></div></div>
              <div class="bb-controls"><button class="bgm-btn" data-action="bgm.prev" title="${U.esc(t('bgm.prev'))}" aria-label="${U.esc(t('bgm.prev'))}">${U.icon('skip-back')}</button><button class="bgm-btn main" data-action="bgm.toggle" data-bgm-main title="${U.esc(playing ? t('bgm.pause') : t('bgm.play'))}" aria-label="${U.esc(t('bgm.play'))}">${U.icon(playing ? 'pause' : 'play')}</button><button class="bgm-btn" data-action="bgm.next" title="${U.esc(t('bgm.next'))}" aria-label="${U.esc(t('bgm.next'))}">${U.icon('skip-forward')}</button></div>
            </div>
            <div class="bgm-vol mt-12" style="color:var(--text-2)">${U.icon('volume')}<input type="range" min="0" max="100" step="1" value="${volPct}" style="--val:${volPct}%" data-focus="bgm-vol-page" data-input="bgm.volume" aria-label="${U.esc(t('bgm.volume'))}"><span class="tiny faint num" data-bgm-vol-label>${volPct}%</span><span class="badge">${volPct}%</span></div>
            <div class="option-block"><span class="label">${U.esc(t('bgm.tracks'))} <span class="badge">${tracks.length}</span></span><div class="track-list" data-bgm-tracks>${trackRows}</div></div>
            <div class="row gap-8 mt-12 wrap"><button class="btn sm soft" data-action="appearance.chooseMusic">${U.icon('plus')}${U.esc(t('bgm.chooseMusic'))}</button><span class="hint">${U.esc(t('bgm.formats'))}</span></div>
            <div class="meta-line mt-12">${U.icon('monitor')}<span>${U.esc(t('bgm.smtc'))}</span><span class="badge ${state.smtc.enabled ? 'green' : ''}">${U.esc(state.smtc.enabled ? t('bgm.smtcOn') : t('bgm.smtcOff'))}</span></div>
          </div>
        </div>
      </div>
      ${musicBridgeHtml()}
      <div class="hint mt-16 center">${U.esc(t('appear.footerNote'))}</div>`;
  },

  actions: {
    ...musicBridgeActions,
    'appearance.bg': async (ctx, el) => {
      const kind = el.dataset.kind === 'custom' ? 'custom' : 'preset'; const id = el.dataset.id || '';
      const patch = kind === 'custom' ? { backgroundType: 'custom', backgroundFile: id } : { backgroundType: 'preset', backgroundPreset: id };
      await ctx.persistSettings(patch, { rerender: true });
    },
    'appearance.chooseBg': async (ctx) => {
      try {
        const res = await api.call('settings.chooseBackground', {});
        if (!res || res.cancelled) return;
        ctx.applySettingsResult(res); ctx.rerender();
        ctx.toast('success', t('toast.backgroundChosen'));
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'appearance.theme': async (ctx, el) => { const v = el.dataset.value; if (!Object.hasOwn(THEMES, v) || state.settings.theme === v) return; await ctx.persistSettings({ theme: v }, { rerender: true }); },
    'appearance.accent': async (ctx, el) => { const c = el.dataset.color || ''; await ctx.persistSettings({ accent: c }, { rerender: true }); },
    'appearance.layout': async (ctx, el) => { const v = el.dataset.value; if (!['sidebar', 'rail', 'top'].includes(v) || state.settings.layout === v) return; await ctx.persistSettings({ layout: v }, { rerender: true }); },
    'appearance.density': async (ctx, el) => { const v = el.dataset.value; if (!['comfortable', 'compact'].includes(v)) return; if (state.settings.density === v) return; await ctx.persistSettings({ density: v }, { rerender: true }); },
    'appearance.chooseMusic': async (ctx) => {
      try {
        const res = await api.call('settings.chooseMusic', {});
        if (!res || res.cancelled) return;
        ctx.applySettingsResult(res);
        if (state.settings.musicEnabled) ctx.playAudio();
        ctx.rerender(); ctx.toast('success', t('toast.musicAdded'));
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
    'appearance.removeTrack': async (ctx, el) => {
      const id = el.dataset.id; const tr = (state.boot.musicTracks || []).find((x) => x.id === id); if (!tr) return;
      const ok = await ctx.confirm({ title: t('bgm.removeTitle'), message: t('bgm.removeMsg', { name: tr.name }), confirmLabel: t('bgm.remove'), danger: true, icon: 'trash' });
      if (!ok) return;
      try {
        const res = await api.call('settings.removeMusic', { id });
        ctx.applySettingsResult(res);
        if (state.settings.musicEnabled) ctx.playAudio();
        ctx.rerender(); ctx.toast('success', t('toast.musicRemoved', { name: tr.name }));
      } catch (err) { ctx.toast('error', err?.message || String(err)); }
    },
  },

  inputs: {
    ...musicBridgeInputs,
    'appearance.slider': (ctx, el) => {
      const key = el.dataset.key; if (!key) return;
      const val = Number(el.value); if (!Number.isFinite(val)) return;
      const min = Number(el.dataset.min), max = Number(el.dataset.max), unit = el.dataset.unit || '';
      state.settings[key] = val; if (state.boot.settings) state.boot.settings[key] = val;
      const label = document.querySelector(`[data-slider-val="${key}"]`); if (label) label.textContent = `${val}${unit}`;
      el.style.setProperty('--val', `${((val - min) / (max - min)) * 100}%`);
      ctx.applyAppearance();
      ctx.queueSettingsPatch({ [key]: val }, { delay: 280 });
    },
    'appearance.accentCustom': (ctx, el) => {
      const c = String(el.value || '').toLowerCase(); if (!/^#[0-9a-f]{6}$/.test(c)) return;
      state.settings.accent = c; if (state.boot.settings) state.boot.settings.accent = c;
      ctx.applyAppearance();
      ctx.queueSettingsPatch({ accent: c }, { delay: 280 });
    },
  },

  changes: {
    ...musicBridgeChanges,
    'appearance.animations': async (ctx, el) => { await ctx.persistSettings({ animations: !!el.checked }, { rerender: true }); },
    'appearance.language': async (ctx, el) => { const v = el.value; if (!(LANGS || []).some((l) => (l.code || l) === v)) return; await ctx.persistSettings({ language: v }, { rerender: true }); ctx.toast('success', t('toast.languageChanged')); },
    'appearance.musicEnabled': async (ctx, el) => { await ctx.persistSettings({ musicEnabled: !!el.checked }, { rerender: true }); },
  },
};

function settingsTrack() { return state.settings.musicTrack; }

export default PAGE;
