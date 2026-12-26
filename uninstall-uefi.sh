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

echo "Done! Your original Ubuntu and Windows Boot Manager entries are intact."
