// Zero-dependency Node.js animated GIF89a generator for README preview.
// Renders our exact OLED dual-boot choreography (pure #000 black, Ubuntu + Windows 11,
// open velocity-stretched horizon beam, single smooth raised-cosine 1-2-3 / 1-2-3-4
// glow blinks after landing, centered boot handoff + twin ghost-echo silhouette ripples).

import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';

const ROOT = path.dirname(fileURLToPath(import.meta.url));
const OUT_GIF = path.join(ROOT, 'preview.gif');

const W = 640;
const H = 360;
const FPS = 20;
const DURATION = 6.2; // seconds
const TOTAL_FRAMES = Math.round(DURATION * FPS);
const DELAY_CS = Math.round(100 / FPS); // centiseconds per frame (5 = 20fps)

// 64-level grayscale palette (true #000000 black at index 0, pure #FFFFFF white at index 63)
const PAL_BITS = 6;
const PAL_SIZE = 1 << PAL_BITS; // 64 colors

// ---- GIF89a LZW encoder (variable code size, clear code reset) ----
function lzwEncode(indices, minCodeSize = 6) {
  const clearCode = 1 << minCodeSize;
  const eoiCode = clearCode + 1;
  let codeSize = minCodeSize + 1;
  let nextCode = eoiCode + 1;
  const maxTable = 4096;

  // Fast Map with numeric key = (prefix << 8) | suffix
  let table = new Map();

  const outBytes = [];
  let bitBuf = 0;
  let bitCount = 0;

  function emit(code) {
    bitBuf |= code << bitCount;
    bitCount += codeSize;
    while (bitCount >= 8) {
      outBytes.push(bitBuf & 0xff);
      bitBuf >>>= 8;
      bitCount -= 8;
    }
  }

  emit(clearCode);
  let prefix = indices[0];
  for (let i = 1; i < indices.length; i++) {
    const suffix = indices[i];
    const key = (prefix << 8) | suffix;
    const hit = table.get(key);
    if (hit !== undefined) {
      prefix = hit;
    } else {
      emit(prefix);
      if (nextCode < maxTable) {
        table.set(key, nextCode++);
        if (nextCode > (1 << codeSize) && codeSize < 12) codeSize++;
      } else {
        emit(clearCode);
        table = new Map();
        codeSize = minCodeSize + 1;
        nextCode = eoiCode + 1;
      }
      prefix = suffix;
    }
  }
  emit(prefix);
  emit(eoiCode);
  if (bitCount > 0) outBytes.push(bitBuf & 0xff);
  return Buffer.from(outBytes);
}

function writeSubBlocks(chunks, buf) {
  let off = 0;
  while (off < buf.length) {
    const len = Math.min(255, buf.length - off);
    chunks.push(Buffer.from([len]));
    chunks.push(buf.subarray(off, off + len));
    off += len;
  }
  chunks.push(Buffer.from([0]));
}

function createGifWriter(w, h) {
  const chunks = [];
  // Header + Logical Screen Descriptor (GCT flag=1, color res=7, sort=0, size=PAL_BITS-1)
  const lsd = Buffer.alloc(13);
  lsd.write('GIF89a', 0, 'ascii');
  lsd.writeUInt16LE(w, 6);
  lsd.writeUInt16LE(h, 8);
  lsd[10] = 0x80 | ((PAL_BITS - 1) << 4) | (PAL_BITS - 1);
  lsd[11] = 0;
  lsd[12] = 0;
  chunks.push(lsd);

  // Global Color Table: 64 exact linear grayscale steps (#000000 -> #FFFFFF)
  const gct = Buffer.alloc(PAL_SIZE * 3);
  for (let i = 0; i < PAL_SIZE; i++) {
    const v = Math.round((i / (PAL_SIZE - 1)) * 255);
    gct[i * 3] = v;
    gct[i * 3 + 1] = v;
    gct[i * 3 + 2] = v;
  }
  chunks.push(gct);

  // Netscape 2.0 Application Extension for infinite looping
  chunks.push(Buffer.from([
    0x21, 0xff, 0x0b,
    0x4e, 0x45, 0x54, 0x53, 0x43, 0x41, 0x50, 0x45, 0x32, 0x2e, 0x30,
    0x03, 0x01, 0x00, 0x00, 0x00,
  ]));

  return {
    addFrame(indices, delayCs) {
      // Graphics Control Extension
      const gce = Buffer.alloc(8);
      gce[0] = 0x21; gce[1] = 0xf9; gce[2] = 0x04;
      gce[3] = 0x04; // disposal 1 (do not dispose)
      gce.writeUInt16LE(delayCs, 4);
      gce[6] = 0; gce[7] = 0;
      chunks.push(gce);

      // Image Descriptor
      const desc = Buffer.alloc(10);
      desc[0] = 0x2c;
      desc.writeUInt16LE(0, 1); desc.writeUInt16LE(0, 3);
      desc.writeUInt16LE(w, 5); desc.writeUInt16LE(h, 7);
      desc[9] = 0;
      chunks.push(desc);

      chunks.push(Buffer.from([PAL_BITS])); // LZW min code size = 6
      writeSubBlocks(chunks, lzwEncode(indices, PAL_BITS));
    },
    finish() {
      chunks.push(Buffer.from([0x3b]));
      return Buffer.concat(chunks);
    },
  };
}

