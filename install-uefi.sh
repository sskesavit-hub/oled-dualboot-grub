#!/usr/bin/env bash
# Universal OLED Dual-Boot Animated UEFI Bootloader Installer
# Compiles and installs oled-boot.efi — REAL 60fps OLED animation directly in UEFI:
#   - Pure #000000 OLED black
#   - Side-by-side Ubuntu (left) & Windows 11 (right) vector-crisp SDF logos
#   - Velocity-stretched open horizon beam on <- / ->
#   - Single smooth raised-cosine glow blink after landing (1-2-3 / 1-2-3-4)
#   - Enter -> glides to center -> single blink -> twin ghost-echo ripples -> boots real OS!
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$SCRIPT_DIR/uefi-boot"

TIMEOUT=""
ACCENT=""
DEFAULT_OS="ubuntu"

for arg in "$@"; do
  case "$arg" in
    --no-timeout) TIMEOUT="0" ;;
    --timeout=*) TIMEOUT="${arg#*=}" ;;
    --mono) ACCENT="mono" ;;
    --color) ACCENT="color" ;;
    --default=*) DEFAULT_OS="${arg#*=}" ;;
    --help|-h)
      echo "Usage: sudo ./install-uefi.sh [--no-timeout | --timeout=N] [--mono | --color] [--default=ubuntu|windows]"
      exit 0
      ;;
  esac
done

if [[ "${EUID}" -ne 0 ]]; then
  echo "Please run with sudo: sudo ./install-uefi.sh"
  exit 1
fi

if [[ ! -d /sys/firmware/efi ]]; then
  echo "Error: This laptop is not booted in UEFI mode." >&2
  exit 1
fi

# Check Secure Boot status (informational, friendly)
if command -v mokutil >/dev/null 2>&1; then
  if mokutil --sb-state 2>/dev/null | grep -qi "SecureBoot enabled"; then
    echo "================================================================"
    echo "IMPORTANT: Secure Boot is currently ENABLED on this laptop."
    echo "Because oled-boot.efi is custom-compiled (unsigned), please"
    echo "disable Secure Boot in BIOS after installing:"
    echo "  HP Victus / Pavilion: press F10 -> Boot Options -> Secure Boot -> Disabled"
    echo "  (Other laptops: F2 / Del -> Security or Boot -> Secure Boot -> Off)"
    echo "================================================================"
    echo ""
  fi
fi

# Interactive timeout & accent choices
if [[ -z "$TIMEOUT" ]]; then
  if [[ -t 0 ]]; then
    echo "Select auto-boot timeout:"
    echo "  1) Wait for Enter (no timer) [default]"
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

if [[ -z "$ACCENT" ]]; then
  if [[ -t 0 ]]; then
    echo "Select glow accent mode:"
    echo "  1) Monochrome OLED white [default]"
    echo "  2) Subtle OS colors (Ubuntu orange / Windows cyan)"
    read -r -p "Choice [1-2]: " ACHOICE
    case "${ACHOICE:-1}" in
      2) ACCENT="color" ;;
      *) ACCENT="mono" ;;
    esac
  else
    ACCENT="mono"
  fi
fi

# 1. Install build tools if missing
if ! command -v gcc >/dev/null 2>&1 || ! command -v efibootmgr >/dev/null 2>&1 || [[ ! -d /usr/include/efi ]]; then
  echo "[1/3] Installing build dependencies (gcc, make, binutils, gnu-efi, efibootmgr) ..."
  if command -v apt-get >/dev/null 2>&1; then
    apt-get update && apt-get install -y build-essential gnu-efi efibootmgr
  elif command -v dnf >/dev/null 2>&1; then
    dnf install -y gcc make binutils gnu-efi gnu-efi-devel efibootmgr
  elif command -v pacman >/dev/null 2>&1; then
    pacman -S --noconfirm base-devel gnu-efi efibootmgr
  else
    echo "Error: Please install gcc, make, binutils, gnu-efi, and efibootmgr." >&2
    exit 1
  fi
fi

# 2. Compile oled-boot.efi natively
echo "[2/3] Compiling animated 60fps oled-boot.efi ..."
make -C "$SRC_DIR" clean all

# 3. Install to EFI System Partition (never touches Ubuntu or Windows EFI files!)
EFI_MOUNT=""
for candidate in /boot/efi /efi /boot; do
  if [[ -d "$candidate/EFI" ]]; then
    EFI_MOUNT="$candidate"
    break
  fi
