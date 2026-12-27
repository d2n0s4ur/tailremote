// Script and pages the viewer supplies itself. Remote pages come from the host unchanged.
#pragma once

namespace viewer {

// Runs before the remote page's own scripts. Tells the window when the remote screen has the
// keyboard, and replays captured keys as ordinary keyboard events on it.
inline constexpr wchar_t kBridge[] = LR"JS((() => {
  if (window.top !== window || !window.chrome?.webview) return;
  const host = window.chrome.webview;
  // The viewer captures system keys itself; the browser's own keyboard lock would compete with it.
  try { Object.defineProperty(navigator, 'keyboard', { value: undefined }); } catch {}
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
  for (const type of ['focusin', 'focusout', 'click']) {
    document.addEventListener(type, () => setTimeout(sync), true);
  }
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

  let notice, noticeTimer;
  const showNotice = (text) => {
    // Inside #viewer, because only its children are visible in full screen.
    if (!notice?.isConnected) {
      notice = document.createElement('div');
      notice.setAttribute('role', 'status');
      Object.assign(notice.style, { position: 'absolute', left: '50%', bottom: '12%', transform: 'translateX(-50%)',
        zIndex: '2147483647', padding: '10px 18px', borderRadius: '10px', background: 'rgba(20,20,24,.88)', color: '#fff',
        font: '14px/1.4 "Segoe UI", "Malgun Gothic", sans-serif', textAlign: 'center', whiteSpace: 'pre-line',
        maxWidth: '80%', border: '1px solid rgba(255,255,255,.25)', pointerEvents: 'none' });
      (document.getElementById('viewer') || document.body).append(notice);
    }
    notice.textContent = text;
    notice.hidden = false;
    clearTimeout(noticeTimer);
    noticeTimer = setTimeout(() => { notice.hidden = true; }, 3500);
  };
  host.addEventListener('message', ({ data }) => {
    if (data?.t === 'notice') { showNotice(String(data.text)); return; }
    if (data?.t === 'local') { local = data.on; waiting.clear(); return; }
    if (data?.t === 'release') { window.dispatchEvent(new Event('blur')); return; }
    if (data?.t !== 'key') return;
    const node = target();
    if (!node) return;
    const { code, mods, down, repeat, caps } = data;
    const side = /^(Shift|Control|Alt|Meta)(Left|Right)$/.exec(code);
    node.dispatchEvent(new KeyboardEvent(down ? 'keydown' : 'keyup', {
      code, repeat, bubbles: true, cancelable: true, composed: true,
      key: side ? side[1] : code === 'Space' ? ' ' : /^(Key|Digit)/.test(code) ? code.slice(-1).toLowerCase() : code,
      location: side ? (side[2] === 'Left' ? 1 : 2) : code.startsWith('Numpad') ? 3 : 0,
      shiftKey: Boolean(mods & 1), ctrlKey: Boolean(mods & 2),
      altKey: Boolean(mods & 4), metaKey: Boolean(mods & 8), modifierCapsLock: caps,
    }));
  });
})();)JS";

// {{Name}} is replaced with Str::Name. "#offline=<address>" shows why the viewer came back here.
inline constexpr char kStartPage[] = R"HTML(<!doctype html><meta charset="utf-8"><title>PeerSeat Viewer</title>
<style>
  :root { color-scheme: light dark; font: 15px/1.5 "Segoe UI", "Malgun Gothic", "Yu Gothic UI", "Microsoft YaHei", sans-serif }
  body { max-width: 32rem; margin: 18vh auto 0; padding: 0 1.5rem }
  h1 { font-size: 1.4rem; margin: 0 0 1rem } form { display: flex; gap: .5rem }
  input { flex: 1; min-width: 0; font: inherit; padding: .5rem .7rem } button { font: inherit; padding: .5rem 1rem }
  p { opacity: .8 } #error { color: light-dark(#b3261e, #ff8a80); opacity: 1; min-height: 1.5em }
</style>
<h1>{{Title}}</h1>
<form><input id="address" aria-label="{{Title}}" aria-describedby="error" autofocus spellcheck="false" placeholder="my-pc.example.ts.net"><button>{{Connect}}</button></form>
<p id="error" role="alert"></p><p>{{Help}}</p>
<script>
  const $ = (id) => document.getElementById(id);
  const offline = location.hash.startsWith('#offline=') ? decodeURIComponent(location.hash.slice(9)) : '';
  $('address').value = offline || localStorage.getItem('address') || '';
  $('address').select();
  if (offline) $('error').textContent = '{{Offline}}';
  chrome.webview.addEventListener('message', (e) => { if (e.data?.t === 'invalid') $('error').textContent = '{{Invalid}}'; });
  document.querySelector('form').onsubmit = (e) => {
    e.preventDefault(); $('error').textContent = '';
    localStorage.setItem('address', $('address').value.trim());
    chrome.webview.postMessage('open:' + $('address').value);
  };
