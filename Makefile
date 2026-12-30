# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# Top-level build. Owner: A02.
# Every target stops at the first error and keeps the failing exit code.

SHELL       := /bin/bash
.SHELLFLAGS := -eu -o pipefail -c
.DEFAULT_GOAL := all

SRCDIR    := $(abspath .)

# Build profile. KAMOS_DEBUG=1 is the debug profile (ASSERT and VERIFY active, -Og -g3) and
# KAMOS_DEBUG=0 the release profile (ASSERT removed, -O2 -g); see sdk/include/kamos/bugcheck.h.
# Without KAMOS_DEBUG the debug flags are used and the output stays in build/. With it, the
# output goes to build/debug or build/release (unless BUILD is given), so both can coexist.
ifeq ($(origin KAMOS_DEBUG),undefined)
KDEBUG  := 1
KOPT_DEFAULT := -Og -g3
BUILD   ?= build
else ifeq ($(KAMOS_DEBUG),1)
KDEBUG  := 1
KOPT_DEFAULT := -Og -g3
BUILD   ?= build/debug
else ifeq ($(KAMOS_DEBUG),0)
KDEBUG  := 0
KOPT_DEFAULT := -O2 -g
BUILD   ?= build/release
else
$(error KAMOS_DEBUG must be 0 or 1, not '$(KAMOS_DEBUG)')
endif
CROSS     ?= $(HOME)/opt/cross/bin/x86_64-elf-
CC        := $(CROSS)gcc
LD        := $(CROSS)ld
OBJCOPY   := $(CROSS)objcopy
NASM      ?= nasm
HOSTCC    ?= cc
QEMU      ?= qemu-system-x86_64
QEMU_CPU  ?= qemu64
QEMU_MEM  ?= 512M
TIMEOUT_S ?= 30
# v0.1 boots with BIOS only (ADR-0001). Without -d, grub-mkrescue also builds an EFI image
# whenever grub-efi-amd64-bin is installed (it is on the GitHub runner); that FAT image carries
# the build time, so the ISO would differ from build to build (BOARD D14). EFI is milestone M-UEFI.
# GRUB_DIR= (empty) restores the all-platform behaviour; tools/ci/reproducible-negative.sh uses it.
GRUB_DIR  ?= /usr/lib/grub/i386-pc

# Reproducible builds (ADR-0003).
SOURCE_DATE_EPOCH ?= $(shell git log -1 --format=%ct 2>/dev/null || echo 0)
export SOURCE_DATE_EPOCH

# Both debug and release test the PIC seam. Set this before expanding KCFLAGS.
KAMOS_KTEST ?= 1
ifneq ($(KAMOS_KTEST),0)
ifneq ($(KAMOS_KTEST),1)
$(error KAMOS_KTEST must be 0 or 1)
endif
endif

# The compiler's own include directory also reaches the debug info; map it so that the image does
# not depend on where the cross toolchain is installed.
CROSS_ROOT := $(abspath $(dir $(shell command -v $(CC) 2>/dev/null))/..)
KPREFIXMAP := -ffile-prefix-map=$(CROSS_ROOT)=/cross
KCFLAGS := -std=c11 -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
           -mno-red-zone -mcmodel=kernel -mgeneral-regs-only -fno-omit-frame-pointer \
           -Wall -Wextra -Werror -Wdate-time -ffile-prefix-map=$(SRCDIR)=. $(KPREFIXMAP) -Isdk/include \
           -DKAMOS_DEBUG=$(KDEBUG) -DKAMOS_KTEST=$(KAMOS_KTEST)

KERNEL := $(BUILD)/kernel.elf
ISO    := $(BUILD)/kamos.iso
INITRD := $(BUILD)/initrd.tar

# Kernel sources (ADR-0003, ADR-0002). Only .c and .asm are built; there is no .S. $(sort) orders
# the lists by byte value, so the link order does not depend on the file system.
KSRC_DIRS ?= boot arch/x86_64 hal ntoskrnl tests/mm/kernel
KSRC_C    := $(sort $(shell find $(KSRC_DIRS) -name '*.c' 2>/dev/null))
KSRC_ASM  := $(sort $(shell find $(KSRC_DIRS) -name '*.asm' 2>/dev/null))
KOPT      ?= $(KOPT_DEFAULT)
# NASM has no prefix map: its DWARF names the absolute build directory, which breaks
# reproducibility. Assembly gets symbols only. For line-level debugging of assembly in a private
# build, pass KASMFLAGS="-g -F dwarf" (the image is then path dependent).
KASMFLAGS ?=
# 1 = link the libgcc built with -mno-red-zone (ADR-0003: only if the kernel needs it).
KERNEL_LIBGCC ?= 0