done
if [[ -z "$EFI_MOUNT" ]]; then
  echo "Error: Could not find mounted EFI/ directory (/boot/efi, /efi, or /boot)." >&2
  exit 1
fi

DEST="$EFI_MOUNT/EFI/oled-boot"
mkdir -p "$DEST"
cp -f "$SRC_DIR/oled-boot.efi" "$DEST/BOOTX64.EFI"
chmod a+r "$DEST/BOOTX64.EFI"

cat > "$DEST/oled-boot.cfg" <<EOF
timeout=$TIMEOUT
accent=$ACCENT
default=$DEFAULT_OS
EOF

# Find EFI partition disk & partition number dynamically for efibootmgr
EFI_DEV="$(findmnt -n -o SOURCE "$EFI_MOUNT" 2>/dev/null || df -P "$EFI_MOUNT" | awk 'NR==2{print $1}')"
DISK=""
PART=""
if [[ "$EFI_DEV" =~ ^(/dev/nvme[0-9]+n[0-9]+)p([0-9]+)$ ]]; then
  DISK="${BASH_REMATCH[1]}"
  PART="${BASH_REMATCH[2]}"
elif [[ "$EFI_DEV" =~ ^(/dev/mmcblk[0-9]+)p([0-9]+)$ ]]; then
  DISK="${BASH_REMATCH[1]}"
  PART="${BASH_REMATCH[2]}"
elif [[ "$EFI_DEV" =~ ^(/dev/[a-zA-Z]+)([0-9]+)$ ]]; then
  DISK="${BASH_REMATCH[1]}"
  PART="${BASH_REMATCH[2]}"
fi

echo "[3/3] Registering 'OLED Dual-Boot' UEFI boot entry ..."
# Remove any older duplicate OLED Dual-Boot entry cleanly
OLD_NUMS="$(efibootmgr | awk '/OLED Dual-Boot/{gsub(/Boot|\*/,"",$1); print $1}')"
for num in $OLD_NUMS; do
  efibootmgr -b "$num" -B >/dev/null || true
done

if [[ -n "$DISK" && -n "$PART" ]]; then
  efibootmgr --create --disk "$DISK" --part "$PART" \
    --label "OLED Dual-Boot" \
    --loader '\EFI\oled-boot\BOOTX64.EFI'
else
  echo "Warning: Could not parse disk/partition from '$EFI_DEV'." >&2
  echo "         Run manually: sudo efibootmgr --create --disk /dev/YOURDISK --part N --label 'OLED Dual-Boot' --loader '\\EFI\\oled-boot\\BOOTX64.EFI'" >&2
fi

# 4. Make Ubuntu boot DIRECTLY without showing a second GRUB menu!
if [[ -f /etc/default/grub ]]; then
  echo "[4/4] Setting GRUB to silent 0s handoff (direct boot into Ubuntu) ..."
  cp /etc/default/grub "/etc/default/grub.backup.$(date +%Y%m%d-%H%M%S)"

  set_grub_var() {
    local key="$1" val="$2"
    if grep -qE "^#?${key}=" /etc/default/grub; then
      sed -i "s|^#\?${key}=.*|${key}=${val}|" /etc/default/grub
    else
      echo "${key}=${val}" >> /etc/default/grub
    fi
  }

  set_grub_var "GRUB_TIMEOUT_STYLE" "hidden"
  set_grub_var "GRUB_TIMEOUT" "0"
  set_grub_var "GRUB_RECORDFAIL_TIMEOUT" "0"
  set_grub_var "GRUB_DISABLE_OS_PROBER" "true"
  sed -i 's|^GRUB_THEME=|#GRUB_THEME=|' /etc/default/grub

  if command -v update-grub >/dev/null 2>&1; then
    update-grub
  elif command -v grub2-mkconfig >/dev/null 2>&1; then
    grub2-mkconfig -o /boot/grub2/grub.cfg
  elif command -v grub-mkconfig >/dev/null 2>&1; then
    grub-mkconfig -o /boot/grub/grub.cfg
  fi
fi

echo ""
echo "================================================================"
echo "Installed! Reboot to experience the real 60fps animated bootloader."
echo "  <- / -> : Glide horizon beam + single smooth glow blink"
echo "  Enter   : Slide to center + glow blink + echo ripples -> DIRECT boot"
echo "  M       : Toggle Mono OLED <-> OS Color accents live"
echo "  Esc     : Restart"
echo ""
echo "Both Ubuntu & Windows 11 now boot DIRECTLY (no second GRUB menu!)."
echo "(Hold Shift right after picking Ubuntu if you ever need recovery mode.)"
echo "================================================================"
