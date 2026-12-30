STACK ?= 1280
BSP ?= ../M051BSP
LIB = $(BSP)/Library
DEV = $(LIB)/Device/Nuvoton/M051Series
DRV = $(LIB)/StdDriver
OUT = build/nc1601-spi1
SRC = APROM_main.c $(DEV)/Source/GCC/startup_M051Series.S $(DEV)/Source/system_M051Series.c \
      $(addprefix $(DRV)/src/,clk.c timer.c wdt.c sys.c gpio.c spi.c FMC.c retarget.c)
.PHONY: all image
all: full
image:
	mkdir -p build
	sed 's/__etext = \.;/__etext = ALIGN(4);/;s/LENGTH = 0x10000.*/LENGTH = 0xF000/' $(DEV)/Source/GCC/gcc_arm.ld > build/m051.ld
	echo 'ASSERT((LOADADDR(.data) % 4) == 0, "Cortex-M0: unaligned .data load")' >> build/m051.ld
	grep -q 'LENGTH = 0xF000' build/m051.ld
	arm-none-eabi-gcc $(CPPFLAGS) -mcpu=cortex-m0 -mthumb -Os -g -Wall -ffunction-sections -fdata-sections \
	  -I$(DEV)/Include -I$(LIB)/CMSIS/Include -I$(DRV)/inc \
	  -D__STARTUP_CLEAR_BSS -D__START=main -D__STACK_SIZE=$(STACK) -nostartfiles \
	  --specs=nano.specs --specs=nosys.specs -Tbuild/m051.ld -Wl,--gc-sections \
	  $(SRC) -o $(OUT).elf
	arm-none-eabi-size $(OUT).elf
	arm-none-eabi-objcopy -O binary $(OUT).elf $(OUT).bin
	test $$(wc -c < $(OUT).bin) -le 61440

.PHONY: diagnostic
diagnostic:
	$(MAKE) image OUT=build/nc1601-diag SRC="diagnostic.c $(DEV)/Source/GCC/startup_M051Series.S $(DEV)/Source/system_M051Series.c $(DRV)/src/retarget.c"

.PHONY: ping
ping:
	$(MAKE) image OUT=build/nc1601-ping CPPFLAGS=-DPING_ONLY

.PHONY: web
web:
	$(MAKE) image OUT=build/nc1601-web CPPFLAGS=-DWEB_TEST

.PHONY: full
full:
	python3 firmware/embed.py
	$(MAKE) image STACK=1024 OUT=build/nc1601 CPPFLAGS="-DNC_FULL -fstack-usage"