# KERNEL_PLACEHOLDER=1 forces the placeholder kernel (a known, tiny kernel for testing the harness
# and the QEMU profiles) even when kernel sources exist.
KERNEL_PLACEHOLDER ?= 0
KUSE_PLACEHOLDER := $(if $(filter 1,$(KERNEL_PLACEHOLDER)),1,$(if $(strip $(KSRC_C) $(KSRC_ASM)),,1))
ifeq ($(KUSE_PLACEHOLDER),1)
# No kernel source (or the placeholder was requested): build the placeholder.
KERNEL_KIND := placeholder
KERNEL_ASM  := tools/image/placeholder/entry.asm
KERNEL_LD   := tools/image/placeholder/placeholder.ld
KOBJS       := $(BUILD)/entry.o
KLIBS       :=
else
# The entry symbol is read from ENTRY() in the linker script (ADR-0002); it is not set here.
KERNEL_KIND := sources
KERNEL_LD   ?= arch/x86_64/boot/kernel.ld
ifeq ($(wildcard $(KERNEL_LD)),)
$(error kernel sources found but the linker script $(KERNEL_LD) does not exist)
endif
KOBJS := $(sort $(addprefix $(BUILD)/obj/,$(addsuffix .o,$(KSRC_C) $(KSRC_ASM))))
ifeq ($(KERNEL_LIBGCC),1)
KLIBS := $(BUILD)/libgcc-nodebug.a
KLIBGCC_SRC := $(shell $(CC) $(KCFLAGS) -print-libgcc-file-name)
else
KLIBS :=
endif
endif

QEMU_BASE := $(QEMU) -machine q35 -cpu $(QEMU_CPU) -m $(QEMU_MEM) -cdrom $(ISO) -no-reboot

.PHONY: FORCE all toolchain-check headers-check iso run run-serial debug test clean package

all: $(KERNEL) headers-check

toolchain-check:
	@tools/check-toolchain.sh "$(CROSS)"