// ---- Math & SDF helpers ----
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const lerp = (a, b, t) => a + (b - a) * t;
const easeOutExpo = (t) => (t >= 1 ? 1 : 1 - Math.pow(2, -10 * t));
const easeInOutCubic = (t) => (t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2);
const smoothstep = (e0, e1, x) => {
  const t = clamp01((x - e0) / (e1 - e0));
  return t * t * (3 - 2 * t);
};
const DEG = Math.PI / 180;
const normDeg = (a) => ((a % 360) + 360) % 360;

function angleInArc(angleDeg, s, e) {
  const a = normDeg(angleDeg), ns = normDeg(s), ne = normDeg(e);
  return ns <= ne ? a >= ns && a <= ne : a >= ns || a <= ne;
}
function distToArc(px, py, r, s, e) {
  const ang = Math.atan2(py, px) / DEG;
  if (angleInArc(ang, s, e)) return Math.abs(Math.hypot(px, py) - r);
  return Math.min(
    Math.hypot(px - r * Math.cos(s * DEG), py - r * Math.sin(s * DEG)),
    Math.hypot(px - r * Math.cos(e * DEG), py - r * Math.sin(e * DEG)),
  );
}
function sdfBox(x, y, cx, cy, hx, hy, r = 0.5) {
  const qx = Math.abs(x - cx) - hx + r;
  const qy = Math.abs(y - cy) - hy + r;
  return Math.hypot(Math.max(qx, 0), Math.max(qy, 0)) + Math.min(Math.max(qx, qy), 0) - r;
}

function evalUbuntu(x, y, uA = [1, 1, 1], uS = [1, 1, 1], uG = [0, 0, 0]) {
  const ringMid = 54, ringHalf = 11.75, headOrbit = 74, headR = 17.5, cutR = 26, gapHalf = 5.4;
  const units = [
    {angle: 180, start: 120, end: 240},
    {angle: 300, start: 240, end: 360},
    {angle: 60, start: 0, end: 120},
  ];
  let minCut = Infinity;
  for (const u of units) {
    minCut = Math.min(minCut, Math.hypot(x - headOrbit * Math.cos(u.angle * DEG), y - headOrbit * Math.sin(u.angle * DEG)) - cutR);
  }
  const cutMask = smoothstep(-1.1, 1.1, minCut);

  let minGap = Infinity;
  for (const ga of [0, 120, 240]) {
    const c = Math.cos(ga * DEG), s = Math.sin(ga * DEG);
    if (x * c + y * s > 0) minGap = Math.min(minGap, Math.abs(-x * s + y * c) - gapHalf);
  }
  const gapMask = smoothstep(-1.0, 1.0, minGap);

  let outA = 0, outG = 0;
  for (let i = 0; i < 3; i++) {
    const u = units[i], sc = uS[i], sx = x / sc, sy = y / sc;
    const ang = normDeg(Math.atan2(sy, sx) / DEG);
    const inSec = ang >= u.start && ang < u.end;
    const dRing = Math.abs(Math.hypot(sx, sy) - ringMid) - ringHalf;
    const arcA = inSec ? smoothstep(1.2, -1.2, dRing) * gapMask * cutMask * uA[i] : 0;
    const hx = headOrbit * Math.cos(u.angle * DEG), hy = headOrbit * Math.sin(u.angle * DEG);
    const dHead = Math.hypot(sx - hx, sy - hy) - headR;
    const headA = smoothstep(1.2, -1.2, dHead) * uA[i];
    outA = Math.max(outA, arcA, headA);

    if (uG[i] > 0.01) {
      const gD = Math.min(Math.max(0, distToArc(sx, sy, ringMid, u.start + 6, u.end - 6) - ringHalf), Math.max(0, dHead));
      if (gD < 34) {
        const gf = Math.exp(-(gD * gD) / 85) * 0.34 + Math.exp(-gD / 5.5) * 0.24;
        outG = Math.max(outG, gf * uG[i] * uA[i]);
      }
    }
  }
  return [clamp01(outA), clamp01(outG)];
}

