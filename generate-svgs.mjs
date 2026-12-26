// Zero-dependency SVG vector master generator.
// Saves infinite-resolution pure <svg> vector files into assets-svg/ so icons
// never lose quality at any scale (1080p, 1440p, 4K, 8K, HiDPI, or print).

import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';

const ROOT = path.dirname(fileURLToPath(import.meta.url));
const SVG_DIR = path.join(ROOT, 'assets-svg');
fs.mkdirSync(SVG_DIR, {recursive: true});

const wrap = (inner, w = 200, h = 200) =>
  `<?xml version="1.0" encoding="UTF-8"?>\n` +
  `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${w} ${h}" width="${w}" height="${h}">\n` +
  `${inner}\n` +
  `</svg>\n`;

const svgs = {
  'ubuntu.svg': wrap(`  <defs>
    <mask id="ubuntu-cut">
      <rect width="200" height="200" fill="#fff"/>
      <circle cx="26" cy="100" r="26" fill="#000"/>
      <circle cx="137" cy="35.914" r="26" fill="#000"/>
      <circle cx="137" cy="164.086" r="26" fill="#000"/>
    </mask>
  </defs>
  <g mask="url(#ubuntu-cut)">
    <path d="M 68.259 143.687 A 54 54 0 0 1 68.259 56.313" fill="none" stroke="#fff" stroke-width="23.5"/>
    <path d="M 78.037 50.67 A 54 54 0 0 1 153.704 94.356" fill="none" stroke="#fff" stroke-width="23.5"/>
    <path d="M 153.704 105.644 A 54 54 0 0 1 78.037 149.33" fill="none" stroke="#fff" stroke-width="23.5"/>
  </g>
  <circle cx="26" cy="100" r="17.5" fill="#fff"/>
  <circle cx="137" cy="35.914" r="17.5" fill="#fff"/>
  <circle cx="137" cy="164.086" r="17.5" fill="#fff"/>`),

  'windows.svg': wrap(`  <rect x="29" y="29" width="66" height="66" rx="0.8" fill="#fff"/>
  <rect x="105" y="29" width="66" height="66" rx="0.8" fill="#fff"/>
  <rect x="29" y="105" width="66" height="66" rx="0.8" fill="#fff"/>
  <rect x="105" y="105" width="66" height="66" rx="0.8" fill="#fff"/>`),

  'arch.svg': wrap(`  <defs>
    <mask id="arch-cut">
      <rect width="200" height="200" fill="#fff"/>
      <path d="M 82 164 L 82 124 A 18 18 0 0 1 118 124 L 118 164 Z" fill="#000"/>
      <polygon points="74,70 90,80 78,88" fill="#000"/>
    </mask>
  </defs>
  <polygon points="100,28 119,70 144,118 170,168 100,138 30,168 56,118 81,70" fill="#fff" mask="url(#arch-cut)"/>`),

  'fedora.svg': wrap(`  <defs>
    <mask id="fedora-cut">
      <rect width="200" height="200" fill="#fff"/>
      <path d="M 96 136 L 96 82 A 20 20 0 0 1 135 76" fill="none" stroke="#000" stroke-width="17" stroke-linecap="round"/>
      <line x1="76" y1="104" x2="118" y2="104" stroke="#000" stroke-width="16" stroke-linecap="round"/>
      <circle cx="80" cy="120" r="16" fill="none" stroke="#000" stroke-width="13"/>
    </mask>
  </defs>
  <g mask="url(#fedora-cut)">
    <circle cx="100" cy="100" r="66" fill="#fff"/>
    <rect x="34" y="102" width="64" height="64" rx="10" fill="#fff"/>
  </g>`),

  'debian.svg': wrap(`  <path fill="#fff" d="${(() => {
    const steps = 120;
    const pts = [];
    for (let i = 0; i <= steps; i++) {
      const t = i / steps;
      const a = (-60 + t * 500) * Math.PI / 180;
      const r = 8 + Math.pow(t, 1.15) * 58;
      pts.push([100 + r * Math.cos(a), 100 + r * Math.sin(a), 5 + Math.sin(t * Math.PI) * 5.2]);
    }
    const left = [], right = [];
    for (let i = 0; i < pts.length; i++) {
      const p0 = pts[Math.max(0, i - 1)];
      const p1 = pts[Math.min(pts.length - 1, i + 1)];
      const dx = p1[0] - p0[0], dy = p1[1] - p0[1];
      const len = Math.hypot(dx, dy) || 1;
      const nx = -dy / len, ny = dx / len;
      left.push(`${(pts[i][0] + nx * pts[i][2]).toFixed(1)},${(pts[i][1] + ny * pts[i][2]).toFixed(1)}`);
      right.unshift(`${(pts[i][0] - nx * pts[i][2]).toFixed(1)},${(pts[i][1] - ny * pts[i][2]).toFixed(1)}`);
    }
    return `M ${left.join(' L ')} L ${right.join(' L ')} Z`;
  })()}"/>`),

  'linuxmint.svg': wrap(`  <defs>
    <mask id="mint-cut">
      <rect width="200" height="200" fill="#fff"/>
      <rect x="52" y="60" width="100" height="84" rx="18" fill="none" stroke="#000" stroke-width="9"/>
      <path d="M 72 76 L 72 116 L 88 116" fill="none" stroke="#000" stroke-width="10" stroke-linecap="round" stroke-linejoin="round"/>
      <path d="M 98 116 L 98 95 A 8 8 0 0 1 114 95 L 114 116 M 114 95 A 8 8 0 0 1 130 95 L 130 116" fill="none" stroke="#000" stroke-width="9.6" stroke-linecap="round"/>
    </mask>
  </defs>
  <g mask="url(#mint-cut)">
    <rect x="36" y="44" width="128" height="112" rx="24" fill="#fff"/>
    <rect x="36" y="44" width="60" height="60" rx="5" fill="#fff"/>
  </g>`),

  'pop.svg': wrap(`  <defs>
    <mask id="pop-cut">
      <rect width="200" height="200" fill="#fff"/>
      <line x1="74" y1="72" x2="86" y2="124" stroke="#000" stroke-width="16" stroke-linecap="round"/>
      <path d="M 80 76 A 16 16 0 1 1 88 106" fill="none" stroke="#000" stroke-width="14" stroke-linecap="round"/>
      <line x1="122" y1="70" x2="116" y2="108" stroke="#000" stroke-width="15" stroke-linecap="round"/>
      <circle cx="114" cy="126" r="7" fill="#000"/>
      <line x1="68" y1="142" x2="132" y2="142" stroke="#000" stroke-width="8" stroke-linecap="round"/>
    </mask>
  </defs>
  <circle cx="100" cy="100" r="66" fill="#fff" mask="url(#pop-cut)"/>`),

  'manjaro.svg': wrap(`  <rect x="40" y="40" width="76" height="32" rx="1.5" fill="#fff"/>
  <rect x="40" y="40" width="32" height="40" rx="1.5" fill="#fff"/>
  <rect x="40" y="92" width="32" height="68" rx="1.5" fill="#fff"/>
  <rect x="84" y="68" width="32" height="92" rx="1.5" fill="#fff"/>
  <rect x="128" y="40" width="32" height="120" rx="1.5" fill="#fff"/>`),

  'zorin.svg': wrap(`  <defs>
    <mask id="zorin-cut">
      <rect width="200" height="200" fill="#fff"/>
      <line x1="46" y1="128" x2="154" y2="72" stroke="#000" stroke-width="20"/>
      <rect x="44" y="69" width="112" height="14" fill="#000"/>
      <rect x="44" y="117" width="112" height="14" fill="#000"/>
    </mask>
  </defs>
  <polygon points="66,42 134,42 166,100 134,158 66,158 34,100" fill="#fff" mask="url(#zorin-cut)"/>`),

  'opensuse.svg': wrap(`  <circle cx="100" cy="100" r="58" fill="none" stroke="#fff" stroke-width="16"/>
  <path d="M 64 97 A 36 36 0 0 1 129.5 79.4" fill="none" stroke="#fff" stroke-width="13" stroke-linecap="round"/>
  <circle cx="110" cy="106" r="11.5" fill="#fff"/>`),

  'kali.svg': wrap(`  <rect x="52" y="44" width="30" height="112" rx="1.5" fill="#fff"/>
  <polygon points="78,104 138,44 162,44 102,104" fill="#fff"/>
  <polygon points="80,92 162,156 134,156 74,106" fill="#fff"/>`),

  'gnu-linux.svg': wrap(`  <circle cx="100" cy="100" r="64" fill="none" stroke="#fff" stroke-width="12"/>
  <polyline points="74,80 98,100 74,120" fill="none" stroke="#fff" stroke-width="12" stroke-linecap="round" stroke-linejoin="round"/>
  <line x1="108" y1="120" x2="130" y2="120" stroke="#fff" stroke-width="11" stroke-linecap="round"/>`),

  'efi.svg': wrap(`  <rect x="62" y="62" width="76" height="76" rx="8" fill="none" stroke="#fff" stroke-width="13"/>
  <rect x="86" y="86" width="28" height="28" rx="3" fill="#fff"/>
  <g fill="#fff">
    <rect x="77.5" y="37" width="9" height="22" rx="2"/><rect x="95.5" y="37" width="9" height="22" rx="2"/><rect x="113.5" y="37" width="9" height="22" rx="2"/>
    <rect x="77.5" y="141" width="9" height="22" rx="2"/><rect x="95.5" y="141" width="9" height="22" rx="2"/><rect x="113.5" y="141" width="9" height="22" rx="2"/>
    <rect x="37" y="77.5" width="22" height="9" rx="2"/><rect x="37" y="95.5" width="22" height="9" rx="2"/><rect x="37" y="113.5" width="22" height="9" rx="2"/>
    <rect x="141" y="77.5" width="22" height="9" rx="2"/><rect x="141" y="95.5" width="22" height="9" rx="2"/><rect x="141" y="113.5" width="22" height="9" rx="2"/>
  </g>`),

  'recovery.svg': wrap(`  <defs>
    <mask id="gear-cut">
      <rect width="200" height="200" fill="#fff"/>
      <circle cx="100" cy="100" r="20" fill="#000"/>
    </mask>
  </defs>
  <g mask="url(#gear-cut)" fill="#fff">
    <circle cx="100" cy="100" r="46"/>
    ${[0, 60, 120, 180, 240, 300].map((a) => `<rect x="138" y="90" width="24" height="20" rx="3" transform="rotate(${a} 100 100)"/>`).join('\n    ')}
  </g>`),

  'restart.svg': wrap(`  <path d="M 143.5 120.3 A 48 48 0 1 1 124 58.4" fill="none" stroke="#fff" stroke-width="15" stroke-linecap="round"/>
  <polygon points="122,38 154,70 116,76" fill="#fff"/>`),

  'shutdown.svg': wrap(`  <path d="M 127.5 60.7 A 48 48 0 1 1 72.5 60.7" fill="none" stroke="#fff" stroke-width="14" stroke-linecap="round"/>
  <line x1="100" y1="38" x2="100" y2="90" stroke="#fff" stroke-width="14" stroke-linecap="round"/>`),

  'selection-beam.svg': wrap(`  <defs>
    <linearGradient id="beam-grad" x1="0%" y1="0%" x2="100%" y2="0%">
      <stop offset="0%" stop-color="#fff" stop-opacity="0"/>
      <stop offset="28%" stop-color="#fff" stop-opacity="0.45"/>
      <stop offset="50%" stop-color="#fff" stop-opacity="1"/>
      <stop offset="72%" stop-color="#fff" stop-opacity="0.45"/>
      <stop offset="100%" stop-color="#fff" stop-opacity="0"/>
    </linearGradient>
    <radialGradient id="beam-glow" cx="50%" cy="50%" r="50%">
      <stop offset="0%" stop-color="#fff" stop-opacity="0.28"/>
      <stop offset="100%" stop-color="#fff" stop-opacity="0"/>
    </radialGradient>
  </defs>
  <ellipse cx="120" cy="18" rx="70" ry="12" fill="url(#beam-glow)"/>
  <rect x="20" y="17.2" width="200" height="1.6" rx="0.8" fill="url(#beam-grad)"/>
  <rect x="92" y="16" width="56" height="4" rx="2" fill="#fff"/>`, 240, 36),
};

for (const [name, content] of Object.entries(svgs)) {
  fs.writeFileSync(path.join(SVG_DIR, name), content);
}

console.log(`Generated ${Object.keys(svgs).length} pure SVG vector masters in ${SVG_DIR}`);
