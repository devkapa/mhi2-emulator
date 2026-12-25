// What the unit's own programs show and play. They run unchanged and hand compressed video (H.264) and samples to the stand-ins for
// Nvidia's drivers (guest/native); it arrives here over /ws/<key>/av as blocks: "HAV1", type, stream, length, bytes. Also here: the sound a
// real unit's amplifier would make for radio, ringing and calls, made up on this computer (there is no broadcast to receive).
const Media = (() => {
let ctx = null, out = null, vol = 1, muted = false, micOn = null;
const need = () => { if (!ctx) { ctx = new AudioContext({ sampleRate: 48000, latencyHint: "interactive" }); out = ctx.createGain(); out.connect(ctx.destination); level() } if (ctx.state === "suspended") ctx.resume(); return ctx };
const level = () => { if (out) out.gain.setTargetAtTime(muted ? 0 : vol, ctx.currentTime, 0.02) };
for (const e of ["pointerdown", "keydown"]) addEventListener(e, () => need(), { capture: true, once: false, passive: true }); // browsers allow sound only after a click

// ---- picture
class Video { constructor(cv, on) { this.cv = cv; this.g = cv.getContext("2d"); this.on = on; this.frames = 0; this.reset(); this.place([0, 0, 1280, 640, 0, 0, 1280, 640, 0]) }
  reset() { if (this.d && this.d.state !== "closed") this.d.close(); this.d = null; this.head = null; this.key = false }
  place(a) { this.at = a; this.cv.style.display = a[8] ? "none" : "block" }
  data(b) { const n = []; for (let i = 0; i + 3 < b.length; i++) if (!b[i] && !b[i + 1] && b[i + 2] === 1) { n.push([b[i + 3] & 31, i + 3]); i += 3 } const sps = n.find(x => x[0] === 7), idr = n.some(x => x[0] === 5), pic = n.some(x => x[0] === 1 || x[0] === 5);
    if (sps && !pic) { this.head = b.slice(); return } if (sps || this.head && idr) { const h = sps ? b : this.head, o = sps ? sps[1] : (() => { for (let i = 0; ; i++) if (!h[i] && !h[i + 1] && h[i + 2] === 1 && (h[i + 3] & 31) === 7) return i + 3 })(), codec = "avc1." + [1, 2, 3].map(i => h[o + i].toString(16).padStart(2, "0")).join("");
      if (!this.d || this.codec !== codec) { if (this.d) this.d.close(); this.codec = codec; this.d = new VideoDecoder({ output: f => { this.show(f) }, error: e => { console.error("picture:", e.message); this.d = null; this.key = false } }); this.d.configure({ codec, optimizeForLatency: true }) } }
    if (!this.d || !pic || !idr && !this.key) return; if (idr) this.key = true; let u = b; if (idr && !sps && this.head) { u = new Uint8Array(this.head.length + b.length); u.set(this.head); u.set(b, this.head.length) } this.d.decode(new EncodedVideoChunk({ type: idr ? "key" : "delta", timestamp: this.t = (this.t || 0) + 16000, data: u })) }
  show(f) { const a = this.at, w = a[2] || f.displayWidth, h = a[3] || f.displayHeight; this.g.drawImage(f, a[0], a[1], Math.min(w, f.displayWidth), Math.min(h, f.displayHeight), a[4], a[5], a[6] || f.displayWidth, a[7] || f.displayHeight); f.close(); if (!this.frames++) this.on("picture") }
  close() { this.reset(); this.frames = 0; this.g.clearRect(0, 0, this.cv.width, this.cv.height); this.on("dark") } }

// ---- sound of the unit's programs
class Player { constructor() { this.s = {}; this.peak = 0; this.blocks = 0 }
  open(id, r, c, b) { this.s[id] = { r, c, b, t: 0 } }
  data(id, d) { const s = this.s[id]; if (!s || s.b !== 2) return; this.blocks++; const n = d.length / 2 / s.c | 0, v = new DataView(d.buffer, d.byteOffset, d.length); let p = 0; for (let i = 0; i < d.length - 1; i += 32) p = Math.max(p, Math.abs(v.getInt16(i, true))); this.peak = Math.max(this.peak * 0.9, p); if (!ctx || ctx.state !== "running" || !n) return;
    const a = ctx.createBuffer(s.c, n, s.r); for (let k = 0; k < s.c; k++) { const o = a.getChannelData(k); for (let i = 0; i < n; i++) o[i] = v.getInt16(2 * (i * s.c + k), true) / 32768 } const now = ctx.currentTime; if (s.t < now + 0.01) s.t = now + 0.12; if (s.t > now + 0.6) return; const x = ctx.createBufferSource(); x.buffer = a; x.connect(out); x.start(s.t); s.t += n / s.r } }

// ---- the connection
function unit(url, cv, on) { const v = new Video(cv, on), p = new Player(); let ws, stop = false; const go = () => { ws = new WebSocket(url + "av"); ws.binaryType = "arraybuffer"; ws.onclose = () => { if (!stop) setTimeout(go, 700) };
    ws.onmessage = e => { const h = new DataView(e.data), t = h.getUint32(4, true), id = h.getUint32(8, true), d = new Uint8Array(e.data, 16), w = i => h.getUint32(16 + 4 * i, true); if (t === 1) { v.reset(); v.frames = 0 } else if (t === 2) v.place(Array.from({ length: 9 }, (_, i) => w(i))); else if (t === 3) try { v.data(d) } catch (x) { console.error("picture:", x.message) } else if (t === 4) v.close(); else if (t === 16) p.open(id, w(0), w(1), w(2)); else if (t === 17) p.data(id, d); else if (t === 18) delete p.s[id] } }; go();
  return { video: v, player: p, mic: b => { if (ws && ws.readyState === 1) ws.send(b) } } }

// ---- the microphone in the car: the user's own if allowed, else a quiet tone, so that something can be checked
async function mic(send, real) { need(); if (micOn) micOn(); let src, st; if (real) { st = await navigator.mediaDevices.getUserMedia({ audio: { channelCount: 1, echoCancellation: true } }); src = ctx.createMediaStreamSource(st) } else { src = ctx.createOscillator(); src.frequency.value = 440; const g = ctx.createGain(); g.gain.value = 0.1; src.connect(g); src.start(); st = null; src.g = g }
  const n = ctx.createScriptProcessor(1024, 1, 1); (src.g || src).connect(n); n.connect(ctx.destination); n.onaudioprocess = e => { const f = e.inputBuffer.getChannelData(0), o = new Int16Array(f.length); for (let i = 0; i < f.length; i++) o[i] = Math.max(-1, Math.min(1, f[i])) * 32767; send(new Uint8Array(o.buffer)); e.outputBuffer.getChannelData(0).fill(0) };
  micOn = () => { n.disconnect(); src.disconnect(); if (st) st.getTracks().forEach(t => t.stop()); micOn = null } }

// ---- made-up programme for the simulated stations: each has its own little tune, so one hears which is on
let play = null, what = ""; const SC = [0, 2, 4, 7, 9, 12, 14, 16];
function tune(seed) { const g = ctx.createGain(); g.gain.value = 0.22; g.connect(out); let i = 0, t = ctx.currentTime + 0.05, r = seed; const base = 196 * Math.pow(2, (seed % 7) / 12), step = 0.19 + (seed % 5) * 0.03; const tm = setInterval(() => { while (t < ctx.currentTime + 0.5) { r = (r * 1103515245 + 12345) >>> 0; const n = SC[(r >>> 16) % SC.length]; for (const [f, l, a, w] of i % 4 ? [[base * 2 ** (n / 12), step * 1.8, 0.5, "triangle"]] : [[base * 2 ** (n / 12), step * 2, 0.5, "triangle"], [base / 2 * 2 ** (SC[(i >> 4) % 4] / 12), step * 4, 0.7, "sine"]]) { const o = ctx.createOscillator(), e = ctx.createGain(); o.type = w; o.frequency.value = f; e.gain.setValueAtTime(0, t); e.gain.linearRampToValueAtTime(a, t + 0.01); e.gain.exponentialRampToValueAtTime(0.001, t + l); o.connect(e); e.connect(g); o.start(t); o.stop(t + l) } t += step; i++ } }, 100); return () => { clearInterval(tm); g.gain.setTargetAtTime(0, ctx.currentTime, 0.03); setTimeout(() => g.disconnect(), 400) } }
function noise() { const b = ctx.createBuffer(1, 48000, 48000), d = b.getChannelData(0); for (let i = 0; i < d.length; i++) d[i] = Math.random() * 0.12 - 0.06; const s = ctx.createBufferSource(); s.buffer = b; s.loop = true; s.connect(out); s.start(); return () => s.stop() }
function beeps(f, on, pause, a) { const o = ctx.createOscillator(), g = ctx.createGain(); o.frequency.value = f; g.gain.value = 0; o.connect(g); g.connect(out); o.start(); let t = ctx.currentTime; const tm = setInterval(() => { while (t < ctx.currentTime + 1) { g.gain.setValueAtTime(a, t); g.gain.setValueAtTime(0, t + on); t += on + pause } }, 200); return () => { clearInterval(tm); o.stop() } }
// source: "" silence, "radio <kHz> <known station 0/1>", "ring", "dial", "call"
function source(s) { if (s === what && (play || !s)) return; if (!ctx || ctx.state !== "running") { what = s; if (play) play(); play = null; return } if (play) play(); what = s; play = null; const [k, a, b] = s.split(" "); if (k === "radio") play = b === "1" ? tune(+a) : noise(); else if (k === "ring") play = beeps(720, 1, 2, 0.35); else if (k === "dial") play = beeps(425, 1, 4, 0.15); else if (k === "media") play = tune(7 + +a) }
setInterval(() => { if (what && !play) source(what) }, 500);
return { unit, source, mic, need, volume: (v, m) => { vol = v; muted = m; level() }, micoff: () => micOn && micOn(), get state() { return { what, playing: !!play, vol, muted, sound: ctx ? ctx.state : "none" } } } })();