function evalWindows(x, y, pA = [1, 1, 1, 1], pS = [1, 1, 1, 1], pG = [0, 0, 0, 0]) {
  const pane = 66, halfGap = 5, half = pane / 2;
  const panes = [
    [-halfGap - half, -halfGap - half], // 0: TL
    [halfGap + half, -halfGap - half],  // 1: TR
    [halfGap + half, halfGap + half],   // 2: BR
    [-halfGap - half, halfGap + half],  // 3: BL
  ];
  let outA = 0, outG = 0;
  for (let i = 0; i < 4; i++) {
    const [cx, cy] = panes[i], sc = pS[i];
    const sx = (x - cx) / sc + cx, sy = (y - cy) / sc + cy;
    const d = sdfBox(sx, sy, cx, cy, half, half, 0.8);
    outA = Math.max(outA, smoothstep(1.2, -1.2, d) * pA[i]);
    if (pG[i] > 0.01 && d < 32) {
      const gd = Math.max(0, d);
      const gf = Math.exp(-(gd * gd) / 90) * 0.34 + Math.exp(-gd / 5.5) * 0.24;
      outG = Math.max(outG, gf * pG[i] * pA[i]);
    }
  }
  return [clamp01(outA), clamp01(outG)];
}

function blinkWave(t, start, index, step, dur) {
  const u = (t - (start + index * step)) / dur;
  if (u < 0 || u > 1) return {a: 1, s: 1, g: 0};
  const isDip = u <= 0.58;
  const dip = 0.5 - 0.5 * Math.cos(Math.min(1, u / 0.58) * Math.PI * 2);
  const a = isDip ? 1 - 0.68 * dip : 1;
  const gw = u >= 0.22 ? Math.sin(((u - 0.22) / 0.78) * Math.PI) : 0;
  const g = Math.pow(Math.max(0, gw), 1.4) * 0.78;
  return {a, s: 1 - 0.04 * (isDip ? dip : 0) + 0.03 * g, g};
}

// ---- Render animation frames ----
const writer = createGifWriter(W, H);
const cxScreen = W / 2;
const cyScreen = H / 2 - 4;
const ICON_OFFSET = 98;
const VIEW_SCALE = 200 / 98; // icon visual diameter ~98px on 640x360

const indices = new Uint8Array(W * H);

