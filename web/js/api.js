// Bridge wrapper around window.chrome.webview. All calls go through here so the
// rest of the UI never touches the host transport directly.

export class ApiError extends Error {
  constructor(error, fallbackMessage = 'Request failed') {
    const src = error && typeof error === 'object' ? error : {};
    super(src.message || (typeof error === 'string' ? error : fallbackMessage));
    this.name = 'ApiError';
    this.code = src.code || 'UNKNOWN';
    this.details = src.details || null;
    this.raw = src;
  }
}

class BridgeApi {
  constructor() {
    this.pending = new Map();
    this.listeners = new Map();
    this.seq = 0;
    this.hasHost = false;
    this.hostVersion = '';
    this.attach();
  }

  attach() {
    try {
      const webview = typeof window !== 'undefined' ? window.chrome?.webview : null;
      if (!webview || typeof webview.postMessage !== 'function') return;
      this.hasHost = true;
      webview.addEventListener('message', (event) => this.onMessage(event?.data));
    } catch (err) {
      // Accessing window.chrome.webview can throw in exotic environments.
      this.hasHost = false;
      console.warn('[api] webview detection failed', err);
    }
  }

  onMessage(raw) {
    let msg = raw;
    if (typeof msg === 'string') {
      try { msg = JSON.parse(msg); } catch { return; }
    }
    if (!msg || typeof msg !== 'object') return;
    if (msg.id != null && this.pending.has(msg.id)) {
      const entry = this.pending.get(msg.id);
      this.pending.delete(msg.id);
      if (msg.ok === true || (msg.ok === undefined && !msg.error)) entry.resolve(msg.data);
      else entry.reject(new ApiError(msg.error, `${entry.method} failed`));
      return;
    }
    if (typeof msg.event === 'string') this.emit(msg.event, msg.data);
  }

  /** Send a contract request. Always resolves with the `data` payload. */
  call(method, params = {}) {
    if (!this.hasHost) {
      return Promise.reject(new ApiError({ code: 'NO_HOST', message: 'The launcher host is not connected.' }));
    }
    const id = `js-${Date.now().toString(36)}-${++this.seq}`;
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject, method });
      try {
        window.chrome.webview.postMessage(JSON.stringify({ id, method, params: params || {} }));
      } catch (err) {
        this.pending.delete(id);
        reject(new ApiError({ code: 'POST_FAILED', message: String(err?.message || err) }));
      }
    });
  }

  /**
   * Publishes now-playing state to the host's Windows SMTC integration.
   * Optional capability: transports without support (or older hosts) are ignored.
   */
  mediaSmtcUpdate(payload) {
    if (!this.hasHost) return Promise.resolve(null);
    try {
      return this.call('media.smtcUpdate', payload || {}).catch(() => null);
    } catch {
      return Promise.resolve(null);
    }
  }

  on(event, handler) {
    if (!this.listeners.has(event)) this.listeners.set(event, new Set());
    this.listeners.get(event).add(handler);
    return () => this.listeners.get(event)?.delete(handler);
  }

  emit(event, data) {
    const set = this.listeners.get(event);
    if (!set) return;
    for (const fn of [...set]) {
      try { fn(data); } catch (err) { console.error(`[api] listener for ${event} failed`, err); }
    }
  }
}

export const api = new BridgeApi();
export default api;
