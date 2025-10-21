NAME    = i2c_blocking_main
CPU     = cortex-m0plus
ARMGNU  = arm-none-eabi
AFLAGS  = --warn --fatal-warnings -mcpu=$(CPU) -g
CFLAGS  = -mcpu=$(CPU) -mthumb -mfloat-abi=soft -ffreestanding -nostartfiles -g -O0 -fpic -I./headers
LDFLAGS = -nostartfiles -T memmap.ld -specs=nosys.specs
PICO_SDK_PATH = /home/gogada/pico-sdk
PICOTOOL = /usr/local/bin

# default target
all: $(NAME).uf2

# --- Boot stage 2 ---
boot2.bin : boot2.s memmap_boot2.ld
	$(ARMGNU)-as $(AFLAGS) boot2.s -o boot2.o
	$(ARMGNU)-ld -T memmap_boot2.ld boot2.o -o boot2.elf
	$(ARMGNU)-objcopy -O binary boot2.elf boot2.bin

boot2_patch.o : boot2.bin
	$(PICO_SDK_PATH)/src/rp2040/boot_stage2/pad_checksum -p 256 -s 0xFFFFFFFF boot2.bin boot2_patch.s
	$(ARMGNU)-as $(AFLAGS) boot2_patch.s -o boot2_patch.o

# --- Object files ---
uart.o: uart.c
	$(ARMGNU)-gcc $(CFLAGS) -c uart.c -o uart.o

$(NAME).o: $(NAME).c
	$(ARMGNU)-gcc $(CFLAGS) -c $(NAME).c -o $(NAME).o

# --- Link ---
$(NAME).elf : memmap.ld boot2_patch.o uart.o $(NAME).o
	$(ARMGNU)-gcc -mcpu=$(CPU) -mthumb -nostartfiles -T memmap.ld \
	boot2_patch.o uart.o $(NAME).o -o $(NAME).elf -specs=nosys.specs

# --- Generate binary and UF2 ---
$(NAME).bin : $(NAME).elf
	$(ARMGNU)-objcopy -O binary $(NAME).elf $(NAME).bin
	$(ARMGNU)-objdump -D $(NAME).elf > $(NAME).list

$(NAME).uf2 : $(NAME).bin
	$(PICOTOOL)/picotool uf2 convert $(NAME).bin $(NAME).uf2 -o 0x10000000 --family rp2040

# --- Cleanup ---
clean:
	rm -f *.bin *.o *.elf *.list *.uf2 boot2_patch.*

