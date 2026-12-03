# Makefile for kacchiOS
# Owner : 2203149 (extended from the original kacchiOS Makefile)

CC = gcc
LD = ld
AS = as

CFLAGS  = -m32 -ffreestanding -O2 -Wall -Wextra -nostdinc \
          -fno-builtin -fno-stack-protector -fno-pie -I.
ASFLAGS = --32
LDFLAGS = -m elf_i386

# boot + drivers (original kacchiOS)
OBJS  = boot.o kernel.o serial.o string.o
# utilities
OBJS += kprintf.o
# memory manager
OBJS += memory.o stack.o
# process manager
OBJS += process.o ipc.o sleep.o demo.o
# scheduler
OBJS += scheduler.o ctxsw.o
# interrupts and timer
OBJS += interrupts.o isr.o timer.o

all: kernel.elf

kernel.elf: $(OBJS) link.ld
	$(LD) $(LDFLAGS) -T link.ld -o $@ $(OBJS)

%.o: %.c *.h
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.S
	$(AS) $(ASFLAGS) $< -o $@

run: kernel.elf
	qemu-system-i386 -kernel kernel.elf -m 64M -serial stdio -display none

run-vga: kernel.elf
	qemu-system-i386 -kernel kernel.elf -m 64M -serial mon:stdio

debug: kernel.elf
	qemu-system-i386 -kernel kernel.elf -m 64M -serial stdio -display none -s -S &
	@echo "Waiting for GDB connection on port 1234..."
	@echo "In another terminal run: gdb -ex 'target remote localhost:1234' -ex 'symbol-file kernel.elf'"

clean:
	rm -f *.o kernel.elf

.PHONY: all run run-vga debug clean
