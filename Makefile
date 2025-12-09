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
STRIP_CFLAG   = -nostdlib -fno-stack-protector -nostartfiles -nodefaultlibs -ffreestanding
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

# Target utama
all: build disk

# Menjalankan QEMU dengan disk image
run: build
	qemu-system-i386 -s -S -d int,cpu_reset -no-reboot \
		-drive file=$(OUTPUT_FOLDER)/$(DISK_NAME).bin,format=raw,if=ide,index=0,media=disk \
		-cdrom $(OUTPUT_FOLDER)/$(ISO_NAME).iso

# Membangun semua (termasuk memasukkan shell & clock ke disk)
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
		(qemu-img create -f raw $(OUTPUT_FOLDER)/$(DISK_NAME).bin 4M && \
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

# Meng-compile program user clock
clock: $(SOURCE_FOLDER)/crt0.s $(SOURCE_FOLDER)/clock.c $(SOURCE_FOLDER)/stdlib/string.c $(SOURCE_FOLDER)/user-linker.ld
	@$(ASM) $(AFLAGS) $(SOURCE_FOLDER)/crt0.s -o crt0.o
	@$(CC)  $(CFLAGS) -fno-pie $(SOURCE_FOLDER)/clock.c -o clock.o
	@$(CC)  $(CFLAGS) -fno-pie $(SOURCE_FOLDER)/stdlib/string.c -o string.o
	@$(LIN) -T $(SOURCE_FOLDER)/user-linker.ld -melf_i386 --oformat=binary \
		crt0.o clock.o string.o -o $(OUTPUT_FOLDER)/clock

# Target bantu untuk memasukkan semua file ke storage.bin
insert-files: inserter user-shell clock
	@echo Resetting disk image...
	@rm -f $(OUTPUT_FOLDER)/$(DISK_NAME).bin
	@qemu-img create -f raw $(OUTPUT_FOLDER)/$(DISK_NAME).bin 4M
	
	@echo Inserting shell into root directory...
	@$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/shell 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin
	
	@echo Inserting clock into root directory...
	@$(OUTPUT_FOLDER)/inserter $(OUTPUT_FOLDER)/clock 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin
	
	@echo Inserting intro.txt file into root directory...
	@$(OUTPUT_FOLDER)/inserter src/intro.txt 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin
	
	@echo Inserting wallpaper.txt file into root directory...
	@$(OUTPUT_FOLDER)/inserter src/wallpaper.txt 1 $(OUTPUT_FOLDER)/$(DISK_NAME).bin



