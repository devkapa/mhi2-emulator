// A simulated phone for wireless CarPlay receivers that run inside the emulated unit. Written for this project from the open protocol
// notes of github.com/devkapa/mib2-wireless-carplay; it is not an iPhone and says so by name. A receiver that checks for Apple's own
// signature will refuse it, and it does not check the receiver's. Runs in the page and in Node (tools/phone.js); the caller gives it
// "net": tcp(port) -> {send, ondata, onclose, close} and udp(port) -> {send(bytes, port), ondata(bytes, port), close}.
const Phone = (() => {
const te = new TextEncoder(), td = new TextDecoder(), S = globalThis.crypto.subtle;
const cat = (...a) => { let n = 0; for (const x of a) n += x.length; const o = new Uint8Array(n); n = 0; for (const x of a) { o.set(x, n); n += x.length } return o };
const hex = b => [...b].map(x => x.toString(16).padStart(2, "0")).join(""), unhex = s => Uint8Array.from(s.replace(/[^0-9a-f]/gi, "").match(/../g) || [], x => parseInt(x, 16));
const rnd = n => globalThis.crypto.getRandomValues(new Uint8Array(n)), sleep = ms => new Promise(r => setTimeout(r, ms));
const same = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);

// ---- ChaCha20-Poly1305 (RFC 8439)
const u32 = (b, o) => (b[o] | b[o + 1] << 8 | b[o + 2] << 16 | b[o + 3] << 24) >>> 0;
function block(st, out) { let [a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p] = st; const R = (x, r) => x << r | x >>> 32 - r;
  for (let z = 0; z < 10; z++) {
    a = a + e | 0; m = R(m ^ a, 16); i = i + m | 0; e = R(e ^ i, 12); a = a + e | 0; m = R(m ^ a, 8); i = i + m | 0; e = R(e ^ i, 7);
    b = b + f | 0; n = R(n ^ b, 16); j = j + n | 0; f = R(f ^ j, 12); b = b + f | 0; n = R(n ^ b, 8); j = j + n | 0; f = R(f ^ j, 7);
    c = c + g | 0; o = R(o ^ c, 16); k = k + o | 0; g = R(g ^ k, 12); c = c + g | 0; o = R(o ^ c, 8); k = k + o | 0; g = R(g ^ k, 7);
    d = d + h | 0; p = R(p ^ d, 16); l = l + p | 0; h = R(h ^ l, 12); d = d + h | 0; p = R(p ^ d, 8); l = l + p | 0; h = R(h ^ l, 7);
    a = a + f | 0; p = R(p ^ a, 16); k = k + p | 0; f = R(f ^ k, 12); a = a + f | 0; p = R(p ^ a, 8); k = k + p | 0; f = R(f ^ k, 7);
    b = b + g | 0; m = R(m ^ b, 16); l = l + m | 0; g = R(g ^ l, 12); b = b + g | 0; m = R(m ^ b, 8); l = l + m | 0; g = R(g ^ l, 7);
    c = c + h | 0; n = R(n ^ c, 16); i = i + n | 0; h = R(h ^ i, 12); c = c + h | 0; n = R(n ^ c, 8); i = i + n | 0; h = R(h ^ i, 7);
    d = d + e | 0; o = R(o ^ d, 16); j = j + o | 0; e = R(e ^ j, 12); d = d + e | 0; o = R(o ^ d, 8); j = j + o | 0; e = R(e ^ j, 7) }
  const v = [a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p]; for (let z = 0; z < 16; z++) { const w = v[z] + st[z] | 0; out[z * 4] = w; out[z * 4 + 1] = w >> 8; out[z * 4 + 2] = w >> 16; out[z * 4 + 3] = w >> 24 } }
function chacha(key, nonce, ctr, d) { const st = new Int32Array(16); st.set([0x61707865, 0x3320646e, 0x79622d32, 0x6b206574]); for (let i = 0; i < 8; i++) st[4 + i] = u32(key, i * 4); for (let i = 0; i < 3; i++) st[13 + i] = u32(nonce, i * 4);
  const o = new Uint8Array(d.length), k = new Uint8Array(64); for (let p = 0; p < d.length; p += 64) { st[12] = ctr++; block(st, k); const e = Math.min(64, d.length - p); for (let i = 0; i < e; i++) o[p + i] = d[p + i] ^ k[i] } return o }
function poly(key, m) { // 13-bit limbs
  const t = i => key[i] | key[i + 1] << 8, r = [], h = new Array(10).fill(0), pad = [];
  const t0 = t(0), t1 = t(2), t2 = t(4), t3 = t(6), t4 = t(8), t5 = t(10), t6 = t(12), t7 = t(14);
  r[0] = t0 & 0x1fff; r[1] = (t0 >>> 13 | t1 << 3) & 0x1fff; r[2] = (t1 >>> 10 | t2 << 6) & 0x1f03; r[3] = (t2 >>> 7 | t3 << 9) & 0x1fff; r[4] = (t3 >>> 4 | t4 << 12) & 0x00ff; r[5] = t4 >>> 1 & 0x1ffe; r[6] = (t4 >>> 14 | t5 << 2) & 0x1fff; r[7] = (t5 >>> 11 | t6 << 5) & 0x1f81; r[8] = (t6 >>> 8 | t7 << 8) & 0x1fff; r[9] = t7 >>> 5 & 0x007f;
  for (let i = 0; i < 8; i++) pad[i] = t(16 + 2 * i);
  for (let p = 0; p < m.length; p += 16) { let b = m.subarray(p, p + 16), hi = 1 << 11; if (b.length < 16) { const x = new Uint8Array(16); x.set(b); x[b.length] = 1; b = x; hi = 0 }
    const w = i => b[i] | b[i + 1] << 8, a0 = w(0), a1 = w(2), a2 = w(4), a3 = w(6), a4 = w(8), a5 = w(10), a6 = w(12), a7 = w(14);
    h[0] += a0 & 0x1fff; h[1] += (a0 >>> 13 | a1 << 3) & 0x1fff; h[2] += (a1 >>> 10 | a2 << 6) & 0x1fff; h[3] += (a2 >>> 7 | a3 << 9) & 0x1fff; h[4] += (a3 >>> 4 | a4 << 12) & 0x1fff; h[5] += a4 >>> 1 & 0x1fff; h[6] += (a4 >>> 14 | a5 << 2) & 0x1fff; h[7] += (a5 >>> 11 | a6 << 5) & 0x1fff; h[8] += (a6 >>> 8 | a7 << 8) & 0x1fff; h[9] += a7 >>> 5 | hi;
    const d = []; let c = 0; for (let i = 0; i < 10; i++) { let s = c; for (let j = 0; j < 10; j++) s += h[j] * (j <= i ? r[i - j] : 5 * r[i + 10 - j]); c = Math.floor(s / 8192); d[i] = s % 8192 }
    c = c * 5 + d[0]; d[0] = c & 0x1fff; d[1] += c >>> 13; for (let i = 0; i < 10; i++) h[i] = d[i] }
  let v = 0n; for (let i = 9; i >= 0; i--) v = (v << 13n) + BigInt(h[i]); v %= (1n << 130n) - 5n; let s = 0n; for (let i = 7; i >= 0; i--) s = s << 16n | BigInt(pad[i]); v = v + s & (1n << 128n) - 1n;
  const o = new Uint8Array(16); for (let i = 0; i < 16; i++) { o[i] = Number(v & 255n); v >>= 8n } return o }
function mac(key, nonce, aad, c) { const p = n => new Uint8Array((16 - n % 16) % 16), l = new Uint8Array(16); new DataView(l.buffer).setUint32(0, aad.length, true); new DataView(l.buffer).setUint32(8, c.length, true); return poly(chacha(key, nonce, 0, new Uint8Array(32)), cat(aad, p(aad.length), c, p(c.length), l)) }
const none = new Uint8Array(0), seal = (k, n, d, a = none) => { const c = chacha(k, n, 1, d); return cat(c, mac(k, n, a, c)) };
const unseal = (k, n, d, a = none) => { const c = d.subarray(0, d.length - 16); if (!same(mac(k, n, a, c), d.subarray(d.length - 16))) throw Error("a sealed message does not fit its key"); return chacha(k, n, 1, c) };
const N64 = i => { const b = new Uint8Array(12); new DataView(b.buffer).setBigUint64(4, BigInt(i), true); return b }, NT = s => cat(new Uint8Array(4), te.encode(s));

// ---- hashes, keys, SRP-6a (3072 bit, SHA-512)
const H = async (...a) => new Uint8Array(await S.digest("SHA-512", cat(...a)));
const hk = async (k, salt, info) => new Uint8Array(await S.deriveBits({ name: "HKDF", hash: "SHA-512", salt: typeof salt === "string" ? te.encode(salt) : salt, info: te.encode(info) }, await S.importKey("raw", k, "HKDF", false, ["deriveBits"]), 256));
const big = b => BigInt("0x" + (hex(b) || "0")), bytes = (x, n) => { let h = x.toString(16); if (h.length & 1) h = "0" + h; if (n) h = h.padStart(2 * n, "0"); return unhex(h) };
const atan = (x, p) => { let t = (1n << p) / x, s = t, n = 1n, g = -1n; while (t) { t /= x * x; n += 2n; s += g * (t / n); g = -g } return s };
const P = 2n ** 3072n - 2n ** 3008n - 1n + 2n ** 64n * ((4n * (4n * atan(5n, 3006n) - atan(239n, 3006n)) >> 64n) + 1690314n), G = 5n;
const pow = (b, e, m) => { let r = 1n; b %= m; while (e) { if (e & 1n) r = r * b % m; b = b * b % m; e >>= 1n } return r };
const tlv = (...it) => { const o = []; for (const [t, v] of it) { if (!v.length) o.push(Uint8Array.of(t, 0)); for (let i = 0; i < v.length; i += 255) { const c = v.subarray(i, i + 255); o.push(Uint8Array.of(t, c.length), c) } } return cat(...o) };
const untlv = b => { const d = {}; let last = -1; for (let i = 0; i < b.length;) { const t = b[i], v = b.subarray(i + 2, i + 2 + b[i + 1]); i += 2 + b[i + 1]; if (t in d && t === last) d[t] = cat(d[t], v); else if (!(t in d)) d[t] = v; last = t } return d };

// ---- binary property lists
class Real { constructor(v) { this.v = v } }
function plist(root) { const ob = []; const add = v => { const i = ob.push(0) - 1, n = (hi, l) => l < 15 ? Uint8Array.of(hi | l) : l < 256 ? Uint8Array.of(hi | 15, 0x10, l) : Uint8Array.of(hi | 15, 0x11, l >> 8, l), refs = l => l.flatMap(x => [x >> 8, x & 255]);
    if (typeof v === "boolean") ob[i] = Uint8Array.of(v ? 9 : 8); else if (typeof v === "number" || typeof v === "bigint") { const b = BigInt(v), w = b >= 1n << 63n ? 16 : b < 0n || b > 0xffffffffn ? 8 : b > 0xffffn ? 4 : b > 0xffn ? 2 : 1; ob[i] = cat(Uint8Array.of(0x10 | Math.log2(w)), bytes(BigInt.asUintN(8 * w, b), w)) }
    else if (v instanceof Real) { ob[i] = new Uint8Array(9); ob[i][0] = 0x23; new DataView(ob[i].buffer).setFloat64(1, v.v) } else if (v instanceof Uint8Array) ob[i] = cat(n(0x40, v.length), v); else if (typeof v === "string") ob[i] = cat(n(0x50, v.length), te.encode(v));
    else if (Array.isArray(v)) { const l = v.map(add); ob[i] = cat(n(0xa0, l.length), Uint8Array.from(refs(l))) } else { const k = Object.keys(v), a = k.map(add), b = k.map(x => add(v[x])); ob[i] = cat(n(0xd0, k.length), Uint8Array.from(refs(a.concat(b)))) } return i };
  add(root); let at = 8; const off = ob.map(o => { const a = at; at += o.length; return a }), tr = new Uint8Array(32), dv = new DataView(tr.buffer); tr[6] = 4; tr[7] = 2; dv.setUint32(12, ob.length); dv.setUint32(28, at);
  return cat(te.encode("bplist00"), ...ob, Uint8Array.from(off.flatMap(x => [x >>> 24, x >> 16 & 255, x >> 8 & 255, x & 255])), tr) }
function unplist(b) { const dv = new DataView(b.buffer, b.byteOffset, b.length), e = b.length - 32, os = b[e + 6], rs = b[e + 7], tab = dv.getUint32(e + 28), num = (p, n) => { let v = 0n; for (let i = 0; i < n; i++) v = v << 8n | BigInt(b[p + i]); return v }, out = v => v <= 9007199254740991n && v >= -9007199254740991n ? Number(v) : v;
  const get = (r, dep = 0) => { if (dep > 20) throw Error("plist"); let p = Number(num(tab + r * os, os)), t = b[p] >> 4, l = b[p] & 15; p++; if (t === 0) return l === 9 ? true : l === 8 ? false : null; if (t === 1) return l === 3 ? out(BigInt.asIntN(64, num(p, 8))) : out(num(p, 1 << l)); if (t === 2) return l === 3 ? dv.getFloat64(p) : dv.getFloat32(p); if (t === 3) return dv.getFloat64(p); if (t === 8) return out(num(p, l + 1));
    if (l === 15) { const n = 1 << (b[p] & 15); l = Number(num(p + 1, n)); p += 1 + n } if (t === 4) return b.slice(p, p + l); if (t === 5) return td.decode(b.subarray(p, p + l)); if (t === 6) { let s = ""; for (let i = 0; i < l; i++) s += String.fromCharCode(dv.getUint16(p + 2 * i)); return s }
    const ref = i => Number(num(p + i * rs, rs)); if (t === 10) return Array.from({ length: l }, (_, i) => get(ref(i), dep + 1)); const o = {}; for (let i = 0; i < l; i++) o[get(ref(i), dep + 1)] = get(ref(l + i), dep + 1); return o };
  return get(Number(dv.getUint32(e + 20))) }

// ---- the control connection: RTSP-like requests, sealed once the two sides know each other
class Pipe { constructor(c) { this.c = c; this.q = none; this.w = []; this.dead = false; c.ondata = d => { this.q = cat(this.q, d); this.wake() }; c.onclose = () => { this.dead = true; this.wake() } }
  wake() { const w = this.w; this.w = []; for (const f of w) f() }
  async take(n) { while (this.q.length < n) { if (this.dead) throw Error("the receiver closed the connection"); await new Promise(r => this.w.push(r)) } const o = this.q.slice(0, n); this.q = this.q.slice(n); return o } }
class Control { constructor(c) { this.p = new Pipe(c); this.seq = 0; this.plain = none; this.lock = Promise.resolve() }
  keys(w, r) { this.wk = w; this.rk = r; this.wn = this.rn = 0 }
  async more() { if (!this.wk) { while (!this.p.q.length) { if (this.p.dead) throw Error("the receiver closed the connection"); await new Promise(r => this.p.w.push(r)) } this.plain = cat(this.plain, await this.p.take(this.p.q.length)); return } const l = await this.p.take(2); this.plain = cat(this.plain, unseal(this.rk, N64(this.rn++), await this.p.take((l[0] | l[1] << 8) + 16), l)) }
  out(b) { if (!this.wk) return this.p.c.send(b); const o = []; for (let i = 0; i < b.length; i += 1024) { const c = b.subarray(i, i + 1024), l = Uint8Array.of(c.length & 255, c.length >> 8); o.push(l, seal(this.wk, N64(this.wn++), c, l)) } this.p.c.send(cat(...o)) }
  async message() { let e; for (;;) { e = -1; for (let i = 0; i + 3 < this.plain.length; i++) if (this.plain[i] === 13 && this.plain[i + 2] === 13 && this.plain[i + 1] === 10 && this.plain[i + 3] === 10) { e = i; break } if (e >= 0) break; await this.more() }
    const head = td.decode(this.plain.subarray(0, e)), m = /content-length: *(\d+)/i.exec(head), n = m ? +m[1] : 0; while (this.plain.length < e + 4 + n) await this.more(); const body = this.plain.slice(e + 4, e + 4 + n); this.plain = this.plain.slice(e + 4 + n); return { head, body } }
  ask(method, path, body = none, type = "application/x-apple-binary-plist") { const go = async () => { this.out(cat(te.encode(`${method} ${path} RTSP/1.0\r\nCSeq: ${++this.seq}\r\n` + (body.length ? `Content-Type: ${type}\r\n` : "") + `Content-Length: ${body.length}\r\n\r\n`), body)); const a = await this.message(); if (!/^RTSP\/1.0 200/.test(a.head)) throw Error(`${method} ${path}: ${a.head.split("\r\n")[0]}`); return a.body }; return this.lock = this.lock.catch(() => 0).then(go) } }

// ---- the phone
class Phone { constructor(net, o = {}) { this.net = net; this.log = o.log || (() => 0); this.saved = o.saved || {}; this.save = o.save || (() => 0); this.on = o.on || (() => 0); this.name = o.name || "Simulated phone"; this.mac = o.mac || "02:00:00:00:00:01" }
  async me() { if (this.sk) return; let s = this.saved; if (!s.key) { const k = await S.generateKey("Ed25519", true, ["sign", "verify"]); s.key = await S.exportKey("jwk", k.privateKey); s.id = "SIMULATED-" + hex(rnd(8)).toUpperCase(); this.save(s) } this.sk = await S.importKey("jwk", s.key, "Ed25519", true, ["sign"]); this.pk = unhex(hex(Uint8Array.from(atob(s.key.x.replace(/-/g, "+").replace(/_/g, "/")), c => c.charCodeAt(0)))); this.id = te.encode(s.id) }
  sign(b) { return S.sign("Ed25519", this.sk, b).then(x => new Uint8Array(x)) }
  async setup(c, pin) { const post = b => c.ask("POST", "/pair-setup", b, "application/octet-stream").then(untlv), I = te.encode("Pair-Setup"), no = m => { if (m[7]) throw Error(m[7][0] === 2 ? "the receiver refused the setup code" : "the receiver refused to pair (" + m[7][0] + ")") };
    const m2 = await post(tlv([6, Uint8Array.of(1)], [0, Uint8Array.of(0)])); no(m2); const B = big(m2[3]), salt = m2[2], pad = x => bytes(x, 384), x = big(await H(salt, await H(I, te.encode(":" + pin)))), k = big(await H(pad(P), pad(G))), a = big(rnd(32)), A = pow(G, a, P), u = big(await H(pad(A), pad(B)));
    const K = await H(bytes(pow(((B - k * pow(G, x, P)) % P + P) % P, a + u * x, P))), hn = await H(pad(P)), hg = await H(Uint8Array.of(5)), M1 = await H(hn.map((v, i) => v ^ hg[i]), await H(I), salt, pad(A), pad(B), K);
    const m4 = await post(tlv([6, Uint8Array.of(3)], [3, pad(A)], [4, M1])); no(m4); if (!same(m4[4], await H(pad(A), M1, K))) throw Error("the receiver's proof is wrong");
    const ek = await hk(K, "Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info"), cx = await hk(K, "Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info");
    const m6 = await post(tlv([6, Uint8Array.of(5)], [5, seal(ek, NT("PS-Msg05"), tlv([1, this.id], [3, this.pk], [10, await this.sign(cat(cx, this.id, this.pk))]))])); no(m6); const inn = untlv(unseal(ek, NT("PS-Msg06"), m6[5]));
    this.saved.car = { id: hex(inn[1]), pk: hex(inn[3]) }; this.save(this.saved); this.log("paired with " + td.decode(inn[1])) }
  async verify(c) { const e = await S.generateKey("X25519", true, ["deriveBits"]), ep = new Uint8Array(await S.exportKey("raw", e.publicKey)), post = b => c.ask("POST", "/pair-verify", b, "application/octet-stream").then(untlv), m2 = await post(tlv([6, Uint8Array.of(1)], [3, ep]));
    const sh = new Uint8Array(await S.deriveBits({ name: "X25519", public: await S.importKey("raw", m2[3], "X25519", false, []) }, e.privateKey, 256)), vk = await hk(sh, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info"), inn = untlv(unseal(vk, NT("PV-Msg02"), m2[5])), car = this.saved.car;
    if (hex(inn[1]) !== car.id || !await S.verify("Ed25519", await S.importKey("raw", unhex(car.pk), "Ed25519", false, ["verify"]), inn[10], cat(m2[3], inn[1], ep))) throw Error("another receiver answered than the one this phone paired with");
    const m4 = await post(tlv([6, Uint8Array.of(3)], [5, seal(vk, NT("PV-Msg03"), tlv([1, this.id], [10, await this.sign(cat(ep, this.id, m2[3]))]))])); if (m4[7]) throw Error("the receiver no longer knows this phone");
    c.keys(await hk(sh, "Control-Salt", "Control-Write-Encryption-Key"), await hk(sh, "Control-Salt", "Control-Read-Encryption-Key")); this.sh = sh }
  key(id) { return hk(this.sh, "DataStream-Salt" + BigInt.asUintN(64, id), "DataStream-Output-Encryption-Key") }
  // a whole session: pair if needed, name ourselves, open the event channel and the screen
  async connect(port, pin) { await this.me(); const dial = async () => this.c = new Control(await this.net.tcp(port)); await dial();
    if (this.saved.car) try { await this.verify(this.c) } catch (e) { this.log("pairing again: " + e.message); this.c.p.c.close(); delete this.saved.car; await dial() } if (!this.saved.car) { await this.setup(this.c, pin); await this.verify(this.c) }
    this.t = await this.net.udp(0); this.t.ondata = (d, from) => { if (d.length === 32 && d[1] === 0xd2) { const o = new Uint8Array(32), v = new DataView(o.buffer), n = Date.now(), s = Math.floor(n / 1000) + 2208988800, f = Math.floor(n % 1000 / 1000 * 2 ** 32); o.set([0x80, 0xd3, 0, 7]); o.set(d.subarray(24, 32), 8); v.setUint32(16, s); v.setUint32(20, f); v.setUint32(24, s); v.setUint32(28, f); this.t.send(o, from) } };
    const url = this.url = "rtsp://10.0.2.2/" + (Date.now() % 1e9), r1 = unplist(await this.c.ask("SETUP", url, plist({ deviceID: this.mac, macAddress: this.mac, name: this.name, model: "Simulated1,1", osBuildVersion: "0", sourceVersion: "860.7.1", timingPort: this.t.port, timingProtocol: "NTP", sessionUUID: hex(rnd(8)), keepAliveLowPower: false })));
    this.info = unplist(await this.c.ask("GET", "/info")); const d = this.info.displays && this.info.displays[0] || {}; this.w = d.widthPixels || 1280; this.h = d.heightPixels || 640; this.fps = d.maxFPS || 30;
    this.ev = new Control(await this.net.tcp(r1.eventPort)); this.ev.keys(await hk(this.sh, "Events-Salt", "Events-Read-Encryption-Key"), await hk(this.sh, "Events-Salt", "Events-Write-Encryption-Key")); this.events();
    const id = big(rnd(8)), r2 = unplist(await this.c.ask("SETUP", url, plist({ streams: [{ type: 110, streamConnectionID: id }] }))); this.sk110 = await this.key(id); this.sn = 0; this.scr = await this.net.tcp(r2.streams.find(x => x.type === 110).dataPort);
    await this.c.ask("RECORD", url); this.open = true; this.scr.onclose = this.c.p.c.onclose = () => this.over("the receiver ended the session"); this.log(`session open, ${this.w}x${this.h}`); this.alive = setInterval(() => this.c.ask("POST", "/feedback").catch(() => 0), 2000); await this.inside(); this.on("open"); return this }
  // iAP2 goes on inside the session, on a stream of its own: song titles, directions, calls and the network's name for the car
  async inside() { try { const seed = big(rnd(8)) >> 1n, st = unplist(await this.c.ask("SETUP", this.url, plist({ streams: [{ type: 130, streamID: 1, clientTypeUUID: "E9459FD0-BCAD-4C45-820F-1E72447EF2F2", seed }] }))).streams.find(x => x.type === 130); if (!st || !st.dataPort) return; const c = new Control(await this.net.tcp(st.dataPort)); c.wk = await this.key(seed); c.wn = 0; let q = [];
    const l = { send: b => { const h = new Uint8Array(32), v = new DataView(h.buffer); v.setUint32(0, 32 + b.length); h.set(te.encode("asyn"), 4); h.set(te.encode("comm"), 16); c.out(cat(h, b)) }, close: () => c.p.c.close(), ondata: null, onclose: null }; this.iap = new Bluetooth(l, { log: t => this.log("inside CarPlay: " + t), inside: true, on: (e, x, y) => this.on("iap-" + e, x, y) }); this.tun = c; for (const d of this.early || []) l.ondata(d); this.early = null; this.tund = l } catch (e) { this.log("no iAP inside the session: " + e.message) } }
  async events() { try { for (;;) { const m = await this.ev.message(); if (/^RTSP/.test(m.head)) continue; const q = /CSeq: *(\d+)/i.exec(m.head); this.ev.out(te.encode(`RTSP/1.0 200 OK\r\nCSeq: ${q ? q[1] : 0}\r\nContent-Length: 0\r\n\r\n`)); if (m.body.length) { const c = unplist(m.body); if (c.type === "hidSendReport") { const r = c.hidReport || c.params && c.params.hidReport; if (r) this.hid(r) } else if (c.type === "iAPSendMessage") { const d = c.params && c.params.data || c.data; if (d) this.tund ? this.tund.ondata(d) : (this.early = this.early || []).push(d) } else this.on(c.type, c.params || c) } } } catch (e) { if (this.open) this.over(e.message) } }
  hid(r) { if (r.length === 12) this.on("touch", { down: r[1] & 1, x: r[2] | r[3] << 8, y: r[4] | r[5] << 8 }); else this.on("key", r) }
  command(type, params) { return this.c.ask("POST", "/command", plist(params ? { type, params } : { type })) }
  header(n, op, w = 0, h = 0) { const b = new Uint8Array(128), v = new DataView(b.buffer); v.setUint32(0, n, true); b[4] = op; v.setFloat32(16, w, true); v.setFloat32(20, h, true); return b }
  config(avcc) { this.scr.send(cat(this.header(avcc.length, 1, this.w, this.h), avcc)) }
  frame(d) { const h = this.header(d.length + 16, 0); this.scr.send(cat(h, seal(this.sk110, N64(this.sn++), d, h))) }
  // sound: PCM 48 kHz stereo (format 0x8000, type 100) or AAC-LC frames (0x800000, type 102)
  async sound(kind = "media", o = {}) { const aac = !!o.aac, id = big(rnd(8)), type = aac ? 102 : 100, u = await this.net.udp(0), s = { type, streamConnectionID: id, audioType: kind, audioFormat: aac ? 0x800000 : o.format || 0x8000, spf: aac ? 1024 : o.spf || 352, controlPort: u.port, audioLatencyMs: 100 }; if (o.mic) { s.input = true; s.dataPort = u.port }
    const st = unplist(await this.c.ask("SETUP", this.url, plist({ streams: [s] }))).streams.find(x => x.type === type), key = await this.key(id); let q = 0, ts = 0; if (o.mic) { const ik = await hk(this.sh, "DataStream-Salt" + id, "DataStream-Input-Encryption-Key"); u.ondata = d => { try { o.mic(unseal(ik, cat(new Uint8Array(4), d.subarray(d.length - 8)), d.subarray(12, d.length - 8), d.subarray(4, 12))) } catch (e) { this.log("microphone: " + e.message) } } }
    return { packet: (d, n) => { const r = new Uint8Array(12), v = new DataView(r.buffer), c = N64(q); r[0] = 0x80; r[1] = 0x60; v.setUint16(2, q++ & 65535); v.setUint32(4, ts); ts = ts + n >>> 0; v.setUint32(8, 0x53494d31); u.send(cat(r, seal(key, c, d, r.subarray(4)), c.subarray(4)), st.dataPort) }, stop: async () => { u.close(); if (this.open) await this.c.ask("TEARDOWN", this.url, plist({ streams: [{ type, streamConnectionID: id }] })) } } }
  over(why) { if (!this.open) return; this.open = false; clearInterval(this.alive); if (this.iap) clearInterval(this.iap.tm); for (const x of [this.tun && this.tun.p.c, this.scr, this.ev && this.ev.p.c, this.c.p.c, this.t]) try { x.close() } catch (e) {} this.log(why); this.on("close", why) }
  async disconnect() { if (!this.open) return; try { await Promise.race([this.c.ask("TEARDOWN", this.url), sleep(3000)]) } catch (e) {} this.over("disconnected") } }

// ---- the Bluetooth start (iAP2): identify, take the car's answers to our questions, get its Wi-Fi name, be told to start CarPlay
const n32 = n => Uint8Array.of(n >>> 24, n >> 16 & 255, n >> 8 & 255, n & 255);
class Bluetooth { constructor(link, o = {}) { this.l = link; this.log = o.log || (() => 0); this.on = o.on || (() => 0); this.mac = o.mac || "02:00:00:00:00:01"; this.q = none; this.seq = 0x77; this.un = []; this.inside = !!o.inside; link.ondata = d => { this.q = cat(this.q, d); this.eat() }; link.onclose = () => { clearInterval(this.tm); this.on("bluetooth-closed") }; this.tm = setInterval(() => { const n = Date.now(); for (const u of this.un) if (n - u.t > 1000) { u.t = n; link.send(u.b) } }, 250) }
  static sum(b) { let s = 0; for (const x of b) s += x; return -s & 255 }
  pkt(c, seq, s, d = none) { const n = 9 + (d.length ? d.length + 1 : 0), h = Uint8Array.of(255, 0x5a, n >> 8, n, c, seq, this.rx || 0, s); return d.length ? cat(h, [Bluetooth.sum(h)], d, [Bluetooth.sum(d)]) : cat(h, [Bluetooth.sum(h)]) }
  static prm(id, d = none) { return cat([d.length + 4 >> 8, d.length + 4 & 255, id >> 8, id & 255], d) }
  static prms(b) { const o = {}; for (let i = 0; i + 4 <= b.length;) { const l = b[i] << 8 | b[i + 1]; if (l < 4) break; const k = b[i + 2] << 8 | b[i + 3]; if (!(k in o)) o[k] = b.slice(i + 4, i + l); i += l } return o }
  msg(id, d = none) { const m = cat([0x40, 0x40, d.length + 6 >> 8, d.length + 6 & 255, id >> 8, id & 255], d); this.seq = this.seq + 1 & 255; const b = this.pkt(0x40, this.seq, 1, m); if (!this.inside) this.un.push({ s: this.seq, b, t: Date.now() }); this.l.send(b) }
  eat() { for (;;) { const q = this.q; if (q.length < 6) return; if (q[0] !== 255 || q[1] !== 0x5a && q[1] !== 0x55) { this.q = q.slice(1); continue } if (q[1] === 0x55) { this.l.send(q.slice(0, 6)); this.q = q.slice(6); continue } if (q.length < 9) return; if (Bluetooth.sum(q.subarray(0, 8)) !== q[8]) { this.q = q.slice(1); continue } const n = q[2] << 8 | q[3]; if (q.length < n) return; this.q = q.slice(n); const d = n > 9 ? q.slice(9, n - 1) : none;
      if (d.length && Bluetooth.sum(d) !== q[n - 1]) continue;
      if (q[4] & 0x80) { this.rx = q[5]; this.l.send(this.pkt(0xc0, 0x77, 0, unhex("017fffff07d000161e01010002020101030201"))); continue }
      if (q[4] & 0x40) { this.un = this.un.filter(u => (q[6] - u.s & 255) >= 128); if (!this.up) { this.up = true; this.log("Bluetooth link is up"); this.on("link"); this.msg(0x1d00) } }
      if (d.length) { if (q[5] === (this.rx + 1 & 255)) { this.rx = q[5]; this.l.send(this.pkt(0x40, this.seq, 0)); this.got(d[4] << 8 | d[5], Bluetooth.prms(d.subarray(6))) } else this.l.send(this.pkt(0x40, this.seq, 0)) } } }
  got(id, p) { const B = Bluetooth, t = x => x ? td.decode(x).replace(/\0+$/, "") : ""; this.on("message", id);
    if (id === 0x1d01) { this.car = t(p[0]); this.log("the car is called " + this.car); this.msg(0x1d02); this.msg(0xaa00) }
    else if (id === 0xaa01) { this.log("certificate received (not checked)"); this.msg(0xaa02, B.prm(0, rnd(20))) }
    else if (id === 0xaa03) { this.msg(0xaa05); this.log("answer to the challenge received (not checked)"); if (this.inside) { this.ready = true; this.msg(0x4e0b, cat(B.prm(0, bytes(BigInt(Math.floor(Date.now() / 1000)), 8)), B.prm(1, Uint8Array.of(0, 0)), B.prm(2, Uint8Array.of(0)))); this.msg(0xfffa, cat(B.prm(1), B.prm(2))); this.on("ready") } else this.msg(0x5702) }
    else if (id === 0xfffb) this.on("position")
    else if (id === 0x415a) this.on("dial", p[1] ? t(p[1]) : ""); else if (id === 0x415b) this.on("accept"); else if (id === 0x415c) this.on("end")
    else if (id === 0x5703) { this.ssid = t(p[1]); this.log("Wi-Fi settings received" + (p[2] && p[2].length > 1 ? " with a passphrase" : "")); this.msg(0x4e0a, B.prm(0, te.encode("en\0"))); this.msg(0x4e0d, B.prm(0, Uint8Array.of(1))); this.msg(0x4e0e, B.prm(0, unhex(this.mac))); this.msg(0x4300, B.prm(1, cat(B.prm(0, Uint8Array.of(1)), B.prm(1, te.encode(this.mac + "\0"))))) }
    else if (id === 0x4301) { const port = p[2] ? new DataView(p[2].buffer).getUint32(0) : 0; this.log("the car asks to start CarPlay on port " + port); this.on("start", port) } }
  // what the phone tells the car; only what is given is sent
  tell(id, o) { if (!this.ready) return; const B = Bluetooth, enc = v => typeof v === "string" ? te.encode(v + "\0") : v instanceof Uint8Array ? v : v && typeof v === "object" ? grp(v) : v, grp = g => cat(...Object.keys(g).filter(k => g[k] !== undefined).map(k => B.prm(+k, enc(g[k])))); this.msg(id, grp(o)) }
  song(x) { this.tell(0x5001, { 0: { 1: x.title, 4: n32(x.ms), 6: x.album, 12: x.artist }, 1: { 0: Uint8Array.of(x.playing ? 1 : 2), 1: n32(x.at), 7: x.app } }) }
  route(x) { this.tell(0x5201, x ? { 1: Uint8Array.of(1), 2: Uint8Array.of(x.near ? 2 : 1), 3: x.road, 4: x.to, 5: bytes(BigInt(Math.floor(Date.now() / 1000 + x.left)), 8), 6: bytes(BigInt(Math.round(x.left)), 8), 7: n32(x.m), 9: Uint8Array.of(x.m >= 1000 ? 0 : 2), 10: n32(x.next), 12: Uint8Array.of(x.next >= 1000 ? 0 : 2), 13: Uint8Array.of(x.i >> 8, x.i), 14: Uint8Array.of(0, x.n), 15: Uint8Array.of(1), 19: x.app, 20: Uint8Array.of(1) } : { 1: Uint8Array.of(0) }) }
  turn(i, x) { this.tell(0x5202, { 1: Uint8Array.of(i >> 8, i), 2: x.text, 3: Uint8Array.of(x.type), 4: x.road, 5: n32(x.m), 7: Uint8Array.of(2), 8: Uint8Array.of(0) }) }
  calling(x) { this.tell(0x4155, { 0: x.number, 1: x.name, 2: Uint8Array.of(x.status), 3: Uint8Array.of(x.incoming ? 1 : 2), 4: x.id }) }
  recents(l) { for (let i = 0; i < l.length; i++) this.tell(0x4171, { 1: { 0: Uint8Array.of(0, i), 1: l[i].number, 2: l[i].name, 6: Uint8Array.of(l[i].kind), 7: bytes(BigInt(Math.floor(Date.now() / 1000) - 3600 * (i + 1)), 8) }, 2: Uint8Array.of(0, l.length) }) }
  network(name, bars) { this.tell(0x4158, { 0: Uint8Array.of(bars), 1: Uint8Array.of(1), 2: Uint8Array.of(0), 4: name }) }
  close() { clearInterval(this.tm); this.l.close() }
  static start(link, o = {}) { let b; const p = new Promise((ok, no) => { let tm = 0; const bad = t => { clearTimeout(tm); if (b) b.close(); no(Error(t)) }, more = () => { clearTimeout(tm); tm = setTimeout(() => bad("the car stopped answering over Bluetooth"), 1000 * (o.patience || 12)) }; b = new Bluetooth(link, Object.assign({}, o, { on: (e, x) => { if (e === "bluetooth-closed") bad("Bluetooth ended"); else if (e === "start") { clearTimeout(tm); ok(x) } else more(); if (o.on) o.on(e, x) } })) }); return { bt: b, port: p } } }

return { Phone, Bluetooth, seal, unseal, plist, unplist, Real, cat, hex, unhex, sleep, N64 } })();
if (typeof module !== "undefined") module.exports = Phone;