for (let f = 0; f < TOTAL_FRAMES; f++) {
  const t = f / FPS;

  // Fade in / out cleanly
  const master = smoothstep(0.0, 0.38, t) * (1 - smoothstep(5.78, 6.16, t));

  // Selector index: 0 (Ubuntu) -> 1 (Windows) -> 0 (Ubuntu)
  const toWin = easeInOutCubic(clamp01((t - 1.15) / 0.42));
  const backUbu = easeInOutCubic(clamp01((t - 2.75) / 0.42));
  const sel = clamp01(toWin - backUbu);
  const midFlight = 1 - Math.abs(sel - 0.5) * 2;

  // Post-confirm glide to center (starts at 4.10s)
  const centerGlide = easeOutExpo(clamp01((t - 4.12) / 0.55));
  const chromeAlpha = smoothstep(0.32, 0.65, t) * (1 - smoothstep(3.98, 4.28, t));

  // Logo positions & scales
  const ubuX = cxScreen + lerp(-ICON_OFFSET, 0, centerGlide);
  const winX = cxScreen + ICON_OFFSET + centerGlide * 26;
  const ubuY = cyScreen + lerp(3 - 6 * (1 - sel), 0, centerGlide);
  const winY = cyScreen + (3 - 6 * sel);

  const ubuScale = lerp(0.92 + 0.14 * (1 - sel), 1.12, centerGlide);
  const winScale = 0.92 + 0.14 * sel;

  const ubuOpacity = lerp(0.3, 1.0, 1 - sel);
  const winOpacity = lerp(0.3, 1.0, sel) * (1 - smoothstep(3.96, 4.3, t));

  // Single smooth blink strictly after selector lands on each icon + once at center
  const uBlinkList = [
    [3.18, 0.15, 0.42],
    [4.62, 0.16, 0.44],
  ];
  const uA = [1, 1, 1], uS = [1, 1, 1], uG = [0, 0, 0];
  for (const [st, step, dur] of uBlinkList) {
    for (let i = 0; i < 3; i++) {
      const b = blinkWave(t, st, i, step, dur);
      uA[i] = Math.min(uA[i], b.a);
      if (b.g > uG[i]) { uG[i] = b.g; uS[i] = b.s; }
    }
  }

  const wA = [1, 1, 1, 1], wS = [1, 1, 1, 1], wG = [0, 0, 0, 0];
  for (let i = 0; i < 4; i++) {
    const b = blinkWave(t, 1.58, i, 0.13, 0.38);
    wA[i] = b.a; wS[i] = b.s; wG[i] = b.g;
  }

  // Two ghost-echo silhouette ripples radiating from centered Ubuntu
  const echoes = [
    {start: 4.86, dur: 0.85, maxS: 1.56, peak: 0.24},
    {start: 5.08, dur: 0.9, maxS: 1.88, peak: 0.13},
  ].map((e) => {
    const p = (t - e.start) / e.dur;
    if (p <= 0 || p >= 1) return null;
    const ep = 1 - Math.pow(1 - p, 3);
    const a = p < 0.18 ? (p / 0.18) * e.peak : (1 - (p - 0.18) / 0.82) * e.peak;
    return {sc: 1.05 + ep * (e.maxS - 1.05), a};
  }).filter(Boolean);

  // Beam position & velocity stretch
  const beamX = cxScreen + lerp(-ICON_OFFSET, ICON_OFFSET, sel);
  const beamY = cyScreen + 66;
  const beamHalfW = 48 * (1 + midFlight * 0.9);
  const coreHalfW = 16 * (1 + midFlight * 0.9);

  // Minimal halo center
  const haloX = lerp(beamX, cxScreen, centerGlide);

  // Rasterize frame into 64-level grayscale buffer
  for (let py = 0; py < H; py++) {
    for (let px = 0; px < W; px++) {
      let lum = 0;

      // Whisper-tight OLED radial halo (minimal fog)
      const hd = Math.hypot(px - haloX, py - cyScreen);
      if (hd < 125) {
        const hAmt = Math.pow(1 - hd / 125, 2) * 0.055 * (chromeAlpha + centerGlide * 0.85);
        lum = Math.max(lum, hAmt);
      }

      // Subtle center vertical hairline divider
      if (chromeAlpha > 0.01 && Math.abs(px - cxScreen) < 0.65 && Math.abs(py - cyScreen) < 30) {
        lum = Math.max(lum, 0.16 * (1 - Math.abs(py - cyScreen) / 30) * chromeAlpha);
      }

      // Open horizon beam (tapered hairline + bright center core)
      if (chromeAlpha > 0.01) {
        const dx = Math.abs(px - beamX);
        const dy = Math.abs(py - beamY);
        if (dx < beamHalfW && dy < 12) {
          const lineFade = Math.pow(clamp01(1 - dx / beamHalfW), 1.5);
          if (dy < 0.9) lum = Math.max(lum, 0.45 * lineFade * chromeAlpha);
          if (dx < coreHalfW && dy < 1.3) lum = Math.max(lum, 0.96 * chromeAlpha);
          const bglow = Math.exp(-(dy * dy) / 14) * Math.exp(-(dx * dx) / (coreHalfW * coreHalfW * 1.4)) * 0.16;
          lum = Math.max(lum, bglow * chromeAlpha);
        }
      }

      // Ghost-echo ripples behind centered Ubuntu
      for (const e of echoes) {
        const ex = (px - cxScreen) * (VIEW_SCALE / (ubuScale * e.sc));
        const ey = (py - cyScreen) * (VIEW_SCALE / (ubuScale * e.sc));
        if (Math.hypot(ex, ey) < 105) {
          const [ea] = evalUbuntu(ex, ey);
          lum = Math.max(lum, ea * e.a);
        }
      }

      // Ubuntu icon
      const ux = (px - ubuX) * (VIEW_SCALE / ubuScale);
      const uy = (py - ubuY) * (VIEW_SCALE / ubuScale);
      if (Math.hypot(ux, uy) < 130) {
        const [ua, ug] = evalUbuntu(ux, uy, uA, uS, uG);
        lum = Math.max(lum, Math.max(ua, ug) * ubuOpacity);
      }

      // Windows 11 icon
      if (winOpacity > 0.01) {
        const wx = (px - winX) * (VIEW_SCALE / winScale);
        const wy = (py - winY) * (VIEW_SCALE / winScale);
        if (Math.abs(wx) < 120 && Math.abs(wy) < 120) {
          const [wa, wg] = evalWindows(wx, wy, wA, wS, wG);
          lum = Math.max(lum, Math.max(wa, wg) * winOpacity);
        }
      }

      indices[py * W + px] = Math.round(clamp01(lum * master) * (PAL_SIZE - 1));
    }
  }

  writer.addFrame(indices, DELAY_CS);
  if ((f + 1) % 25 === 0 || f + 1 === TOTAL_FRAMES) {
    console.log(`  Rendered frame ${f + 1}/${TOTAL_FRAMES}`);
  }
}

const gif = writer.finish();
fs.writeFileSync(OUT_GIF, gif);
console.log(`Saved ${OUT_GIF} (${(gif.length / 1024).toFixed(1)} KB)`);
