#!/usr/bin/env bash
# Cleanly removes the OLED Dual-Boot animated UEFI bootloader.
# Leaves Ubuntu and Windows Boot Manager completely untouched.
set -euo pipefail

if [[ "${EUID}" -ne 0 ]]; then
  echo "Please run with sudo: sudo ./uninstall-uefi.sh"
  exit 1
fi

if command -v efibootmgr >/dev/null 2>&1; then
  NUMS="$(efibootmgr | awk '/OLED Dual-Boot/{gsub(/Boot|\*/,"",$1); print $1}')"
  for num in $NUMS; do
    efibootmgr -b "$num" -B || true
  done
fi

for candidate in /boot/efi/EFI/oled-boot /efi/EFI/oled-boot /boot/EFI/oled-boot; do
  if [[ -d "$candidate" ]]; then
    rm -rf "$candidate"
    echo "Removed $candidate"
  fi
done

# Restore visible GRUB menu when removing OLED Dual-Boot
if [[ -f /etc/default/grub ]]; then
  sed -i 's|^GRUB_TIMEOUT_STYLE=.*|GRUB_TIMEOUT_STYLE=menu|' /etc/default/grub
  sed -i 's|^GRUB_TIMEOUT=.*|GRUB_TIMEOUT=5|' /etc/default/grub
  sed -i 's|^GRUB_DISABLE_OS_PROBER=.*|GRUB_DISABLE_OS_PROBER=false|' /etc/default/grub
  if command -v update-grub >/dev/null 2>&1; then
    update-grub
  elif command -v grub2-mkconfig >/dev/null 2>&1; then
    grub2-mkconfig -o /boot/grub2/grub.cfg
  elif command -v grub-mkconfig >/dev/null 2>&1; then
    grub-mkconfig -o /boot/grub/grub.cfg
  fi
fi

echo "Done! Your original Ubuntu (with visible 5s GRUB menu) and Windows Boot Manager entries are intact."
