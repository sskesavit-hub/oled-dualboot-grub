// Zero-dependency Node.js PNG generator for the OLED Dual-Boot GRUB2 + Plymouth package.
// Generates crisp antialiased pure-white vector icons, pure #000000 OLED background,
// open horizon-beam 9-slice selector PNGs (no box, no circle), and the 72-frame
// smooth blinking + ghost-echo Ubuntu Plymouth boot splash sequence.

import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import zlib from 'node:zlib';

const ICONS_ONLY = process.argv.includes('--icons-only');
const ROOT = path.dirname(fileURLToPath(import.meta.url));
const GRUB_DIR = path.join(ROOT, 'grub-theme', 'oled-dualboot');
const ICONS_DIR = path.join(GRUB_DIR, 'icons');
const PLY_DIR = path.join(ROOT, 'plymouth-theme', 'oled-ubuntu');
const REFIND_DIR = path.join(ROOT, 'refind-theme', 'oled-dualboot');
const REFIND_ICONS = path.join(REFIND_DIR, 'icons');

fs.mkdirSync(ICONS_DIR, {recursive: true});
fs.mkdirSync(PLY_DIR, {recursive: true});
fs.mkdirSync(REFIND_ICONS, {recursive: true});

// ---- Minimal CRC32 + PNG encoder (RGBA8) ----
const crcTable = new Uint32Array(256);
for (let i = 0; i < 256; i++) {
  let c = i;
  for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
  crcTable[i] = c >>> 0;
}
function crc32(buf) {
  let c = 0xffffffff;
  for (let i = 0; i < buf.length; i++) c = crcTable[(c ^ buf[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
function pngChunk(type, data) {
  const len = Buffer.alloc(4);
  len.writeUInt32BE(data.length, 0);
  const typeBuf = Buffer.from(type, 'ascii');
  const crcBuf = Buffer.alloc(4);
  crcBuf.writeUInt32BE(crc32(Buffer.concat([typeBuf, data])), 0);
  return Buffer.concat([len, typeBuf, data, crcBuf]);
}
function savePng(filePath, width, height, rgba) {
  const stride = width * 4;
  const raw = Buffer.alloc((stride + 1) * height);
  for (let y = 0; y < height; y++) {
    raw[y * (stride + 1)] = 0; // filter byte None
    rgba.copy(raw, y * (stride + 1) + 1, y * stride, (y + 1) * stride);
  }
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0);
  ihdr.writeUInt32BE(height, 4);
  ihdr[8] = 8; // bit depth
  ihdr[9] = 6; // color type RGBA
  ihdr[10] = 0;
  ihdr[11] = 0;
  ihdr[12] = 0;
  const idat = zlib.deflateSync(raw, {level: 9});
  const sig = Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]);
  const out = Buffer.concat([sig, pngChunk('IHDR', ihdr), pngChunk('IDAT', idat), pngChunk('IEND', Buffer.alloc(0))]);
  fs.writeFileSync(filePath, out);
}

// ---- Math & SDF helpers ----
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const smoothstep = (e0, e1, x) => {
  const t = clamp01((x - e0) / (e1 - e0));
  return t * t * (3 - 2 * t);
};
const DEG = Math.PI / 180;

function normalizeAngleDeg(a) {
  let r = a % 360;
  if (r < 0) r += 360;
  return r;
}

// Shortest angular distance in degrees
function angleInArc(angleDeg, startDeg, endDeg) {
  const a = normalizeAngleDeg(angleDeg);
  const s = normalizeAngleDeg(startDeg);
  const e = normalizeAngleDeg(endDeg);
  if (s <= e) return a >= s && a <= e;
  return a >= s || a <= e;
}

function distToArcEdge(px, py, r, startDeg, endDeg) {
  const d = Math.hypot(px, py);
  const angle = Math.atan2(py, px) / DEG;
  if (angleInArc(angle, startDeg, endDeg)) {
    return Math.abs(d - r);
  }
  const sX = r * Math.cos(startDeg * DEG), sY = r * Math.sin(startDeg * DEG);
  const eX = r * Math.cos(endDeg * DEG), eY = r * Math.sin(endDeg * DEG);
  return Math.min(Math.hypot(px - sX, py - sY), Math.hypot(px - eX, py - eY));
}

// Exact Ubuntu Circle-of-Friends SDF with crisp flat radial butt gaps (0°, 120°, 240°)
// Matches the Remotion SVG UbuntuLogo and uploaded reference image 1:1.
function evalUbuntu(x, y, unitAlpha = [1, 1, 1], unitScale = [1, 1, 1], unitGlow = [0, 0, 0]) {
  const ringMid = 54;
  const ringHalf = 11.75;
  const headOrbit = 74;
  const headR = 17.5;
  const cutR = 26;
  const gapHalfWidth = 5.4; // crisp parallel radial gap between arcs

  const units = [
    {angle: 180, start: 120, end: 240}, // 0: left
    {angle: 300, start: 240, end: 360}, // 1: top-right
    {angle: 60, start: 0, end: 120},    // 2: bottom-right
  ];

  // Gap dividing rays sit cleanly at 0° (horizontal right), 120°, 240°
  const gapAngles = [0, 120, 240];

  // Check cutout distance from all 3 heads (keeps circular halos around heads crisp)
  let minCut = Infinity;
  for (const u of units) {
    const hx = headOrbit * Math.cos(u.angle * DEG);
    const hy = headOrbit * Math.sin(u.angle * DEG);
    minCut = Math.min(minCut, Math.hypot(x - hx, y - hy) - cutR);
  }
  const cutMask = smoothstep(-0.9, 0.9, minCut);

  // Parallel straight gap mask at 0°, 120°, 240° (only cuts the outer/right half of each ray)
  let minGapDist = Infinity;
  for (const ga of gapAngles) {
    const cos = Math.cos(ga * DEG), sin = Math.sin(ga * DEG);
    const along = x * cos + y * sin; // projection onto ray direction
    if (along > 0) {
      const perp = Math.abs(-x * sin + y * cos);
      minGapDist = Math.min(minGapDist, perp - gapHalfWidth);
    }
  }
  const gapMask = smoothstep(-0.85, 0.85, minGapDist);

  let outA = 0;
  let outG = 0;

  for (let i = 0; i < 3; i++) {
    const u = units[i];
    const sc = unitScale[i];
    const sx = x / sc;
    const sy = y / sc;

    // Sector ownership by angle (exact 120° wedges cleanly clipped by gapMask)
    const ang = normalizeAngleDeg(Math.atan2(sy, sx) / DEG);
    const inSector = ang >= u.start && ang < u.end;

    const dRing = Math.abs(Math.hypot(sx, sy) - ringMid) - ringHalf;
    const arcAlpha = inSector ? smoothstep(0.9, -0.9, dRing) * gapMask * cutMask * unitAlpha[i] : 0;

    // Head circle SDF
    const hx = headOrbit * Math.cos(u.angle * DEG);
    const hy = headOrbit * Math.sin(u.angle * DEG);
    const dHead = Math.hypot(sx - hx, sy - hy) - headR;
    const headAlpha = smoothstep(0.9, -0.9, dHead) * unitAlpha[i];

    const uA = Math.max(arcAlpha, headAlpha);
    outA = Math.max(outA, uA);

    if (unitGlow[i] > 0.01) {
      const dRingGlow = Math.max(0, distToArcEdge(sx, sy, ringMid, u.start + 6, u.end - 6) - ringHalf);
      const dHeadGlow = Math.max(0, dHead);
      const glowD = Math.min(dRingGlow, dHeadGlow);
      if (glowD < 36) {
        const gFalloff = Math.exp(-glowD * glowD / 90) * 0.34 + Math.exp(-glowD / 5.5) * 0.24;
        outG = Math.max(outG, gFalloff * unitGlow[i] * unitAlpha[i]);
      }
    }
  }

  return [clamp01(outA), clamp01(outG)];
}

// Rounded rect SDF centered at (cx,cy) with half-sizes (hx,hy)
function sdfBox(x, y, cx, cy, hx, hy, r = 0.5) {
  const qx = Math.abs(x - cx) - hx + r;
  const qy = Math.abs(y - cy) - hy + r;
  return Math.hypot(Math.max(qx, 0), Math.max(qy, 0)) + Math.min(Math.max(qx, qy), 0) - r;
}

function evalWindows(x, y) {
  const pane = 66, halfGap = 5, half = pane / 2;
  const panes = [
    [-halfGap - half, -halfGap - half],
    [halfGap + half, -halfGap - half],
    [halfGap + half, halfGap + half],
    [-halfGap - half, halfGap + half],
  ];
  let a = 0;
  for (const [cx, cy] of panes) {
    a = Math.max(a, smoothstep(0.9, -0.9, sdfBox(x, y, cx, cy, half, half, 0.8)));
  }
  return a;
}

function evalGenericLinux(x, y) {
  // Minimalist terminal chevron >_ inside clean rounded ring frame
  const dRing = Math.abs(Math.hypot(x, y) - 64) - 6;
  const ring = smoothstep(0.9, -0.9, dRing);
  const c1 = distToSeg(x, y, -26, -20, -2, 0) - 6;
  const c2 = distToSeg(x, y, -2, 0, -26, 20) - 6;
  const u1 = distToSeg(x, y, 8, 20, 30, 20) - 5.5;
  return Math.max(ring, smoothstep(0.9, -0.9, Math.min(c1, c2, u1)));
}

function distToSeg(px, py, ax, ay, bx, by) {
  const pax = px - ax, pay = py - ay, bax = bx - ax, bay = by - ay;
  const denom = bax * bax + bay * bay;
  const h = denom > 0 ? clamp01((pax * bax + pay * bay) / denom) : 0;
  return Math.hypot(pax - bax * h, pay - bay * h);
}

// Point-in-triangle / signed distance to polygon (for razor-sharp geometric marks)
function sdfPolygon(px, py, pts) {
  let d = Infinity;
  let inside = false;
  for (let i = 0, j = pts.length - 1; i < pts.length; j = i++) {
    const [xi, yi] = pts[i];
    const [xj, yj] = pts[j];
    const segD = distToSeg(px, py, xi, yi, xj, yj);
    if (segD < d) d = segD;
    const intersect = ((yi > py) !== (yj > py)) &&
      (px < ((xj - xi) * (py - yi)) / (yj - yi + 1e-12) + xi);
    if (intersect) inside = !inside;
  }
  return inside ? -d : d;
}

// Arch Linux: crisp sharp A-peak with silky smooth circular arch cutout & notch
function evalArch(x, y) {
  const outer = sdfPolygon(x, y, [
    [0, -72],
    [19, -30],
    [44, 18],
    [70, 68],
    [0, 38],
    [-70, 68],
    [-44, 18],
    [-19, -30],
  ]);
  // Silky rounded arch hole at bottom center
  const archHole = Math.min(
    Math.hypot(x, y - 24) - 18,
    sdfBox(x, y, 0, 42, 18, 22, 0),
  );
  // Signature subtle left notch
  const notch = sdfPolygon(x, y, [[-26, -30], [-10, -20], [-22, -12]]);
  const shape = Math.max(outer, -archHole, -notch);
  return smoothstep(0.9, -0.9, shape);
}

// Fedora: rounded speech-bubble disc with bold lowercase 'f' cutout
function evalFedora(x, y) {
  // Classic Fedora droplet-rounded square (sharp bottom-left corner, round others)
  const dCircle = Math.hypot(x, y) - 66;
  const dCorner = sdfBox(x, y, -34, 34, 32, 32, 10);
  const body = Math.min(dCircle, dCorner);

  // Inner bold 'f' path cutout (vertical stem + curved top-right hook + crossbar)
  const dStem = distToSeg(x, y, -4, 36, -4, -18) - 8.5;
  const dHook = distToArcEdge(x - 16, y + 18, 20, 180, 345) - 8.5;
  const dBar = distToSeg(x, y, -24, 4, 18, 4) - 8;
  // Secondary bottom-left loop accent (classic Fedora infinity cue)
  const dLoop = Math.abs(Math.hypot(x + 20, y - 20) - 16) - 6.5;
  const fCut = Math.min(dStem, dHook, dBar, dLoop);

  return smoothstep(0.9, -0.9, Math.max(body, -fCut));
}

// Debian: smooth tapering spiral swirl
function evalDebian(x, y) {
  let minD = Infinity;
  const steps = 160;
  for (let i = 0; i <= steps; i++) {
    const t = i / steps; // 0 (center tail) -> 1 (outer top-right sweep)
    const angle = (-60 + t * 500) * DEG;
    const radius = 8 + Math.pow(t, 1.15) * 58;
    const thickness = 5 + Math.sin(t * Math.PI) * 5.2;
    const sx = radius * Math.cos(angle);
    const sy = radius * Math.sin(angle);
    const d = Math.hypot(x - sx, y - sy) - thickness;
    if (d < minD) minD = d;
  }
  return smoothstep(0.9, -0.9, minD);
}

// Linux Mint: rounded leaf badge with crisp spaced 'lm' monogram cutout
function evalLinuxMint(x, y) {
  const dBase = sdfBox(x, y, 0, 0, 64, 56, 24);
  const dTopLeft = sdfBox(x, y, -34, -26, 30, 30, 5);
  const body = Math.min(dBase, dTopLeft);

  // Clean recessed outer border ring
  const dRim = Math.abs(sdfBox(x, y, 2, 2, 50, 42, 18)) - 4.5;
  // Crisp well-spaced 'L' and 'm'
  const dL = distToSeg(x, y, -28, -24, -28, 16) - 5;
  const dLBot = distToSeg(x, y, -28, 16, -12, 16) - 5;
  const dM1 = distToSeg(x, y, -2, 16, -2, -5) - 4.8;
  const dM2 = distToSeg(x, y, 14, 16, 14, -5) - 4.8;
  const dM3 = distToSeg(x, y, 30, 16, 30, -5) - 4.8;
  const dTop1 = distToArcEdge(x - 6, y + 5, 8, 180, 360) - 4.8;
  const dTop2 = distToArcEdge(x - 22, y + 5, 8, 180, 360) - 4.8;
  const cut = Math.min(dRim, dL, dLBot, dM1, dM2, dM3, dTop1, dTop2);

  return smoothstep(0.9, -0.9, Math.max(body, -cut));
}

// Pop!_OS: clean solid disc with bold geometric 'P' + '!' mark cutout
function evalPop(x, y) {
  const body = Math.hypot(x, y) - 66;
  // Tilted slight playful 'P' stem + bowl
  const dPStem = distToSeg(x, y, -26, -28, -14, 24) - 8;
  const dPBowl = distToArcEdge(x + 8, y + 10, 16, 250, 110) - 7.5;
  // Bold '!' mark on right
  const dExStem = distToSeg(x, y, 22, -30, 16, 8) - 7.5;
  const dExDot = Math.hypot(x - 14, y - 26) - 7;
  // Thin bottom underline
  const dUnder = distToSeg(x, y, -32, 42, 32, 42) - 4;
  const cut = Math.min(dPStem, dPBowl, dExStem, dExDot, dUnder);
  return smoothstep(0.9, -0.9, Math.max(body, -cut));
}

// Manjaro: iconic 3-block flat geometric 'M' with crisp equal gaps
function evalManjaro(x, y) {
  const topBar = sdfBox(x, y, -22, -44, 38, 16, 1.5);   // upper-left L horizontal bar
  const leftBot = sdfBox(x, y, -44, 16, 16, 44, 1.5);    // left lower pillar (with gap above)
  const leftTop = sdfBox(x, y, -44, -20, 16, 40, 1.5);   // connects into topBar
  const mid = sdfBox(x, y, 0, 14, 16, 46, 1.5);          // center vertical pillar
  const right = sdfBox(x, y, 44, 0, 16, 60, 1.5);        // full-height right pillar
  // Carve crisp 12px horizontal gap separating left upper from left lower pillar
  const leftGap = sdfBox(x, y, -44, -14, 20, 6, 0);
  const leftCombined = Math.min(topBar, Math.max(Math.min(leftTop, leftBot), -leftGap));
  const shape = Math.min(leftCombined, mid, right);
  return smoothstep(0.9, -0.9, shape);
}

// Zorin OS: crisp beveled hexagon split by clean diagonal 'Z' slash
function evalZorin(x, y) {
  const hex = sdfPolygon(x, y, [
    [-34, -58], [34, -58], [66, 0], [34, 58], [-34, 58], [-66, 0],
  ]);
  // Clean bold Z negative-space slash (two parallel horizontal gaps + diagonal)
  const dDiag = distToSeg(x, y, -54, 28, 54, -28) - 10;
  const dTopGap = sdfBox(x, y, 0, -24, 56, 7, 1);
  const dBotGap = sdfBox(x, y, 0, 24, 56, 7, 1);
  const cut = Math.min(dDiag, dTopGap, dBotGap);
  return smoothstep(0.9, -0.9, Math.max(hex, -cut));
}

// openSUSE: clean concentric gecko eye ring with generous spacing
function evalOpenSuse(x, y) {
  const outer = Math.abs(Math.hypot(x, y) - 58) - 8;
  const innerArc = distToArcEdge(x, y, 36, 185, 325) - 6.5;
  const eye = Math.hypot(x - 10, y - 6) - 11.5;
  return smoothstep(0.9, -0.9, Math.min(outer, innerArc, eye));
}

// Kali Linux: minimalist sharp geometric 'K' mark
function evalKali(x, y) {
  const dStem = sdfBox(x, y, -33, 0, 15, 56, 1.5);
  const dUpWing = sdfPolygon(x, y, [[-22, 4], [38, -56], [62, -56], [2, 4]]);
  const dLowWing = sdfPolygon(x, y, [[-20, -8], [62, 56], [34, 56], [-26, 6]]);
  return smoothstep(0.9, -0.9, Math.min(dStem, dUpWing, dLowWing));
}

function evalEfiIcon(x, y) {
  // Minimalist UEFI / firmware microchip (distinct from shutdown power glyph!)
  const die = Math.abs(sdfBox(x, y, 0, 0, 38, 38, 8)) - 6.5;
  const core = sdfBox(x, y, 0, 0, 14, 14, 3);
  let pins = Infinity;
  for (const offset of [-18, 0, 18]) {
    pins = Math.min(pins, sdfBox(x, y, offset, -52, 4.5, 11, 2));
    pins = Math.min(pins, sdfBox(x, y, offset, 52, 4.5, 11, 2));
    pins = Math.min(pins, sdfBox(x, y, -52, offset, 11, 4.5, 2));
    pins = Math.min(pins, sdfBox(x, y, 52, offset, 11, 4.5, 2));
  }
  return smoothstep(0.9, -0.9, Math.min(die, core, pins));
}

function evalRecoveryIcon(x, y) {
  // Minimalist 6-tooth settings gear with hollow center
  const base = Math.hypot(x, y) - 46;
  let teeth = Infinity;
  for (let i = 0; i < 6; i++) {
    const a = i * 60 * DEG;
    const cos = Math.cos(a), sin = Math.sin(a);
    const rx = x * cos + y * sin;
    const ry = -x * sin + y * cos;
    teeth = Math.min(teeth, sdfBox(rx, ry, 50, 0, 12, 10, 3));
  }
  const hole = Math.hypot(x, y) - 20;
  return smoothstep(0.9, -0.9, Math.max(Math.min(base, teeth), -hole));
}

function evalRestartIcon(x, y) {
  // Clean circular reboot arrow with tangent-aligned arrowhead at top-right (315°)
  const dArc = distToArcEdge(x, y, 48, 25, 300) - 7.5;
  // Arrowhead pointing clockwise along tangent at 300°
  const arrow = sdfPolygon(x, y, [
    [22, -62], // top-left base
    [54, -30], // tip pointing clockwise down-right
    [16, -24], // inner-bottom base
  ]);
  return smoothstep(0.9, -0.9, Math.min(dArc, arrow));
}

function evalShutdownIcon(x, y) {
  // Minimalist power-off ring + top bar (slightly tighter than EFI)
  const dArc = distToArcEdge(x, y, 48, 305, 235) - 7;
  const dStem = sdfBox(x, y, 0, -36, 7, 26, 7);
  return smoothstep(0.9, -0.9, Math.min(dArc, dStem));
}

function renderIcon(filePath, size, evalFn, color = [255, 255, 255]) {
  const buf = Buffer.alloc(size * size * 4);
  const scale = 200 / size;
  for (let py = 0; py < size; py++) {
    const y = (py + 0.5) * scale - 100;
    for (let px = 0; px < size; px++) {
      const x = (px + 0.5) * scale - 100;
      const a = evalFn(x, y);
      const idx = (py * size + px) * 4;
      buf[idx] = color[0];
      buf[idx + 1] = color[1];
      buf[idx + 2] = color[2];
      buf[idx + 3] = Math.round(clamp01(a) * 255);
    }
  }
  savePng(filePath, size, size, buf);
}

// ---- 1. Pure OLED #000000 Background (scales cleanly to any resolution) ----
{
  const w = 1920, h = 1080;
  const bg = Buffer.alloc(w * h * 4);
  for (let i = 0; i < w * h * 4; i += 4) {
    bg[i] = 0;
    bg[i + 1] = 0;
    bg[i + 2] = 0;
    bg[i + 3] = 255;
  }
  savePng(path.join(GRUB_DIR, 'background.png'), w, h, bg);
}

// ---- 2. Minimalist DISTINCT OS icons (128x128 crisp white transparent PNGs) ----
renderIcon(path.join(ICONS_DIR, 'ubuntu.png'), 128, (x, y) => evalUbuntu(x, y)[0]);
renderIcon(path.join(ICONS_DIR, 'windows.png'), 128, evalWindows);
renderIcon(path.join(ICONS_DIR, 'arch.png'), 128, evalArch);
renderIcon(path.join(ICONS_DIR, 'fedora.png'), 128, evalFedora);
renderIcon(path.join(ICONS_DIR, 'debian.png'), 128, evalDebian);
renderIcon(path.join(ICONS_DIR, 'linuxmint.png'), 128, evalLinuxMint);
renderIcon(path.join(ICONS_DIR, 'pop.png'), 128, evalPop);
renderIcon(path.join(ICONS_DIR, 'manjaro.png'), 128, evalManjaro);
renderIcon(path.join(ICONS_DIR, 'zorin.png'), 128, evalZorin);
renderIcon(path.join(ICONS_DIR, 'opensuse.png'), 128, evalOpenSuse);
renderIcon(path.join(ICONS_DIR, 'kali.png'), 128, evalKali);
renderIcon(path.join(ICONS_DIR, 'gnu-linux.png'), 128, evalGenericLinux);
renderIcon(path.join(ICONS_DIR, 'linux.png'), 128, evalGenericLinux);
renderIcon(path.join(ICONS_DIR, 'efi.png'), 128, evalEfiIcon);
renderIcon(path.join(ICONS_DIR, 'recovery.png'), 128, evalRecoveryIcon);
renderIcon(path.join(ICONS_DIR, 'restart.png'), 128, evalRestartIcon);
renderIcon(path.join(ICONS_DIR, 'shutdown.png'), 128, evalShutdownIcon);

// Direct brand aliases only (no generic copies!)
fs.copyFileSync(path.join(ICONS_DIR, 'ubuntu.png'), path.join(ICONS_DIR, 'ubuntu-lts.png'));
fs.copyFileSync(path.join(ICONS_DIR, 'pop.png'), path.join(ICONS_DIR, 'pop-os.png'));
fs.copyFileSync(path.join(ICONS_DIR, 'arch.png'), path.join(ICONS_DIR, 'archlinux.png'));
fs.copyFileSync(path.join(ICONS_DIR, 'linuxmint.png'), path.join(ICONS_DIR, 'mint.png'));
for (const winAlias of ['windows11', 'windows10', 'win', 'os-windows']) {
  fs.copyFileSync(path.join(ICONS_DIR, 'windows.png'), path.join(ICONS_DIR, `${winAlias}.png`));
}

// ---- 3. Open Horizon-Beam 9-slice GRUB2 selection indicator (NO box, NO circle!) ----
{
  const blank = (w, h) => Buffer.alloc(w * h * 4); // fully transparent
  savePng(path.join(GRUB_DIR, 'select_c.png'), 4, 4, blank(4, 4));
  savePng(path.join(GRUB_DIR, 'select_n.png'), 4, 4, blank(4, 4));
  savePng(path.join(GRUB_DIR, 'select_w.png'), 4, 4, blank(4, 4));
  savePng(path.join(GRUB_DIR, 'select_e.png'), 4, 4, blank(4, 4));
  savePng(path.join(GRUB_DIR, 'select_nw.png'), 4, 4, blank(4, 4));
  savePng(path.join(GRUB_DIR, 'select_ne.png'), 4, 4, blank(4, 4));
  savePng(path.join(GRUB_DIR, 'select_sw.png'), 4, 4, blank(4, 4));
  savePng(path.join(GRUB_DIR, 'select_se.png'), 4, 4, blank(4, 4));

  // Bottom edge: subtle tapered white horizon hairline + crisp glowing center core
  const sw = 240, sh = 12;
  const sBuf = Buffer.alloc(sw * sh * 4);
  for (let py = 0; py < sh; py++) {
    for (let px = 0; px < sw; px++) {
      const nx = (px - (sw - 1) / 2) / (sw / 2); // -1 .. 1
      const ax = Math.abs(nx);
      const dy = Math.abs(py - 8);
      const lineFade = Math.pow(clamp01(1 - ax), 1.6);
      const hairline = (dy <= 0.8 ? 0.55 : 0) * lineFade;
      const core = ax <= 0.22 ? smoothstep(2.0, 0.2, dy) * 0.95 : 0;
      const glow = Math.exp(-Math.pow((py - 8) / 3.2, 2)) * Math.exp(-Math.pow(ax / 0.28, 2)) * 0.24;
      const a = clamp01(Math.max(hairline, core, glow));
      const idx = (py * sw + px) * 4;
      sBuf[idx] = 255;
      sBuf[idx + 1] = 255;
      sBuf[idx + 2] = 255;
      sBuf[idx + 3] = Math.round(a * 255);
    }
  }
  savePng(path.join(GRUB_DIR, 'select_s.png'), sw, sh, sBuf);

  // Also subtle white/dark bar textures for GRUB countdown progress bar
  const track = Buffer.alloc(4 * 4 * 4);
  for (let i = 0; i < 16 * 4; i += 4) { track[i] = 255; track[i + 1] = 255; track[i + 2] = 255; track[i + 3] = 32; }
  savePng(path.join(GRUB_DIR, 'progress_track.png'), 4, 4, track);

  const fill = Buffer.alloc(4 * 4 * 4);
  for (let i = 0; i < 16 * 4; i += 4) { fill[i] = 255; fill[i + 1] = 255; fill[i + 2] = 255; fill[i + 3] = 235; }
  savePng(path.join(GRUB_DIR, 'progress_fill.png'), 4, 4, fill);
}

// ---- 3b. rEFInd Horizontal Side-by-Side OLED Theme Assets (matches uploaded image 1:1!) ----
{
  // High-res crisp 192x192 OS icons (side-by-side dead center on ANY UEFI laptop!)
  renderIcon(path.join(REFIND_ICONS, 'os_ubuntu.png'), 192, (x, y) => evalUbuntu(x, y)[0]);
  renderIcon(path.join(REFIND_ICONS, 'os_win.png'), 192, evalWindows);
  renderIcon(path.join(REFIND_ICONS, 'os_win8.png'), 192, evalWindows);
  renderIcon(path.join(REFIND_ICONS, 'os_arch.png'), 192, evalArch);
  renderIcon(path.join(REFIND_ICONS, 'os_fedora.png'), 192, evalFedora);
  renderIcon(path.join(REFIND_ICONS, 'os_debian.png'), 192, evalDebian);
  renderIcon(path.join(REFIND_ICONS, 'os_linuxmint.png'), 192, evalLinuxMint);
  renderIcon(path.join(REFIND_ICONS, 'os_pop.png'), 192, evalPop);
  renderIcon(path.join(REFIND_ICONS, 'os_manjaro.png'), 192, evalManjaro);
  renderIcon(path.join(REFIND_ICONS, 'os_zorin.png'), 192, evalZorin);
  renderIcon(path.join(REFIND_ICONS, 'os_opensuse.png'), 192, evalOpenSuse);
  renderIcon(path.join(REFIND_ICONS, 'os_kali.png'), 192, evalKali);
  renderIcon(path.join(REFIND_ICONS, 'os_linux.png'), 192, evalGenericLinux);
  renderIcon(path.join(REFIND_ICONS, 'tool_fwupdate.png'), 64, evalEfiIcon);
  renderIcon(path.join(REFIND_ICONS, 'func_reset.png'), 64, evalRestartIcon);
  renderIcon(path.join(REFIND_ICONS, 'func_shutdown.png'), 64, evalShutdownIcon);
  renderIcon(path.join(REFIND_ICONS, 'func_firmware.png'), 64, evalEfiIcon);

  // selection_big.png (240x240): pure transparent body + crisp open horizon beam right below icon!
  const bSize = 240;
  const bBuf = Buffer.alloc(bSize * bSize * 4);
  for (let py = 0; py < bSize; py++) {
    for (let px = 0; px < bSize; px++) {
      const nx = (px - (bSize - 1) / 2) / 96; // tapered beam spans ~192px under the icon
      const ax = Math.abs(nx);
      const dy = Math.abs(py - 224);
      let a = 0;
      if (ax <= 1 && dy <= 12) {
        const lineFade = Math.pow(clamp01(1 - ax), 1.6);
        const hairline = (dy <= 1.0 ? 0.52 : 0) * lineFade;
        const core = ax <= 0.28 ? smoothstep(2.4, 0.2, dy) * 0.96 : 0;
        const glow = Math.exp(-Math.pow((py - 224) / 3.8, 2)) * Math.exp(-Math.pow(ax / 0.34, 2)) * 0.22;
        a = clamp01(Math.max(hairline, core, glow));
      }
      const idx = (py * bSize + px) * 4;
      bBuf[idx] = 255; bBuf[idx + 1] = 255; bBuf[idx + 2] = 255;
      bBuf[idx + 3] = Math.round(a * 255);
    }
  }
  savePng(path.join(REFIND_DIR, 'selection_big.png'), bSize, bSize, bBuf);

  // selection_small.png (80x80): minimal crisp dot underline for bottom utility tools
  const smSize = 80;
  const smBuf = Buffer.alloc(smSize * smSize * 4);
  for (let py = 0; py < smSize; py++) {
    for (let px = 0; px < smSize; px++) {
      const dx = Math.abs(px - (smSize - 1) / 2);
      const dy = Math.abs(py - 72);
      const a = dx <= 16 ? smoothstep(2.0, 0.2, dy) * 0.9 : 0;
      const idx = (py * smSize + px) * 4;
      smBuf[idx] = 255; smBuf[idx + 1] = 255; smBuf[idx + 2] = 255;
      smBuf[idx + 3] = Math.round(clamp01(a) * 255);
    }
  }
  savePng(path.join(REFIND_DIR, 'selection_small.png'), smSize, smSize, smBuf);

  // Copy pure #000000 background for rEFInd
  fs.copyFileSync(path.join(GRUB_DIR, 'background.png'), path.join(REFIND_DIR, 'background.png'));
}

// ---- 4. Plymouth Animated Ubuntu Boot Splash (72 crisp 280x280 frames) ----
// Plays smoothly at ~30fps (2.4s):
//   - Smooth raised-cosine 1 -> 2 -> 3 clockwise blink ONCE with soft white glow
//   - Two faint ghost-echo silhouette ripples radiating outward into pure black
//   - Clean solid hold
if (!ICONS_ONLY) {
  const FRAMES = 72;
  const SIZE = 280;
  const VIEW_SPAN = 390; // leaves generous room for ghost-echo ripple expansion
  const scale = VIEW_SPAN / SIZE;

  function blinkWave(tSec, index) {
    const start = 0.25 + index * 0.16;
    const dur = 0.44;
    const u = (tSec - start) / dur;
    if (u < 0 || u > 1) return {alpha: 1, scale: 1, glow: 0};
    const isDip = u <= 0.58;
    const dip = 0.5 - 0.5 * Math.cos(Math.min(1, u / 0.58) * Math.PI * 2);
    const alpha = isDip ? 1 - 0.68 * dip : 1;
    const gWave = u >= 0.22 ? Math.sin(((u - 0.22) / 0.78) * Math.PI) : 0;
    const glow = Math.pow(Math.max(0, gWave), 1.4) * 0.78;
    const sc = 1 - 0.04 * (isDip ? dip : 0) + 0.03 * glow;
    return {alpha, scale: sc, glow};
  }

  for (let f = 0; f < FRAMES; f++) {
    const tSec = f / 30;
    const u0 = blinkWave(tSec, 0);
    const u1 = blinkWave(tSec, 1);
    const u2 = blinkWave(tSec, 2);

    // Two ghost-echo silhouette ripples starting near crest of blink 3
    const echoes = [
      {start: 0.72, dur: 0.85, maxS: 1.56, peakA: 0.24},
      {start: 0.94, dur: 0.9, maxS: 1.88, peakA: 0.13},
    ].map((e) => {
      const p = (tSec - e.start) / e.dur;
      if (p <= 0 || p >= 1) return null;
      const eased = 1 - Math.pow(1 - p, 3);
      const a = p < 0.18 ? (p / 0.18) * e.peakA : (1 - (p - 0.18) / 0.82) * e.peakA;
      return {sc: 1.04 + eased * (e.maxS - 1.04), a};
    }).filter(Boolean);

    const buf = Buffer.alloc(SIZE * SIZE * 4);
    for (let py = 0; py < SIZE; py++) {
      const y = (py + 0.5) * scale - VIEW_SPAN / 2;
      for (let px = 0; px < SIZE; px++) {
        const x = (px + 0.5) * scale - VIEW_SPAN / 2;
        let [a, g] = evalUbuntu(x, y, [u0.alpha, u1.alpha, u2.alpha], [u0.scale, u1.scale, u2.scale], [u0.glow, u1.glow, u2.glow]);
        for (const e of echoes) {
          const [ea] = evalUbuntu(x / e.sc, y / e.sc);
          a = Math.max(a, ea * e.a);
        }
        const total = clamp01(Math.max(a, g));
        const idx = (py * SIZE + px) * 4;
        buf[idx] = 255;
        buf[idx + 1] = 255;
        buf[idx + 2] = 255;
        buf[idx + 3] = Math.round(total * 255);
      }
    }
    const name = `frame-${String(f).padStart(2, '0')}.png`;
    savePng(path.join(PLY_DIR, name), SIZE, SIZE, buf);
  }
}

console.log('Generated OLED Dual-Boot GRUB2 + Plymouth assets successfully.');
