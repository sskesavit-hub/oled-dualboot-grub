#!/usr/bin/env bash
# Universal OLED Dual-Boot GRUB2 + Plymouth Installer
# Works dynamically across laptops, resolutions, and Linux distros.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GRUB_SRC="$SCRIPT_DIR/grub-theme/oled-dualboot"
PLY_SRC="$SCRIPT_DIR/plymouth-theme/oled-ubuntu"

INSTALL_GRUB=1
INSTALL_PLYMOUTH=1
TIMEOUT=""
GFXMODE="auto"

for arg in "$@"; do
  case "$arg" in
    --grub-only) INSTALL_PLYMOUTH=0 ;;
    --plymouth-only) INSTALL_GRUB=0 ;;
    --no-timeout) TIMEOUT="-1" ;;
    --timeout=*) TIMEOUT="${arg#*=}" ;;
    --resolution=*) GFXMODE="${arg#*=}" ;;
    --help|-h)
      echo "Usage: sudo ./install.sh [--grub-only] [--plymouth-only] [--no-timeout | --timeout=N] [--resolution=auto|1920x1080]"
      exit 0
      ;;
  esac
done

if [[ "${EUID}" -ne 0 ]]; then
  echo "Please run with sudo: sudo ./install.sh"
  exit 1
fi

# ---- 0. Ensure PNG assets exist (auto-generate if cloned from GitHub without PNGs) ----
if [[ ! -f "$GRUB_SRC/background.png" || ! -f "$GRUB_SRC/select_s.png" || ! -d "$GRUB_SRC/icons" || ! -f "$PLY_SRC/frame-00.png" ]]; then
  if command -v node >/dev/null 2>&1; then
    echo "[0/3] PNG assets missing — running generate-assets.mjs ..."
    node "$SCRIPT_DIR/generate-assets.mjs"
  else
    echo "Error: Required PNG assets (background.png, icons, Plymouth frames) are missing" >&2
    echo "       and 'node' is not installed on this laptop." >&2
    echo "       Install Node.js first, then re-run:" >&2
    echo "         sudo apt update && sudo apt install -y nodejs" >&2
    echo "         sudo ./install.sh" >&2
    exit 1
  fi
fi

# Ask the user for their preferred auto-boot timeout if not passed via flag
if [[ "$INSTALL_GRUB" -eq 1 && -z "$TIMEOUT" ]]; then
  if [[ -t 0 ]]; then
    echo "Select GRUB auto-boot timeout:"
    echo "  1) Wait for Enter (no timer — GRUB_TIMEOUT=-1) [default]"
    echo "  2) Auto-boot after 5 seconds"
    echo "  3) Custom seconds"
    read -r -p "Choice [1-3]: " CHOICE
    case "${CHOICE:-1}" in
      1) TIMEOUT="-1" ;;
      2) TIMEOUT="5" ;;
      3)
        read -r -p "Enter timeout in seconds (e.g. 3, 10): " CUSTOM_T
        if [[ "$CUSTOM_T" =~ ^[0-9]+$ && "$CUSTOM_T" -gt 0 ]]; then
          TIMEOUT="$CUSTOM_T"
        else
          echo "Invalid number, defaulting to wait for Enter (-1)."
          TIMEOUT="-1"
        fi
        ;;
      *) TIMEOUT="-1" ;;
    esac
  else
    TIMEOUT="-1"
  fi
fi

