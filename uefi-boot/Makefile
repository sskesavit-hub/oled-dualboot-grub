# Universal Makefile for OLED Dual-Boot Animated UEFI Bootloader (oled-boot.efi)
# Works across Ubuntu, Debian, Pop!_OS, Mint, Fedora, and Arch with gnu-efi.

ARCH    := x86_64
TARGET  := oled-boot.efi
OBJS    := oled_boot.o
SO      := oled_boot.so

EFIINC  := /usr/include/efi
EFILIB  := $(firstword $(wildcard /usr/lib/libgnuefi.a /usr/lib64/libgnuefi.a))
LIBDIR  := $(patsubst %/libgnuefi.a,%,$(EFILIB))
CRT0    := $(firstword $(wildcard /usr/lib/crt0-efi-$(ARCH).o /usr/lib64/crt0-efi-$(ARCH).o /usr/lib/gnuefi/$(ARCH)/crt0-efi-$(ARCH).o))
LDS     := $(firstword $(wildcard /usr/lib/elf_$(ARCH)_efi.lds /usr/lib64/elf_$(ARCH)_efi.lds /usr/lib/gnuefi/$(ARCH)/elf_$(ARCH)_efi.lds))

CFLAGS  := -I$(EFIINC) -I$(EFIINC)/$(ARCH) -I$(EFIINC)/protocol \
           -fno-stack-protector -fno-strict-aliasing -fno-tree-loop-distribute-patterns \
           -fpic -fshort-wchar -mno-red-zone -Wall -O2 -DEFI_FUNCTION_WRAPPER

LDFLAGS := -nostdlib -znocombreloc -T $(LDS) -shared -Bsymbolic -L$(LIBDIR) $(CRT0)

.PHONY: all clean

all: $(TARGET)

$(OBJS): oled_boot.c
	gcc $(CFLAGS) -c $< -o $@

$(SO): $(OBJS)
	ld $(LDFLAGS) $(OBJS) -o $@ -lefi -lgnuefi

$(TARGET): $(SO)
	objcopy -j .text -j .sdata -j .data -j .rodata -j .dynamic -j .dynsym \
	        -j .rel -j .rela -j .rel.* -j .rela.* -j .reloc \
	        --target=efi-app-$(ARCH) --subsystem=10 $< $@

clean:
	rm -f $(OBJS) $(SO) $(TARGET)
