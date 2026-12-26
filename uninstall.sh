#!/usr/bin/env bash
# Clean uninstaller for OLED Dual-Boot GRUB2 + Plymouth themes.
set -euo pipefail

if [[ "${EUID}" -ne 0 ]]; then
  echo "Please run with sudo: sudo ./uninstall.sh"
  exit 1
fi

sed -i '/^GRUB_THEME=".*oled-dualboot\/theme.txt"/d' /etc/default/grub || true
rm -rf /boot/grub/themes/oled-dualboot /boot/grub2/themes/oled-dualboot

if command -v update-grub >/dev/null 2>&1; then
  update-grub
elif command -v grub2-mkconfig >/dev/null 2>&1; then
  grub2-mkconfig -o /boot/grub2/grub.cfg
elif command -v grub-mkconfig >/dev/null 2>&1; then
  grub-mkconfig -o /boot/grub/grub.cfg
fi

if [[ -d /usr/share/plymouth/themes/oled-ubuntu ]]; then
  if command -v update-alternatives >/dev/null 2>&1; then
    update-alternatives --remove default.plymouth /usr/share/plymouth/themes/oled-ubuntu/oled-ubuntu.plymouth || true
    update-alternatives --auto default.plymouth || true
  fi
  rm -rf /usr/share/plymouth/themes/oled-ubuntu
  if command -v update-initramfs >/dev/null 2>&1; then
    update-initramfs -u
  elif command -v dracut >/dev/null 2>&1; then
    dracut --force
  fi
fi

echo "Removed OLED Dual-Boot GRUB2 and Plymouth themes cleanly."
