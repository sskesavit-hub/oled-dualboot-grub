#!/usr/bin/env bash
# Universal OLED Dual-Boot rEFInd + Plymouth Installer
# Gives you TRUE horizontal side-by-side Ubuntu + Windows 11 icons on pure #000000 OLED,
# with <- / -> keys, open horizon-beam selector, and optional wait-for-Enter (no timer).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REFIND_SRC="$SCRIPT_DIR/refind-theme/oled-dualboot"
PLY_SRC="$SCRIPT_DIR/plymouth-theme/oled-ubuntu"

TIMEOUT=""
INSTALL_PLYMOUTH=1

for arg in "$@"; do
  case "$arg" in
    --no-timeout) TIMEOUT="0" ;;
    --timeout=*) TIMEOUT="${arg#*=}" ;;
    --no-plymouth) INSTALL_PLYMOUTH=0 ;;
    --help|-h)
      echo "Usage: sudo ./install-refind.sh [--no-timeout | --timeout=N] [--no-plymouth]"
      exit 0
      ;;
  esac
done

if [[ "${EUID}" -ne 0 ]]; then
  echo "Please run with sudo: sudo ./install-refind.sh"
  exit 1
fi

# Interactive timeout choice
if [[ -z "$TIMEOUT" ]]; then
  if [[ -t 0 ]]; then
    echo "Select rEFInd auto-boot timeout:"
    echo "  1) Wait for Enter (no timer — timeout 0) [default]"
    echo "  2) Auto-boot after 5 seconds"
    echo "  3) Custom seconds"
    read -r -p "Choice [1-3]: " CHOICE
    case "${CHOICE:-1}" in
      1) TIMEOUT="0" ;;
      2) TIMEOUT="5" ;;
      3)
        read -r -p "Enter timeout in seconds: " CUSTOM_T
        if [[ "$CUSTOM_T" =~ ^[0-9]+$ ]]; then TIMEOUT="$CUSTOM_T"; else TIMEOUT="0"; fi
        ;;
      *) TIMEOUT="0" ;;
    esac
  else
    TIMEOUT="0"
  fi
fi

# 1. Install rEFInd if missing
if ! command -v refind-install >/dev/null 2>&1; then
  echo "[1/4] Installing rEFInd boot manager ..."
  if command -v apt-get >/dev/null 2>&1; then
    apt-get update && apt-get install -y refind
  elif command -v dnf >/dev/null 2>&1; then
    dnf install -y rEFInd
  elif command -v pacman >/dev/null 2>&1; then
    pacman -S --noconfirm refind
  else
    echo "Error: Please install rEFInd manually first, then re-run this script." >&2
    exit 1
  fi
  refind-install --yes || refind-install
fi

# 2. Locate EFI rEFInd directory dynamically
REFIND_DIR=""
for candidate in /boot/efi/EFI/refind /efi/EFI/refind /boot/EFI/refind; do
  if [[ -d "$candidate" ]]; then
    REFIND_DIR="$candidate"
    break
  fi
done

if [[ -z "$REFIND_DIR" ]]; then
  echo "[1/4] Running refind-install to initialize EFI folder ..."
  refind-install --yes || refind-install
  for candidate in /boot/efi/EFI/refind /efi/EFI/refind /boot/EFI/refind; do
    if [[ -d "$candidate" ]]; then REFIND_DIR="$candidate"; break; fi
  done
fi

if [[ -z "$REFIND_DIR" ]]; then
  echo "Error: Could not find EFI/refind directory. Is your EFI partition mounted?" >&2
  exit 1
fi

# 3. Install OLED side-by-side theme
DEST="$REFIND_DIR/themes/oled-dualboot"
echo "[2/4] Installing side-by-side OLED theme to $DEST ..."
mkdir -p "$DEST"
cp -rf "$REFIND_SRC"/* "$DEST/"
chmod -R a+rX "$DEST"

CONF="$REFIND_DIR/refind.conf"
if [[ -f "$CONF" ]]; then
  cp "$CONF" "$CONF.backup.$(date +%Y%m%d-%H%M%S)"
  sed -i '/themes\/oled-dualboot\/theme\.conf/d' "$CONF"
  sed -i '/^timeout /d' "$CONF"
fi

{
  echo ""
  echo "# Added by oled-dualboot-grub install-refind.sh"
  echo "timeout $TIMEOUT"
  echo "include themes/oled-dualboot/theme.conf"
} >> "$CONF"

echo "[3/4] Configured timeout=$TIMEOUT and theme include in $CONF"

# 4. Install animated Ubuntu Plymouth splash (plays after selecting Ubuntu!)
if [[ "$INSTALL_PLYMOUTH" -eq 1 ]] && command -v plymouth-set-default-theme >/dev/null 2>&1; then
  PLY_DEST="/usr/share/plymouth/themes/oled-ubuntu"
  echo "[4/4] Installing animated Ubuntu Plymouth splash to $PLY_DEST ..."
  mkdir -p "$PLY_DEST"
  cp -rf "$PLY_SRC"/* "$PLY_DEST/"
  chmod -R a+rX "$PLY_DEST"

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
  echo "[4/4] Skipping Plymouth."
fi

echo ""
echo "Done! Reboot to see side-by-side Ubuntu + Windows 11 icons on pure #000000 OLED."
echo "Use <- / -> arrow keys to switch, Enter to boot."