# ---- 1. Install GRUB2 Theme ----
if [[ "$INSTALL_GRUB" -eq 1 ]]; then
  if [[ -d /boot/grub ]]; then
    GRUB_ROOT="/boot/grub"
  elif [[ -d /boot/grub2 ]]; then
    GRUB_ROOT="/boot/grub2"
  else
    echo "Error: Neither /boot/grub nor /boot/grub2 found." >&2
    exit 1
  fi

  THEME_DEST="$GRUB_ROOT/themes/oled-dualboot"
  echo "[1/3] Installing dynamic GRUB2 theme to $THEME_DEST ..."
  mkdir -p "$THEME_DEST"
  cp -rf "$GRUB_SRC"/* "$THEME_DEST/"
  chmod -R a+rX "$THEME_DEST"

  # Double-check background.png & theme.txt really landed in /boot/grub/themes/
  if [[ ! -f "$THEME_DEST/background.png" ]]; then
    echo "Error: $THEME_DEST/background.png is missing after copy!" >&2
    exit 1
  fi

  # Hide the countdown progress bar cleanly when wait-for-Enter (-1) is selected
  if [[ "$TIMEOUT" == "-1" ]]; then
    sed -i '/^+ progress_bar {/,/^}/d' "$THEME_DEST/theme.txt"
    echo "      Auto-boot timer disabled (waits until you press Enter)."
  else
    echo "      Auto-boot timer set to ${TIMEOUT}s."
  fi

  # Backup /etc/default/grub once with timestamp
  BACKUP="/etc/default/grub.backup.$(date +%Y%m%d-%H%M%S)"
  cp /etc/default/grub "$BACKUP"
  echo "      Backed up /etc/default/grub -> $BACKUP"

  set_grub_var() {
    local key="$1" val="$2"
    if grep -qE "^#?${key}=" /etc/default/grub; then
      sed -i "s|^#\?${key}=.*|${key}=${val}|" /etc/default/grub
    else
      echo "${key}=${val}" >> /etc/default/grub
    fi
  }

  # Disable any stale GRUB_BACKGROUND path that can trigger "background image not found"
  sed -i 's|^GRUB_BACKGROUND=|#GRUB_BACKGROUND=|' /etc/default/grub

  # Auto-detect native panel resolution if --resolution=auto
  if [[ "$GFXMODE" == "auto" ]]; then
    DETECTED="$(cat /sys/class/graphics/fb0/virtual_size 2>/dev/null | tr ',' 'x' || true)"
    if [[ -n "$DETECTED" && "$DETECTED" =~ ^[0-9]+x[0-9]+$ ]]; then
      GFXMODE="${DETECTED},auto"
    else
      GFXMODE="auto"
    fi
  fi

  set_grub_var "GRUB_TIMEOUT_STYLE" "menu"
  set_grub_var "GRUB_TIMEOUT" "$TIMEOUT"
  set_grub_var "GRUB_GFXMODE" "\"$GFXMODE\""
  set_grub_var "GRUB_GFXPAYLOAD_LINUX" "keep"
  set_grub_var "GRUB_THEME" "\"$THEME_DEST/theme.txt\""
  set_grub_var "GRUB_DISABLE_OS_PROBER" "false"

  # Ensure os-prober exists so Windows Boot Manager shows up automatically
  if ! command -v os-prober >/dev/null 2>&1; then
    if command -v apt-get >/dev/null 2>&1; then
      echo "      Installing os-prober to detect Windows dual-boot ..."
      apt-get install -y os-prober || true
    fi
  fi

  echo "[2/3] Regenerating GRUB config ..."
  if command -v update-grub >/dev/null 2>&1; then
    update-grub
  elif command -v grub2-mkconfig >/dev/null 2>&1; then
    grub2-mkconfig -o "$GRUB_ROOT/grub.cfg"
  elif command -v grub-mkconfig >/dev/null 2>&1; then
    grub-mkconfig -o "$GRUB_ROOT/grub.cfg"
  else
    echo "Warning: No grub-mkconfig/update-grub command found." >&2
  fi

  if ! grep -qi 'windows' "$GRUB_ROOT/grub.cfg" 2>/dev/null; then
    echo ""
    echo "      Note: Windows wasn't auto-detected in grub.cfg."
    echo "      If you dual-boot Windows, check that Fast Startup / BitLocker aren't hiding it,"
    echo "      or use sudo ./install-refind.sh for automatic side-by-side UEFI detection."
  fi
fi

# ---- 2. Install Animated Plymouth Boot Splash ----
if [[ "$INSTALL_PLYMOUTH" -eq 1 ]] && command -v plymouth-set-default-theme >/dev/null 2>&1; then
  PLY_DEST="/usr/share/plymouth/themes/oled-ubuntu"
  echo "[3/3] Installing animated Plymouth boot splash to $PLY_DEST ..."
  mkdir -p "$PLY_DEST"
  cp -rf "$PLY_SRC"/* "$PLY_DEST/"
  chmod -R a+rX "$PLY_DEST"

  # Ensure "quiet splash" is present on kernel command line
  if grep -q '^GRUB_CMDLINE_LINUX_DEFAULT=' /etc/default/grub; then
    if ! grep -q 'splash' /etc/default/grub; then
      sed -i 's|^GRUB_CMDLINE_LINUX_DEFAULT="\(.*\)"|GRUB_CMDLINE_LINUX_DEFAULT="\1 splash"|' /etc/default/grub
    fi
  fi

  if command -v update-alternatives >/dev/null 2>&1; then
    update-alternatives --install /usr/share/plymouth/themes/default.plymouth default.plymouth \
      "$PLY_DEST/oled-ubuntu.plymouth" 100
    update-alternatives --set default.plymouth "$PLY_DEST/oled-ubuntu.plymouth"
  fi
  plymouth-set-default-theme oled-ubuntu || true

  if command -v update-initramfs >/dev/null 2>&1; then
    update-initramfs -u
  elif command -v dracut >/dev/null 2>&1; then
    dracut --force
  elif command -v mkinitcpio >/dev/null 2>&1; then
    mkinitcpio -P
  fi
else
  echo "[3/3] Skipping Plymouth (not installed or --grub-only set)."
fi

echo ""
echo "Done! Reboot to see your custom OLED Dual-Boot screen."
echo "Note: For instant Windows/Linux detection on every laptop, GRUB_DISABLE_OS_PROBER=false was set."
