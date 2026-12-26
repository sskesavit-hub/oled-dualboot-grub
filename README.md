# OLED Dual-Boot Theme (rEFInd + GRUB2 + Animated Plymouth)

<p align="center">
  <img src="preview.gif" alt="OLED Dual-Boot Preview" width="760" />
</p>

A clean, pitch-black (`#000000`) dual-boot experience built to work **dynamically on any UEFI laptop** — any screen resolution (`1366×768`, `1920×1080`, `2560×1440`, `2880×1800`, `3840×2160`), any aspect ratio (`16:9`, `16:10`, `3:2`), and any Linux/Windows dual-boot.

**All PNG icons, background, selectors, and Plymouth animation frames are included pre-built — NO Node.js or asset generation needed!**

## Which Installer Should I Run?

### Option A — Real 60fps Animated UEFI Bootloader (**EXACT match to the preview video!**)
Neither GRUB2 nor rEFInd can play live animations. `install-uefi.sh` compiles our custom C UEFI bootloader (`uefi-boot/oled_boot.c`) that runs **directly in UEFI at 60fps** on any laptop — pure `#000000` OLED black, vector-crisp side-by-side **Ubuntu (left) + Windows 11 (right)**, velocity-stretched open horizon beam, single smooth glowing blink (`1 → 2 → 3` / `1 → 2 → 3 → 4`), centered handoff, **twin ghost-echo silhouette ripples**, and direct UEFI chainloading!

```bash
git clone https://github.com/sskesavit-hub/oled-dualboot-grub.git
cd oled-dualboot-grub
chmod +x install-uefi.sh uninstall-uefi.sh
sudo ./install-uefi.sh
sudo reboot
```
- **Secure Boot:** Disable Secure Boot in BIOS (`F10 → Boot Options → Secure Boot → Disabled` on HP Victus; `F2`/`Del` on other laptops) so the custom unsigned `.efi` bootloader is allowed to run.
- **Safe:** Never overwrites Ubuntu or Windows EFI files — adds a standalone `OLED Dual-Boot` UEFI entry.
- **Controls:** `←`/`→` switch · `Enter` boot · `M` toggle Mono/Color · `G` jump to GRUB · `Esc` reboot.
- **Flags:** `--no-timeout` (default), `--timeout=5`, `--mono`, `--color`, `--default=ubuntu|windows`.
- **Uninstall:** `sudo ./uninstall-uefi.sh`

### Option B — Side-by-Side Static Icons with rEFInd (`←` / `→` Keys, Works With Secure Boot)
Standard **GRUB2** only supports a **vertical text list**. For **huge centered side-by-side Ubuntu + Windows 11 icons** with our open horizon-beam selector underneath and `←` / `→` switching, install the **rEFInd** theme:

```bash
git clone https://github.com/sskesavit-hub/oled-dualboot-grub.git
cd oled-dualboot-grub
chmod +x install-refind.sh install.sh uninstall.sh
sudo ./install-refind.sh
sudo reboot
```
- Auto-installs `rEFInd`, detects your EFI partition, and sets up the side-by-side pure `#000000` OLED theme (`refind-theme/oled-dualboot/`).
- Interactively asks your timeout: **`1` = Wait for Enter (`timeout 0`, default)**, **`2` = 5s**, **`3` = Custom**.
- Also installs the **72-frame animated Ubuntu Plymouth splash** (plays right after you press `Enter` on Ubuntu — smooth `1 → 2 → 3` glow blink + twin ghost-echo silhouette ripples).
- Flags: `--no-timeout`, `--timeout=N`, `--no-plymouth`.

### Option B — GRUB2 Vertical Menu Theme (if you prefer staying on GRUB2)
```bash
git clone https://github.com/sskesavit-hub/oled-dualboot-grub.git
cd oled-dualboot-grub
chmod +x install.sh uninstall.sh
sudo ./install.sh
sudo reboot
```
- Tightly centered `32%` menu width (so the horizon underline doesn't stretch across the whole screen).
- Auto-checks/installs `os-prober` so Windows Boot Manager shows up automatically.
- Clears any stale `GRUB_BACKGROUND=` line and verifies `background.png` exists.
- Interactive timeout menu (`1` = Wait for Enter / `GRUB_TIMEOUT=-1` default, `2` = 5s, `3` = custom).
- Flags: `--no-timeout`, `--timeout=N`, `--grub-only`, `--plymouth-only`, `--resolution=1920x1080`.

*(Tip: to hide `Memory test` entries in GRUB2, run `sudo chmod -x /etc/grub.d/20_memtest86+ && sudo update-grub`.)*

### Uninstall Cleanly
```bash
cd oled-dualboot-grub
sudo ./uninstall.sh
sudo reboot
```

## Real-World Boot Animation Note
- **rEFInd / GRUB2** OS pickers only render static images (no video playback or per-segment hover animations).
- **Plymouth** (`plymouth-theme/oled-ubuntu/`) plays our real 72-frame animated PNG sequence right after selecting Ubuntu, dynamically centered on any laptop resolution.
- **Windows** takes over the display directly once handed off from rEFInd/GRUB2.

## Try the Interactive Browser Demo (No Reboot Needed)
Open `grub-demo.html` in Chrome/Edge (press **`F11`** for fullscreen):
- **`←` / `→`** — switch OS with velocity-stretched horizon beam & single smooth glow blink
- **`Enter`** — boot handoff with ghost-echo silhouette ripples & kinetic wordmark
- **`T`** — toggle auto-boot timer (**Off** / **5s**)
- **`M`** — toggle **Mono OLED** ↔ **OS Color** accents
- **`Tab`** — cycle presets (**Dual** / **Triple** / **All Icons**)
- **`E` / `C`** — sample GRUB entry editor & console

## (Optional) Regenerate Assets Only If You Edit Them
```bash
node generate-assets.mjs              # regenerate all GRUB + rEFInd + 72 Plymouth frames
node generate-assets.mjs --icons-only # regenerate only the icons & selectors
node generate-preview-gif.mjs         # regenerate preview.gif
```
