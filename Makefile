# Command-line build for the register-level examples (arm-none-eabi-gcc).
#   make                        builds every example  -> build/<name>.elf / .bin
#   make 05_spwm_single_phase   builds just one
#   make host-test              runs the PC tests of common/pwm_math.h
#   make HOST_CC=clang host-test   (any C99 compiler for your PC)
#
# The CMSIS headers, startup file and system_stm32g4xx.c are taken from the
# CubeIDE project in 01_1Hz_PWM, so nothing has to be downloaded.
#
# Flash: copy build/<name>.bin onto the NOD_G431RB drive that the Nucleo's
# ST-LINK shows up as, or use STM32CubeProgrammer / st-flash / openocd.

EXAMPLES := 02_pot_pwm 03_pwm_alignment 04_complementary_deadtime \
            05_spwm_single_phase 06_spwm_three_phase

P01     := 01_1Hz_PWM
CMSIS   := $(P01)/Drivers/CMSIS
STARTUP := $(P01)/Core/Startup/startup_stm32g431rbtx.s
SYSTEM  := $(P01)/Core/Src/system_stm32g4xx.c

CC      := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
SIZE    := arm-none-eabi-size
HOST_CC ?= gcc

ARCH    := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
CFLAGS  := $(ARCH) -std=gnu11 -Os -g3 -Wall -Wextra -DSTM32G431xx \
           -ffunction-sections -fdata-sections \
           -Icommon -I$(CMSIS)/Device/ST/STM32G4xx/Include -I$(CMSIS)/Include
LDFLAGS := $(ARCH) -T tools/STM32G431RB_FLASH.ld -Wl,--gc-sections \
           --specs=nano.specs -lm -Wl,--no-warn-rwx-segments

.PHONY: all clean host-test $(EXAMPLES)
.PRECIOUS: build/%.elf
all: $(EXAMPLES)

$(EXAMPLES): %: build/%.bin

build/%.elf: %/main.c common/g431_common.h common/pwm_math.h $(STARTUP) $(SYSTEM)
	@mkdir -p build
	$(CC) $(CFLAGS) $< $(SYSTEM) $(STARTUP) $(LDFLAGS) -Wl,-Map=build/$*.map -o $@
	@$(SIZE) $@

build/%.bin: build/%.elf
	$(OBJCOPY) -O binary $< $@

host-test:
	@mkdir -p build
	$(HOST_CC) -std=gnu99 -O1 -Wall -Wextra -Icommon tests/test_pwm_math.c -lm -o build/test_pwm_math
	./build/test_pwm_math build/methods.csv

clean:
	rm -rf build
