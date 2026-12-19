// Central mutable state. Pages read from it during render and mutate their own
// `state.ui.<page>` slice. Rendering is driven explicitly by app.js so typing
// never triggers an accidental full page rebuild.

export const state = {
  hasHost: false,
  ready: false,
  boot: {
    settings: {},
    instances: [],
    accounts: [],
    activeInstanceId: '',
    activeAccountId: '',
    favorites: [],
    friends: [],
    tasks: [],
    javas: [],
    system: {},
    manifest: {},
    backgrounds: [],
    musicTracks: [],
    availableLoaders: [],
  },
  settings: {},
  lang: 'zh-CN',
  route: 'home',
  prevRoute: '',
  params: {},
  layer: null,          // { name, data }
  tasksOpen: false,
  toasts: [],
  ui: {},               // per-page UI state (filters, form drafts, loading flags …)
  knownResources: {},   // key -> Resource (for favourites / home recommendations)
  logs: {},             // instanceId -> last game.log lines
  logsRev: 0,
  audio: { ready: false, playing: false, currentTime: 0, duration: 0, volume: 0.7, trackId: '', error: '' },
  smtc: { ok: false, enabled: false },
  maximized: false,
  pendingConfirm: null,
  lastExit: null,       // { instanceId, code, abnormal, diagnosis, at }
  recents: [],          // recently visited routes (for the command palette)
};

/** UI slice accessor: guarantees an object exists for the given page key. */
export function ui(page, initial = {}) {
  if (!state.ui[page]) state.ui[page] = { ...initial };
  return state.ui[page];
}

export function bootSettingsDefaults(s = {}) {
  return {
    theme: 'dark', language: 'zh-CN', accent: '#62e3c5',
    backgroundType: 'preset', backgroundPreset: 'aurora', backgroundFile: '',
    backgroundBlur: 0, backgroundDim: 46, glassOpacity: 56, glassBlur: 18,
    layout: 'sidebar', density: 'comfortable', animations: true,
    musicEnabled: true, musicVolume: 0.7, musicTrack: 'builtin:daybreak',
    memoryMinMb: 512, memoryMaxMb: 4096, autoMemory: true, javaPath: '', javaWindow: 'javaw',
    jvmArgs: '', gameArgs: '', downloadMirror: 'bmclapi', downloadThreads: 8,
    curseforgeApiKey: '', curseforgeApiBase: '', microsoftClientId: '',
    smtcEnabled: true, checkUpdatesOnStart: true, showSnapshots: false, closeToTray: true,
    ...s,
  };
}

export function normalizeInstance(raw = {}) {
  return {
    id: '', name: '', versionId: '', versionType: 'release',
    loader: { type: 'vanilla', version: '' }, loaderVersionId: '',
    gameDir: '', createdAt: '', updatedAt: '', lastPlayed: '',
    favorite: false, category: '', tags: [], icon: '📦', locked: false,
    memoryMinMb: null, memoryMaxMb: null, javaPath: '', javaWindow: '',
    jvmArgs: '', gameArgs: '', replacements: {},
    authProfileId: '', authLocked: false, quickJoin: '',
    installing: false, playing: false, modCount: 0, enabledModCount: 0,
    ...raw,
    loader: { type: 'vanilla', version: '', ...(raw.loader || {}) },
    tags: Array.isArray(raw.tags) ? raw.tags : [],
    replacements: raw.replacements && typeof raw.replacements === 'object' ? raw.replacements : {},
  };
}
