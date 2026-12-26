# OLED Dual-Boot GRUB2 + Animated Plymouth Theme

<p align="center">
  <img src="preview.gif" alt="OLED Dual-Boot GRUB Preview" width="760" />
</p>

A clean, pitch-black (`#000000`) dual-boot theme built to work **dynamically on any laptop** — any screen resolution (`1366×768`, `1920×1080`, `2560×1440`, `2880×1800`, `3840×2160`), any aspect ratio (`16:9`, `16:10`, `3:2`), any disk/NVMe layout, and any major Linux distro.

## How Real Boot Animation Works on a Laptop
- **GRUB2** (the OS picker menu) does **not** support video/GIF playback natively. It renders the minimalist `#000000` OLED menu (`grub-theme/oled-dualboot/`) using percentage-based positioning and our **open horizon-beam selector** (no box, no circle).
- **Plymouth** (the Linux boot splash right after pressing `ENTER` on Ubuntu) **does** support smooth animated PNG sequences. Our package includes `plymouth-theme/oled-ubuntu/` with all 72 smooth frames (`1 → 2 → 3` blink + soft glow + twin ghost-echo silhouette ripples), dynamically centered on whatever screen resolution the laptop uses.
- **Note on Windows:** After GRUB hands control to Windows Boot Manager, Windows takes over the display directly (so custom Linux Plymouth animations run only on the Linux boot path).

## Install (on Ubuntu or any Linux dual-boot laptop)
Copy this `oled-dualboot-grub` folder to your laptop (USB or shared folder), then run:

```bash
cd oled-dualboot-grub
chmod +x install.sh uninstall.sh
sudo ./install.sh
```

### Options
During `sudo ./install.sh`, the installer interactively asks whether you want:
1. **Wait for Enter** (`GRUB_TIMEOUT=-1`, hides the countdown progress bar cleanly) — *default*
2. **Auto-boot after 5 seconds** (`GRUB_TIMEOUT=5`, shows the countdown bar)
3. **Custom seconds**

Or pass flags directly to skip the prompt:
- `sudo ./install.sh --no-timeout` — wait indefinitely until you press Enter (hides timer bar)
- `sudo ./install.sh --timeout=5` — set auto-boot countdown seconds (shows timer bar)
- `sudo ./install.sh --grub-only` — install only the GRUB2 menu theme
- `sudo ./install.sh --plymouth-only` — install only the animated Ubuntu Plymouth splash
- `sudo ./install.sh --resolution=1920x1080` — override auto-detected panel resolution

### Uninstall cleanly
```bash
sudo ./uninstall.sh
```

## Regenerate Theme Assets
If you tweak the icon or blink animation inside `generate-assets.mjs`:
```bash
node generate-assets.mjs
```

## Preview the Full Motion Concept (Ubuntu & Windows 11)
From `promo-video/` run `npx remotion studio` to preview/render:
- `GrubDualBoot` — Ubuntu boot (Mono OLED)
- `GrubDualBootColor` — Ubuntu boot (Orange/Cyan accents)
- `GrubDualBootWindows` — Windows 11 boot (Mono OLED)
- `GrubDualBootWindowsColor` — Windows 11 boot (Cyan/Orange accents)
- `GrubIdleLoop` — 4s seamless ambient loop
