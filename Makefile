# Compiler & linker
ASM           = nasm
LIN           = ld
CC            = gcc

# Directory
SOURCE_FOLDER = src
OUTPUT_FOLDER = bin
ISO_NAME      = OS2025
DISK_NAME     = storage

# Flags
WARNING_CFLAG = -Wall -Wextra -Werror
DEBUG_CFLAG   = -fshort-wchar -g
STRIP_CFLAG   = -nostdlib -fno-stack-protector -nostartfiles -nodefaultlibs -ffreestanding -mgeneral-regs-only
CFLAGS        = $(DEBUG_CFLAG) $(WARNING_CFLAG) $(STRIP_CFLAG) -m32 -c -I$(SOURCE_FOLDER)
AFLAGS        = -f elf32 -g -F dwarf
LFLAGS        = -T $(SOURCE_FOLDER)/linker.ld -melf_i386

# Daftar file object kernel
KERNEL_OBJS = $(OUTPUT_FOLDER)/kernel-entrypoint.o \
              $(OUTPUT_FOLDER)/intsetup.o \
              $(OUTPUT_FOLDER)/kernel.o \
              $(OUTPUT_FOLDER)/gdt.o \
              $(OUTPUT_FOLDER)/idt.o \
              $(OUTPUT_FOLDER)/paging.o \
              $(OUTPUT_FOLDER)/string.o \
              $(OUTPUT_FOLDER)/portio.o \
              $(OUTPUT_FOLDER)/framebuffer.o \
              $(OUTPUT_FOLDER)/interrupt.o \
              $(OUTPUT_FOLDER)/keyboard.o \
              $(OUTPUT_FOLDER)/disk.o \
              $(OUTPUT_FOLDER)/ext2.o \
			  $(OUTPUT_FOLDER)/process.o \
			  $(OUTPUT_FOLDER)/scheduler.o \
              $(OUTPUT_FOLDER)/context-switch.o \
			  $(OUTPUT_FOLDER)/cmos.o \
			  $(OUTPUT_FOLDER)/speaker.o \
			  $(OUTPUT_FOLDER)/serial.o \
			  $(OUTPUT_FOLDER)/video.o \
			  $(OUTPUT_FOLDER)/mouse.o \


# Target utama
all: build disk

# Menjalankan QEMU dengan disk image
run: build
	qemu-system-i386 -s -S -d int,cpu_reset -no-reboot \
		-serial file:$(OUTPUT_FOLDER)/serial.log \
		-machine pcspk-audiodev=snd0 \
		-audiodev pa,id=snd0,out.latency=20000 \
		-drive file=$(OUTPUT_FOLDER)/$(DISK_NAME).bin,format=raw,if=ide,index=0,media=disk \
		-cdrom $(OUTPUT_FOLDER)/$(ISO_NAME).iso

run-persist: kernel iso
	qemu-system-i386 -s -S -d int,cpu_reset -no-reboot \
		-serial file:$(OUTPUT_FOLDER)/serial.log \
		-machine pcspk-audiodev=snd0 \
		-audiodev pa,id=snd0,out.latency=20000 \
		-drive file=$(OUTPUT_FOLDER)/$(DISK_NAME).bin,format=raw,if=ide,index=0,media=disk \
		-cdrom $(OUTPUT_FOLDER)/$(ISO_NAME).iso

# Menjalankan QEMU tanpa debug (no gdb). Log kernel & output console muncul di terminal (serial)
run-nodbg: build
	qemu-system-i386 \
		-no-reboot \
		-serial stdio \
		-machine pcspk-audiodev=snd0 \
		-audiodev pa,id=snd0,out.latency=20000 \
		-drive file=$(OUTPUT_FOLDER)/$(DISK_NAME).bin,format=raw,if=ide,index=0,media=disk \
		-cdrom $(OUTPUT_FOLDER)/$(ISO_NAME).iso

