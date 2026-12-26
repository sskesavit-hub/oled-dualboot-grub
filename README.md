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
```bash
git clone https://github.com/sskesavit-hub/oled-dualboot-grub.git
cd oled-dualboot-grub
sudo apt install -y nodejs   # only needed if 'node' isn't installed yet
chmod +x install.sh uninstall.sh
sudo ./install.sh
sudo reboot
```
> **Note:** `install.sh` automatically runs `node generate-assets.mjs` if `background.png`, icons, or Plymouth frames are missing, backs up `/etc/default/grub`, clears any stale `GRUB_BACKGROUND=` path, and sets readable permissions (`chmod -R a+rX`) automatically.

### Already Installed? (Fix `bg image not found`)
```bash
cd oled-dualboot-grub
git pull
sudo ./install.sh
sudo reboot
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
cd oled-dualboot-grub
sudo ./uninstall.sh
sudo reboot
```

## Try the Interactive Demo (No Reboot Needed)
Open `grub-demo.html` in Chrome/Edge (press **`F11`** for fullscreen):
- **`←` / `→`** — switch OS with velocity-stretched horizon beam & single smooth glow blink
- **`Enter`** — boot handoff with ghost-echo silhouette ripples & kinetic wordmark
- **`T`** — toggle auto-boot timer (**Off** / **5s**)
- **`M`** — toggle **Mono OLED** ↔ **OS Color** accents
- **`Tab`** — cycle presets (**Dual** / **Triple** / **All Icons**)
- **`E` / `C`** — sample GRUB entry editor & console

## Regenerate Theme Assets Manually
```bash
node generate-assets.mjs              # regenerate everything (GRUB + 72 Plymouth frames)
node generate-assets.mjs --icons-only # regenerate only the 16 unique OS/utility icons
node generate-preview-gif.mjs         # regenerate preview.gif
```
