// i18n runtime. Dictionaries live in ./i18n/<locale>.js.
// Lookup order: current locale → en-US → zh-CN → key itself.
import zhCN from './i18n/zh-CN.js';
import enUS from './i18n/en-US.js';
import zhTW from './i18n/zh-TW.js';
import jaJP from './i18n/ja-JP.js';

export const LANGS = [
  { code: 'zh-CN', name: '简体中文' },
  { code: 'en-US', name: 'English' },
  { code: 'zh-TW', name: '繁體中文' },
  { code: 'ja-JP', name: '日本語' },
];

export const DICTS = { 'zh-CN': zhCN, 'en-US': enUS, 'zh-TW': zhTW, 'ja-JP': jaJP };

let current = 'zh-CN';

export function setLang(lang) {
  current = DICTS[lang] ? lang : 'zh-CN';
  try { document.documentElement.lang = current; } catch { /* non-DOM environment */ }
}

export function getLang() { return current; }

export function hasKey(lang, key) { return !!(DICTS[lang] && Object.prototype.hasOwnProperty.call(DICTS[lang], key)); }

export function t(key, vars) {
  let s;
  const k = String(key);
  if (DICTS[current] && Object.prototype.hasOwnProperty.call(DICTS[current], k)) s = DICTS[current][k];
  else if (Object.prototype.hasOwnProperty.call(enUS, k)) s = enUS[k];
  else if (Object.prototype.hasOwnProperty.call(zhCN, k)) s = zhCN[k];
  else s = k;
  if (typeof s !== 'string') return k;
  if (vars) s = s.replace(/\{(\w+)\}/g, (m, name) => (vars[name] != null ? String(vars[name]) : m));
  return s;
}
