import Foundation

/// Script and page the viewer supplies itself. Remote pages come from the host unchanged.
enum Pages {
    static let startHost = "viewer.peerseat.invalid" // never resolved; the page is loaded from memory

    /// Runs before the remote page's own scripts. Tells the window when the remote screen has the
    /// keyboard, replays captured keys on it, and maps web full screen to the real window.
    static let bridge = #"""
    (() => {
      if (window.top !== window) return;
      const host = window.webkit.messageHandlers.peerseat;
      const target = () => {
        const stage = document.getElementById('stage');
        if (!stage || !document.hasFocus()) return null;
        const active = document.activeElement;
        if (active && stage.contains(active)) return active;
        if (active && active !== document.body && active !== document.documentElement) return null;
        const connection = document.getElementById('connection');
        if (document.getElementById('panel')?.open || (connection && !connection.hidden)) return null;
        return stage;
      };
      let sent;
      const sync = () => {
        const on = Boolean(target());
        if (on !== sent) host.postMessage(on ? 'capture:1' : 'capture:0');
        sent = on;
      };
      for (const type of ['focusin', 'focusout', 'click']) document.addEventListener(type, () => setTimeout(sync), true);
      for (const type of ['focus', 'blur']) window.addEventListener(type, () => setTimeout(sync));
      setInterval(sync, 250);
      document.addEventListener('pointerdown', (e) => {
        if (e.isTrusted && document.getElementById('stage')?.contains(e.target)) host.postMessage('resume');
      }, true);

      // While system keys stay on this computer, Command/Win or Alt may belong to a local shortcut whose other
      // key never gets here. Sent alone it would open the remote Start menu, so it waits for that key.
      let local = false;
      const waiting = new Map();
      const hold = (e) => {
        if (!local || !e.isTrusted) return;
        if (/^(Meta|Alt)(Left|Right)$/.test(e.code)) {
          const down = e.type === 'keydown';
          if (down ? e.repeat && !waiting.has(e.code) : !waiting.delete(e.code)) return; // already sent
          if (down) waiting.set(e.code, e);
          e.preventDefault();
          e.stopImmediatePropagation();
        } else if (e.type === 'keydown' && waiting.size) {
          const held = [...waiting.values()];
          waiting.clear();
          for (const { key, code, location, shiftKey, ctrlKey, altKey, metaKey } of held) {
            target()?.dispatchEvent(new KeyboardEvent('keydown', { key, code, location, shiftKey, ctrlKey, altKey, metaKey,
              bubbles: true, cancelable: true, composed: true }));
          }
        }
      };
      for (const type of ['keydown', 'keyup']) window.addEventListener(type, hold, true);
      window.addEventListener('blur', () => waiting.clear());

      // WebKit may call this window a standalone app, for which the page hides its full screen button.
      const matchMedia = window.matchMedia.bind(window);
      window.matchMedia = (query) => matchMedia(String(query).includes('display-mode') ? 'not all' : query);

      // WebKit's own full screen leaves on Esc, which belongs to the remote device.
      let full = null, wanted = null;
      const define = (object, name, descriptor) => Object.defineProperty(object, name, { configurable: true, ...descriptor });
      define(Document.prototype, 'fullscreenEnabled', { get: () => true });
      define(Document.prototype, 'fullscreenElement', { get: () => full });
      define(Element.prototype, 'requestFullscreen', { value() { wanted = this; host.postMessage('fullscreen:1'); return Promise.resolve(); } });
      define(Document.prototype, 'exitFullscreen', { value() { host.postMessage('fullscreen:0'); return Promise.resolve(); } });

      let notice, noticeTimer;
      const showNotice = (text) => {
        if (!notice?.isConnected) {
          notice = document.createElement('div');
          notice.setAttribute('role', 'status');
          Object.assign(notice.style, { position: 'absolute', left: '50%', bottom: '12%', transform: 'translateX(-50%)',
            zIndex: '2147483647', padding: '10px 18px', borderRadius: '10px', background: 'rgba(20,20,24,.88)', color: '#fff',
            font: '14px/1.4 -apple-system, sans-serif', textAlign: 'center', whiteSpace: 'pre-line', maxWidth: '80%',
            border: '1px solid rgba(255,255,255,.25)', pointerEvents: 'none' });
          (document.getElementById('viewer') || document.body).append(notice);
        }
        notice.textContent = text;
        notice.hidden = false;
        clearTimeout(noticeTimer);
        noticeTimer = setTimeout(() => { notice.hidden = true; }, 3500);
      };

      define(window, '__peerseatViewer', { value: (data) => {
        if (data.t === 'notice') return showNotice(data.text);
        if (data.t === 'local') {
          local = data.on;
          return waiting.clear();
        }
        if (data.t === 'release') return void window.dispatchEvent(new Event('blur'));
        if (data.t === 'fullscreen') {
          full = data.on ? wanted || document.getElementById('viewer') || document.documentElement : null;
          return void document.dispatchEvent(new Event('fullscreenchange'));
        }
        const node = data.t === 'key' && target();
        if (!node) return;
        const { code, mods, down, repeat, caps } = data;
        node.dispatchEvent(new KeyboardEvent(down ? 'keydown' : 'keyup', {
          code, repeat, bubbles: true, cancelable: true, composed: true,
          key: code === 'Space' ? ' ' : /^(Key|Digit)/.test(code) ? code.slice(-1).toLowerCase() : code,
          location: code.startsWith('Numpad') ? 3 : 0,
          shiftKey: Boolean(mods & 1), ctrlKey: Boolean(mods & 2),
          altKey: Boolean(mods & 4), metaKey: Boolean(mods & 8), modifierCapsLock: caps,
        }));
      } });
    })();
    """#

    /// `address` fills the field; `error` says why the viewer came back here.
    static func start(address: String, error: String?) -> String {
        func js(_ text: String) -> String {
            let data = (try? JSONEncoder().encode(text)) ?? Data("\"\"".utf8)
            return String(decoding: data, as: UTF8.self).replacingOccurrences(of: "<", with: "\\u003c")
        }
        return """
        <!doctype html><meta charset="utf-8"><title>PeerSeat Viewer</title>
        <style>
          :root { color-scheme: light dark; font: 15px/1.5 -apple-system, sans-serif }
          body { max-width: 32rem; margin: 18vh auto 0; padding: 0 1.5rem }
          h1 { font-size: 1.4rem; margin: 0 0 1rem } form { display: flex; gap: .5rem }
          input { flex: 1; min-width: 0; font: inherit; padding: .5rem .7rem } button { font: inherit; padding: .5rem 1rem }
          p { opacity: .8 } #error { color: #d9453b; opacity: 1; min-height: 1.5em }
        </style>
        <h1>\(Str.title.text)</h1>
        <form><input id="address" aria-label="\(Str.title.text)" aria-describedby="error" autofocus spellcheck="false" autocorrect="off" autocapitalize="off" placeholder="my-pc.example.ts.net"><button>\(Str.connect.text)</button></form>
        <p id="error" role="alert"></p><p>\(Str.help.text)</p>
        <script>
          const $ = (id) => document.getElementById(id);
          $('address').value = \(js(address)); $('address').select();
          $('error').textContent = \(js(error ?? ""));
          document.querySelector('form').onsubmit = (e) => {
            e.preventDefault(); $('error').textContent = '';
            window.webkit.messageHandlers.peerseat.postMessage('open:' + $('address').value);
          };
        </script>
        """
    }
}
