// The middle display of the instrument cluster, drawn from the messages the HMI sends to it: "[car] cluster <unit> <function> <kind> <bytes>".
// Unit 40 is the telephone, 49 audio, 50 navigation. The look is this emulator's own; a real cluster has its own pages and fonts and
// cuts long texts in its own way, which only the car shows.
"use strict";
class Cluster {
  constructor(canvas) { this.c = canvas; this.g = canvas.getContext("2d"); this.v = {}; this.text = ["", "", "", ""]; this.calls = []; this.names = []; this.turn = null; this.draw() }
  static read(hex) { // the messages' building blocks: numbers low byte first, texts with their length in front
    const b = new Uint8Array((hex || "").match(/../g)?.map(x => parseInt(x, 16)) || []); let p = 0;
    return { u8: () => b[p++] ?? 0, u16() { return this.u8() | this.u8() << 8 }, u32() { return this.u16() + this.u16() * 65536 }, get left() { return b.length - p },
      str() { let n = this.u8(); if (n > 127) n = (n & 127) << 8 | this.u8(); const s = new TextDecoder().decode(b.subarray(p, p + n)).replace(/\uf861/g, "MHz").replace(/[\ue000-\uf8ff]/g, ""); p += n; return s } };
  }
  hear(a) {
    const [unit, fn, kind, hex] = a; if (+kind !== 7) return; const r = Cluster.read(hex);
    switch (unit + "/" + fn) {
      case "49/21": { const t = [r.str()]; r.u8(); r.u16(); for (let k = 0; k < 3; k++) { t.push(r.str()); r.u8() } this.text = t; break }
      case "49/17": this.source = r.str(); break;
      case "49/18": this.vol = r.u8(); break;
      case "50/17": this.route = r.u8(); break;
      case "50/18": this.dist = r.u32(); this.unit = r.u8(); this.bar = r.u8() === 1 ? r.u8() : -1; break;
      case "50/20": this.road = r.str(); break;
      case "50/21": this.todo = r.u32(); this.tunit = r.u8(); break;
      case "50/22": { const f = r.u8(), m = r.u8(), h = r.u8(); this.when = f >> 4 === 15 || h > 23 ? "" : (f >> 4 ? "" : "in ") + h + ":" + String(m).padStart(2, "0"); break }
      case "50/23": this.turn = { what: r.u8(), way: r.u8() }; break;
      case "40/22": this.calls = Array.from({ length: 7 }, () => { const x = r.u8(); return { state: x >> 4, may: r.u8() } }); break;
      case "40/23": this.names = Array.from({ length: 7 }, () => { const n = r.str(), t = r.str(); r.u8(); return n || t }); break;
      default: return;
    }
    this.draw();
  }
  static far(d, u) { if (d == null || d >= 0xffffffff || u === 255) return ""; const v = d / 10; return (v >= 10 || Number.isInteger(v) ? Math.round(v) : v.toFixed(1)) + " " + (["m", "km", "yd", "ft", "mi", "/4 mi"][u] || "") }
  arrow(x, y, t) { // direction: 256 steps, anticlockwise from straight on
    const g = this.g, w = t.way / 256 * 2 * Math.PI, round = t.what >= 21 && t.what <= 24, sx = -Math.sin(w), sy = -Math.cos(w); g.save(); g.translate(x, y); g.lineCap = g.lineJoin = "round"; g.lineWidth = 9; g.strokeStyle = g.fillStyle = "#fff";
    if (t.what === 3 || t.what === 4) { g.beginPath(); g.moveTo(-14, 30); g.lineTo(-14, -28); g.stroke(); g.fillRect(-12, -30, 34, 24) }
    else {
      const uturn = t.what === 25; g.beginPath(); g.moveTo(uturn ? 14 : 0, 34);
      if (uturn) { g.lineTo(14, -6); g.arc(0, -6, 14, 0, Math.PI, true); g.lineTo(-14, 14); g.stroke(); this.tip(-14, 24, Math.PI) }
      else { if (round) { g.lineTo(0, 14); g.moveTo(14, 0); g.arc(0, 0, 14, 0, 2 * Math.PI) } else g.lineTo(0, 0); const a = round ? 14 : 0; g.moveTo(a * sx, a * sy); g.lineTo(28 * sx, 28 * sy); g.stroke(); this.tip(36 * sx, 36 * sy, -w) }
    }
    g.restore();
  }
  tip(x, y, a) { const g = this.g; g.save(); g.translate(x, y); g.rotate(a); g.beginPath(); g.moveTo(0, -8); g.lineTo(13, 10); g.lineTo(-13, 10); g.fill(); g.restore() }
  line(s, x, y, size, col, w, bold) { const g = this.g; g.font = (bold ? "600 " : "") + size + "px system-ui, sans-serif"; g.fillStyle = col; let t = s || ""; if (g.measureText(t).width > w) { while (t && g.measureText(t + "…").width > w) t = t.slice(0, -1); t += "…" } g.fillText(t, x, y); this.said.push(s) }
  draw() {
    const g = this.g, W = this.c.width, H = this.c.height; this.said = []; g.fillStyle = "#05070a"; g.fillRect(0, 0, W, H); g.textBaseline = "alphabetic"; g.textAlign = "left";
    const k = this.calls.findIndex(c => c.state), busy = this.turn && this.turn.what > 1;
    if (busy) {
      this.arrow(58, 62, this.turn); this.line(Cluster.far(this.dist, this.unit), 120, 52, 30, "#fff", W - 130, 1); this.line(this.road, 120, 82, 18, "#cfd8e3", W - 130);
      if (this.bar >= 0) { g.fillStyle = "#26323f"; g.fillRect(14, 112, W - 28, 5); g.fillStyle = "#e8b339"; g.fillRect(14, 112, (W - 28) * Math.min(100, this.bar) / 100, 5) }
      this.line([Cluster.far(this.todo, this.tunit), this.when].filter(Boolean).join("   "), 120, 104, 14, "#8fa0b3", W - 130);
    } else this.line("No route in the cluster", 14, 62, 16, "#5d6b7a", W - 28);
    g.fillStyle = "#1b2530"; g.fillRect(0, 126, W, 1);
    if (k >= 0) { const c = this.calls[k]; this.line(this.names[k] || "Unknown", 14, 156, 22, "#fff", W - 28, 1); this.line({ 1: "calls", 2: "Call running", 3: "Dialling", 4: "Ends", 5: "On hold", 7: "Busy" }[c.state] || "Call", 14, 180, 15, "#7fd18b", W - 28) }
    else { const t = this.text.filter(Boolean); this.line(t[0] || this.source || "", 14, 154, 20, "#fff", W - 28, 1); this.line(t.slice(1).join(" · "), 14, 180, 15, "#cfd8e3", W - 28) }
    this.c.setAttribute("aria-label", "Instrument cluster: " + this.said.filter(Boolean).join(", "));
  }
}