# Sama seperti run-nodbg, tetapi memakai disk yang sudah ada (file dan progres game tidak hilang)
run-nodbg-persist: kernel iso
	qemu-system-i386 \
		-no-reboot \
		-serial stdio \
		-machine pcspk-audiodev=snd0 \
		-audiodev pa,id=snd0,out.latency=20000 \
		-drive file=$(OUTPUT_FOLDER)/$(DISK_NAME).bin,format=raw,if=ide,index=0,media=disk \
		-cdrom $(OUTPUT_FOLDER)/$(ISO_NAME).iso

# Membangun semua (termasuk memasukkan shell ke disk)
build: iso insert-files

# Membersihkan file hasil build
clean:
	rm -rf *.o $(OUTPUT_FOLDER)/*

# Membuat kernel (file object)
$(OUTPUT_FOLDER)/kernel-entrypoint.o: $(SOURCE_FOLDER)/kernel-entrypoint.s
	@$(ASM) $(AFLAGS) $< -o $@

$(OUTPUT_FOLDER)/intsetup.o: $(SOURCE_FOLDER)/intsetup.s
	@$(ASM) $(AFLAGS) $< -o $@

$(OUTPUT_FOLDER)/kernel.o: $(SOURCE_FOLDER)/kernel.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/gdt.o: $(SOURCE_FOLDER)/gdt.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/idt.o: $(SOURCE_FOLDER)/idt.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/paging.o: $(SOURCE_FOLDER)/paging.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/string.o: $(SOURCE_FOLDER)/stdlib/string.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/portio.o: $(SOURCE_FOLDER)/portio.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/framebuffer.o: $(SOURCE_FOLDER)/framebuffer.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/interrupt.o: $(SOURCE_FOLDER)/interrupt.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/keyboard.o: $(SOURCE_FOLDER)/keyboard.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/disk.o: $(SOURCE_FOLDER)/disk.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/ext2.o: $(SOURCE_FOLDER)/ext2.c
	@$(CC) $(CFLAGS) $< -o $@
	
$(OUTPUT_FOLDER)/process.o: $(SOURCE_FOLDER)/process/process.c
	@mkdir -p $(OUTPUT_FOLDER)
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/scheduler.o: $(SOURCE_FOLDER)/scheduler/scheduler.c
	@mkdir -p $(OUTPUT_FOLDER)
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/context-switch.o: $(SOURCE_FOLDER)/scheduler/context-switch.s
	@$(ASM) $(AFLAGS) $< -o $@

$(OUTPUT_FOLDER)/cmos.o: $(SOURCE_FOLDER)/driver/cmos.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/speaker.o: $(SOURCE_FOLDER)/driver/speaker.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/serial.o: $(SOURCE_FOLDER)/driver/serial.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/video.o: $(SOURCE_FOLDER)/driver/video.c
	@$(CC) $(CFLAGS) $< -o $@

$(OUTPUT_FOLDER)/mouse.o: $(SOURCE_FOLDER)/driver/mouse.c
	@$(CC) $(CFLAGS) $< -o $@

# Melakukan linking kernel
kernel: $(KERNEL_OBJS)
	@$(LIN) $(LFLAGS) $(KERNEL_OBJS) -o $(OUTPUT_FOLDER)/kernel
	@echo Linking object files and generate elf32...

# Membuat ISO
iso: kernel
	@mkdir -p $(OUTPUT_FOLDER)/iso/boot/grub
	@cp $(OUTPUT_FOLDER)/kernel     $(OUTPUT_FOLDER)/iso/boot/
	@cp other/grub1                 $(OUTPUT_FOLDER)/iso/boot/grub/
	@cp $(SOURCE_FOLDER)/menu.lst   $(OUTPUT_FOLDER)/iso/boot/grub/
	@genisoimage -R \
		-b boot/grub/grub1 \
		-no-emul-boot \
		-boot-load-size 4 \
		-A $(ISO_NAME) \
		-input-charset utf8 \
		-quiet \
		-boot-info-table \
		-o $(OUTPUT_FOLDER)/$(ISO_NAME).iso \
		$(OUTPUT_FOLDER)/iso
	@rm -r $(OUTPUT_FOLDER)/iso/

# Membuat disk image 4MB (jika belum ada)
disk:
    @test -f $(OUTPUT_FOLDER)/$(DISK_NAME).bin || \
        (qemu-img create -f raw $(OUTPUT_FOLDER)/$(DISK_NAME).bin 16M && \
        echo "Disk image created: $(OUTPUT_FOLDER)/$(DISK_NAME).bin")

# --- TARGET BARU UNTUK USER MODE ---

# Meng-compile program host 'inserter'
# Menggunakan gcc host, BUKAN CFLAGS kernel
inserter: $(SOURCE_FOLDER)/external-inserter.c $(SOURCE_FOLDER)/ext2.c $(SOURCE_FOLDER)/stdlib/string.c
	@echo Compiling host program inserter...
	@gcc -g -I$(SOURCE_FOLDER) -o $(OUTPUT_FOLDER)/inserter \
		$(SOURCE_FOLDER)/external-inserter.c \
		$(SOURCE_FOLDER)/ext2.c \
		$(SOURCE_FOLDER)/stdlib/string.c

# Meng-compile user-shell (program Ring 3)
# Menggunakan CFLAGS kernel, karena ini target untuk OS kita
user-shell: $(SOURCE_FOLDER)/crt0.s $(SOURCE_FOLDER)/user-shell.c $(SOURCE_FOLDER)/stdlib/string.c $(SOURCE_FOLDER)/user-linker.ld
	@$(ASM) $(AFLAGS) $(SOURCE_FOLDER)/crt0.s -o crt0.o
	@$(CC) $(CFLAGS) -fno-pie $(SOURCE_FOLDER)/user-shell.c -o user-shell.o
	@$(CC) $(CFLAGS) -fno-pie $(SOURCE_FOLDER)/stdlib/string.c -o string.o
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=binary \
		crt0.o user-shell.o string.o -o $(OUTPUT_FOLDER)/shell
	@echo Linking user-shell and generate flat binary...
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=elf32-i386 \
		crt0.o user-shell.o string.o -o $(OUTPUT_FOLDER)/shell_elf
	@echo Linking user-shell and generate ELF32 for debugging...
	@rm -f *.o

clock: $(SOURCE_FOLDER)/crt0.s $(SOURCE_FOLDER)/clock.c $(SOURCE_FOLDER)/user-linker.ld
	@$(ASM) $(AFLAGS) $(SOURCE_FOLDER)/crt0.s -o crt0.o
	@$(CC) $(CFLAGS) -fno-pie $(SOURCE_FOLDER)/clock.c -o clock.o
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=binary \
		crt0.o clock.o -o $(OUTPUT_FOLDER)/clock
	@echo Linking clock...
	@rm -f *.o

hello: $(SOURCE_FOLDER)/crt0.s $(SOURCE_FOLDER)/external/hello.c $(SOURCE_FOLDER)/user-linker.ld
	@$(ASM) $(AFLAGS) $(SOURCE_FOLDER)/crt0.s -o crt0.o
	@$(CC) $(CFLAGS) -fno-pie $(SOURCE_FOLDER)/external/hello.c -o hello.o
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=binary \
		crt0.o hello.o -o $(OUTPUT_FOLDER)/hello
	@rm -f *.o

donut: $(SOURCE_FOLDER)/crt0.s $(SOURCE_FOLDER)/donut.c $(SOURCE_FOLDER)/user-linker.ld
	@$(ASM) $(AFLAGS) $(SOURCE_FOLDER)/crt0.s -o crt0.o
	@$(CC) $(CFLAGS) -fno-pie $(SOURCE_FOLDER)/donut.c -o donut.o
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=binary \
		crt0.o donut.o -o $(OUTPUT_FOLDER)/donut
	@rm -f *.o

game: $(SOURCE_FOLDER)/crt0.s $(SOURCE_FOLDER)/game.c $(SOURCE_FOLDER)/user-linker.ld
	@$(ASM) $(AFLAGS) $(SOURCE_FOLDER)/crt0.s -o crt0.o
	@$(CC) $(CFLAGS) -fno-pie $(SOURCE_FOLDER)/game.c -o game.o
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=binary \
		crt0.o game.o -o $(OUTPUT_FOLDER)/game
	@rm -f *.o

# RING 0: game FPS. Dioptimasi (-O2) karena seluruh gambar 3D dihitung oleh CPU.
# -fno-tree-loop-distribute-patterns: jangan ubah loop menjadi panggilan memset/memcpy
RING0_SRCS   = $(wildcard $(SOURCE_FOLDER)/ring0/*.c)
RING0_OBJS   = $(patsubst $(SOURCE_FOLDER)/ring0/%.c,$(OUTPUT_FOLDER)/ring0-obj/%.o,$(RING0_SRCS))
RING0_CFLAGS = $(CFLAGS) -fno-pie -O2 -fno-tree-loop-distribute-patterns

$(OUTPUT_FOLDER)/ring0-obj/%.o: $(SOURCE_FOLDER)/ring0/%.c $(wildcard $(SOURCE_FOLDER)/ring0/*.h)
	@mkdir -p $(@D)
	@$(CC) $(RING0_CFLAGS) $< -o $@

ring0: $(RING0_OBJS) $(SOURCE_FOLDER)/crt0.s $(SOURCE_FOLDER)/user-linker.ld ring0-assets
	@$(ASM) $(AFLAGS) $(SOURCE_FOLDER)/crt0.s -o $(OUTPUT_FOLDER)/ring0-obj/crt0.o
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=binary \
		$(OUTPUT_FOLDER)/ring0-obj/crt0.o $(RING0_OBJS) -o $(OUTPUT_FOLDER)/ring0
	@echo Linking ring0...

# Tekstur, sprite, font, dan level (butuh python3, tanpa library tambahan)
ring0-assets:
	@mkdir -p $(OUTPUT_FOLDER)
	@python3 tools/ring0/mkassets.py $(OUTPUT_FOLDER)/ring0.dat

# Target bantu untuk memasukkan 'shell' ke 'storage.bin'
insert-files: inserter user-shell clock hello donut game ring0
	@echo Resetting disk image...
	@rm -f $(OUTPUT_FOLDER)/$(DISK_NAME).bin
	@qemu-img create -f raw $(OUTPUT_FOLDER)/$(DISK_NAME).bin 16M
	
	@echo Inserting shell into root directory...
	@$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/shell 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin

	@echo Inserting clock program into root directory...
	@$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/clock 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin

	@echo Inserting hello program...
	@$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/hello 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin
	
	@echo Inserting intro.txt file into root directory...
	@$(OUTPUT_FOLDER)/inserter src/intro.txt 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin
	
	@echo Inserting wallpaper.txt file into root directory...
	@$(OUTPUT_FOLDER)/inserter src/wallpaper.txt 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin

	@echo Inserting donut program...
	@$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/donut 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin
	
	@echo Inserting Shell Script...
	@$(OUTPUT_FOLDER)/inserter src/script.sh 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin

	@echo Inserting Bad Apple parts...
	@for f in src/ba[0-9][0-9][0-9]; do \
		filename=$$(basename $$f); \
		echo "Inserting $$filename..."; \
		$(OUTPUT_FOLDER)/inserter $$f 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin; \
	done
  
	@echo Inserting Game Tebak Angka...
	@$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/game 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin

	@echo Inserting RING 0...
	@$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/ring0 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin
	@$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/ring0.dat 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin

# --- TESTS ---

# Unit test filesystem driver di host (AddressSanitizer + UBSan)
test-fs:
	@mkdir -p $(OUTPUT_FOLDER)
	@gcc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined \
		-Wno-builtin-declaration-mismatch -I$(SOURCE_FOLDER) \
		tests/fs_test.c $(SOURCE_FOLDER)/ext2.c $(SOURCE_FOLDER)/stdlib/string.c \
		-o $(OUTPUT_FOLDER)/fs_test
	@$(OUTPUT_FOLDER)/fs_test

# Logika RING 0 di host (AddressSanitizer + UBSan); bot memainkan semua level sampai tamat.
# -m32 supaya fixed-point memakai kode assembly yang sama dengan di tapOS
test-ring0: ring0-assets
	@gcc -m32 -g -O2 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined \
		-I$(SOURCE_FOLDER) tests/ring0_test.c \
		$(filter-out $(SOURCE_FOLDER)/ring0/platform.c,$(RING0_SRCS)) -lm -o $(OUTPUT_FOLDER)/ring0_test
	@$(OUTPUT_FOLDER)/ring0_test $(OUTPUT_FOLDER)/ring0.dat

# Program yang sengaja crash, hanya dimasukkan ke disk khusus test
$(OUTPUT_FOLDER)/crash: tests/programs/crash.c $(SOURCE_FOLDER)/crt0.s $(SOURCE_FOLDER)/user-linker.ld
	@$(ASM) $(AFLAGS) $(SOURCE_FOLDER)/crt0.s -o $(OUTPUT_FOLDER)/crt0-test.o
	@$(CC) $(CFLAGS) -fno-pie tests/programs/crash.c -o $(OUTPUT_FOLDER)/crash.o
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=binary \
		$(OUTPUT_FOLDER)/crt0-test.o $(OUTPUT_FOLDER)/crash.o -o $@

# Program penguji grafis, keyboard event, speaker, dan alokasi memori
$(OUTPUT_FOLDER)/gfxtest: tests/programs/gfxtest.c $(SOURCE_FOLDER)/crt0.s $(SOURCE_FOLDER)/user-linker.ld
	@$(ASM) $(AFLAGS) $(SOURCE_FOLDER)/crt0.s -o $(OUTPUT_FOLDER)/crt0-gfxtest.o
	@$(CC) $(CFLAGS) -fno-pie tests/programs/gfxtest.c -o $(OUTPUT_FOLDER)/gfxtest.o
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=binary \
		$(OUTPUT_FOLDER)/crt0-gfxtest.o $(OUTPUT_FOLDER)/gfxtest.o -o $@

# End-to-end: boot di QEMU headless, ketik perintah, cek output (butuh python3).
# Tiga bagian yang tidak saling bergantung, dijalankan bersamaan dengan disk masing-masing
E2E_PARTS = files processes game

test-e2e: build $(OUTPUT_FOLDER)/crash $(OUTPUT_FOLDER)/gfxtest
	@for part in $(E2E_PARTS); do \
		cp $(OUTPUT_FOLDER)/$(DISK_NAME).bin $(OUTPUT_FOLDER)/test-$$part.bin; \
		$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/crash 1 $(OUTPUT_FOLDER)/test-$$part.bin > /dev/null; \
		$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/gfxtest 1 $(OUTPUT_FOLDER)/test-$$part.bin > /dev/null; \
	done
	@$(MAKE) --no-print-directory -j3 -k $(addprefix test-e2e-,$(E2E_PARTS))

test-e2e-files test-e2e-processes: test-e2e-%:
	@python3 tests/e2e.py $(OUTPUT_FOLDER)/$(ISO_NAME).iso $(OUTPUT_FOLDER)/test-$*.bin $* \
		> $(OUTPUT_FOLDER)/e2e-$*.log 2>&1; status=$$?; cat $(OUTPUT_FOLDER)/e2e-$*.log; exit $$status

test-e2e-game:
	@python3 tests/e2e_game.py $(OUTPUT_FOLDER)/$(ISO_NAME).iso $(OUTPUT_FOLDER)/test-game.bin \
		> $(OUTPUT_FOLDER)/e2e-game.log 2>&1; status=$$?; cat $(OUTPUT_FOLDER)/e2e-game.log; exit $$status

test: test-fs test-ring0 test-e2e

.PHONY: all run run-persist run-nodbg run-nodbg-persist build clean kernel iso disk inserter user-shell clock hello donut game ring0 ring0-assets insert-files test test-fs test-ring0 test-e2e test-e2e-files test-e2e-processes test-e2e-game