# Every public header must compile alone with the kernel flags.
headers-check: | $(BUILD)
	@for h in sdk/include/kamos/*.h; do \
	  printf '#include <kamos/%s>\n' "$$(basename $$h)" | \
	    $(CC) $(KCFLAGS) -x c -fsyntax-only - || { echo "FAIL $$h"; exit 1; }; \
	done; echo "headers-check: OK"

$(BUILD):
	mkdir -p $@

$(BUILD)/entry.o: $(KERNEL_ASM) | $(BUILD)
	$(NASM) -f elf64 -o $@ $<

# The flags are recorded in a stamp that every object depends on, so that a change of profile or
# of KOPT rebuilds them even though no source changed.
$(BUILD)/.kflags: FORCE | $(BUILD)
	@printf '%s\n' '$(KCFLAGS) | $(KOPT) | $(KASMFLAGS)' | cmp -s - $@ || \
	  printf '%s\n' '$(KCFLAGS) | $(KOPT) | $(KASMFLAGS)' > $@

FORCE:

$(BUILD)/obj/%.c.o: %.c $(BUILD)/.kflags
	@mkdir -p $(@D)
	$(CC) $(KCFLAGS) $(KOPT) -MMD -MP -c -o $@ $<

$(BUILD)/obj/%.asm.o: %.asm $(BUILD)/.kflags
	@mkdir -p $(@D)
	$(NASM) -f elf64 $(KASMFLAGS) -MD $(@:.o=.d) -MP -MT $@ -o $@ $<

# libgcc is built with -g and its debug info names the directory where the toolchain was built.
# Strip it so that the kernel does not depend on the machine that built the compiler.
$(BUILD)/libgcc-nodebug.a: $(KLIBGCC_SRC) | $(BUILD)
	$(OBJCOPY) -D --strip-debug $< $@

$(KERNEL): $(KOBJS) $(KERNEL_LD) $(KLIBS)
	$(LD) -n -nostdlib --build-id=none -T $(KERNEL_LD) -o $@ $(KOBJS) $(KLIBS)
	grub-file --is-x86-multiboot2 $@
	@! readelf -d $@ 2>/dev/null | grep -q NEEDED
	@echo "kernel: $@ ($(KERNEL_KIND), Multiboot2 OK, no dynamic dependencies)"

-include $(KOBJS:.o=.d)

USER_TEST_SRC := tests/ps/user/hello.asm
USER_TEST_LD  := tests/ps/user/user.ld
USER_MODES    := hello:0 userpf:1 badrip_nc:2 badrip_kern:3 iso_a:4 iso_b:5 badrsp:6

ifeq ($(KAMOS_KTEST),1)
ifneq ($(KUSE_PLACEHOLDER),1)
ifneq ($(filter ntoskrnl,$(KSRC_DIRS)),)
ifneq ($(wildcard $(USER_TEST_SRC)),)
BUILD_USER_INITRD := 1
endif
endif
endif
endif

ifdef BUILD_USER_INITRD
USER_ELFS := $(foreach m,$(USER_MODES),$(BUILD)/initrd/$(firstword $(subst :, ,$(m))).elf)

define USER_ELF_RULE
$(BUILD)/initrd/$(1).elf: $(USER_TEST_SRC) $(USER_TEST_LD) | $(BUILD)
	@mkdir -p $(BUILD)/initrd $(BUILD)/user-obj
	$(NASM) -f elf64 -DMODE=$(2) -o $(BUILD)/user-obj/$(1).o $(USER_TEST_SRC)
	$(LD) -n -nostdlib --build-id=none -T $(USER_TEST_LD) -o $$@ $(BUILD)/user-obj/$(1).o
	@! readelf -d $$@ 2>/dev/null | grep -q NEEDED
endef

$(foreach m,$(USER_MODES),$(eval $(call USER_ELF_RULE,$(firstword $(subst :, ,$(m))),$(word 2,$(subst :, ,$(m))))))

$(INITRD): $(USER_ELFS) | $(BUILD)
	find $(BUILD)/initrd -exec touch -h -d @$(SOURCE_DATE_EPOCH) {} +
	tar --sort=name --mtime=@$(SOURCE_DATE_EPOCH) --owner=0 --group=0 --numeric-owner \
	    --format=ustar -C $(BUILD)/initrd -cf $@ $(sort $(notdir $(USER_ELFS)))
else
$(INITRD): | $(BUILD)
	tar --sort=name --mtime=@$(SOURCE_DATE_EPOCH) --owner=0 --group=0 --numeric-owner \
	    --format=ustar -cf $@ -T /dev/null
endif

iso: $(ISO)
$(ISO): $(KERNEL) $(INITRD) boot/grub/grub.cfg
	rm -rf $(BUILD)/iso && mkdir -p $(BUILD)/iso/boot/grub
	cp $(KERNEL) $(INITRD) $(BUILD)/iso/boot/
	cp boot/grub/grub.cfg $(BUILD)/iso/boot/grub/grub.cfg
	find $(BUILD)/iso -exec touch -h -d @$(SOURCE_DATE_EPOCH) {} +
	grub-mkrescue $(if $(GRUB_DIR),-d $(GRUB_DIR)) -o $@ $(BUILD)/iso --modification-date=$$(date -u -d @$(SOURCE_DATE_EPOCH) +%Y%m%d%H%M%S00) \
	  -- -iso_nowtime =$(SOURCE_DATE_EPOCH) -alter_date_r b =$(SOURCE_DATE_EPOCH) / -- \
	  2>$(BUILD)/grub-mkrescue.log || \
	  { cat $(BUILD)/grub-mkrescue.log; exit 1; }
	@echo "iso: $@"

run: $(ISO)
	$(QEMU_BASE) -serial stdio

run-serial: $(ISO)
	timeout $(TIMEOUT_S) $(QEMU_BASE) -display none -serial file:$(BUILD)/serial.log || true
	cat $(BUILD)/serial.log

debug: $(ISO)
	$(QEMU_BASE) -serial stdio -s -S

# Boots headless and exits through isa-debug-exit (ADR-0010). 33 = all tests passed.
test: $(ISO)
	@tools/qemu/run-test.sh "$(ISO)" "$(BUILD)/serial.log" "$(TIMEOUT_S)" "$(QEMU_CPU)" "$(QEMU_MEM)"

package: $(ISO)
	cd $(BUILD) && sha256sum kamos.iso kernel.elf > SHA256SUMS && cat SHA256SUMS

clean:
	rm -rf $(BUILD)

# Host unit tests with sanitizers (owner A10): make test-host, make test-framework-selftest.
include tests/framework/host.mk