</script>)HTML";

// --probe: what this PC's WebView2 can receive, and whether captured keys reach a page.
inline constexpr char kProbePage[] = R"HTML(<!doctype html><meta charset="utf-8"><title>probe</title>
<div id="stage" tabindex="0">stage</div><canvas id="c" width="1920" height="1080"></canvas>
<script>
  const out = { agent: navigator.userAgent, secure: isSecureContext, keyboardLock: Boolean(navigator.keyboard), keys: [] };
  document.hasFocus = () => true; // the probe window stays hidden
  const stage = document.getElementById('stage'); stage.focus();
  for (const type of ['keydown', 'keyup']) stage.addEventListener(type, (e) => out.keys.push(
    [type, e.code, e.key, e.location, (e.shiftKey ? 'S' : '') + (e.ctrlKey ? 'C' : '') + (e.altKey ? 'A' : '') + (e.metaKey ? 'M' : ''), e.repeat].join(' ')));
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  async function loopback(mime, stream) {
    const codecs = RTCRtpReceiver.getCapabilities('video').codecs.filter((c) => c.mimeType === mime);
    if (!codecs.length) return 'not offered';
    const a = new RTCPeerConnection(), b = new RTCPeerConnection();
    try {
      a.onicecandidate = (e) => b.addIceCandidate(e.candidate); b.onicecandidate = (e) => a.addIceCandidate(e.candidate);
      const video = document.createElement('video'); video.muted = true; document.body.append(video);
      b.ontrack = (e) => { video.srcObject = new MediaStream([e.track]); video.play(); };
      const t = a.addTransceiver(stream.getVideoTracks()[0], { direction: 'sendonly' });
      t.setCodecPreferences(codecs);
      await a.setLocalDescription(); await b.setRemoteDescription(a.localDescription);
      await b.setLocalDescription(); await a.setRemoteDescription(b.localDescription);
      await wait(6000);
      const stats = [...(await b.getStats()).values()];
      const r = stats.find((s) => s.type === 'inbound-rtp') || {};
      return { sent: [...(await a.getStats()).values()].find((s) => s.type === "outbound-rtp")?.encoderImplementation, codec: stats.find((s) => s.id === r.codecId)?.mimeType, framesDecoded: r.framesDecoded, fps: r.framesPerSecond,
        size: r.frameWidth + 'x' + r.frameHeight, decoder: r.decoderImplementation, powerEfficient: r.powerEfficientDecoder };
    } finally { a.close(); b.close(); }
  }
  (async () => {
    out.receive = RTCRtpReceiver.getCapabilities('video').codecs.map((c) => c.mimeType + ' ' + (c.sdpFmtpLine || ''));
    for (const [name, type] of [['H264', 'video/H264'], ['H265', 'video/H265'], ['H265 Main10', 'video/H265;profile-id=2;tx-mode=SRST;level-id=153'], ['AV1', 'video/AV1']]) {
      try {
        const i = await navigator.mediaCapabilities.decodingInfo({ type: 'webrtc', video: { contentType: type, width: 3840, height: 2160, bitrate: 4e7, framerate: 120 } });
        out['4K120 ' + name] = { supported: i.supported, smooth: i.smooth, powerEfficient: i.powerEfficient };
      } catch (e) { out['4K120 ' + name] = String(e); }
    }
    const g = c.getContext('2d'); let n = 0;
    setInterval(() => { g.fillStyle = `hsl(${n++ % 360} 80% 50%)`; g.fillRect(0, 0, 1920, 1080); g.fillStyle = '#fff'; g.fillRect(n * 9 % 1800, 400, 120, 200); }, 16);
    for (const mime of ['video/H264', 'video/H265']) {
      try { out['loopback ' + mime] = await loopback(mime, c.captureStream(60)); } catch (e) { out['loopback ' + mime] = String(e); }
    }
    out.receiveH265 = RTCRtpReceiver.getCapabilities('video').codecs.filter((c) => c.mimeType === 'video/H265').map((c) => c.sdpFmtpLine);
    chrome.webview.postMessage('report:' + JSON.stringify(out, null, 2));
  })();
</script>)HTML";

} // namespace viewer
