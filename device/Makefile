# PLEROMA for the Pocket Master: the device firmware (Molecular's Makefile, renamed). Run through the toolchain container:
#   ../../toolchain/nds make -C device
# Flags as the MVsilicon SDK's examples (Example_GPIO/Debug/makefile), -O2 for the audio.
# A diagnostic build: make DIAG=-DDIAG_STEP_MS=10000 (the progress meter, hal.c).
# MVsilicon's BP10xx SDK, not in this tree: make SDK=... (no comment on the line itself: its spaces would join the value)
SDK ?= $(abspath ../../sdk/bp1048_sdk/MVsB1_Base_SDK)
CC := nds32le-elf-gcc
OUT := ../build/device
# -fno-peephole2 (in CFLAGS): GCC 4.9's nds32 port merges two single-float copies into fcpysd, a double-register
# instruction, even for a single-precision FPU; the guard below would catch it, this keeps it from being made.
ARCH := -mcmodel=medium -mcpu=d1088-spu -mext-dsp -mext-zol   # the v3f toolchain: ABI2 FP+, as the SDK libraries
CFLAGS := -O2 -g3 -Wall $(ARCH) -fmessage-length=0 -fsingle-precision-constant -fno-peephole2 -ffunction-sections -fdata-sections \
          -I$(SDK)/driver/driver/inc -I$(SDK)/driver/driver_api/inc -I$(SDK)/middleware/mv_utils/inc \
          -I. -I$(SDK)/startup -I../core -I../build -DHOST=1 -DFUNC_OS_EN=0 \
          $(if $(PL_NPAD),-DPL_NPAD=$(PL_NPAD)) $(if $(PL_TAPE_MAX),-DPL_TAPE_MAX=$(PL_TAPE_MAX)) -DUSER_DEFINE_MCLK_112896M_DIV_VALUE=11289600 -DUSER_DEFINE_MCLK_12288M_DIV_VALUE=12288000 $(DIAG)
LDFLAGS := -O2 -nostartfiles -static $(ARCH) -L$(SDK)/driver/driver -T app.ld -Wl,--gc-sections -mvh -Wl,-Map,$(OUT)/pleroma.map
SRCS := main.c hal.c usbmidi.c armlink.c startup/init.c $(SDK)/startup/interrupt.c retarget_shim.c \
        $(SDK)/driver/driver_api/src/dac_interface.c \
        $(SDK)/driver/driver_api/src/adc_interface.c
OBJS := $(patsubst %.c,$(OUT)/obj/%.o,$(notdir $(SRCS))) $(OUT)/obj/crt0.o
vpath %.c . startup $(SDK)/startup $(SDK)/driver/driver_api/src

all: $(OUT)/pleroma.bin

$(OUT)/obj/%.o: %.c
	@mkdir -p $(OUT)/obj
	$(CC) $(CFLAGS) -c $< -o $@
# main.c includes the whole core (core/pleroma.c): rebuilt when any of it changes (build 70)
$(OUT)/obj/main.o: $(wildcard ../core/*.c ../core/*.h ../core/vendor/*/*.c ../core/vendor/*/*.h ../core/vendor/*/*/*.c ../core/vendor/*/*/*.h)
$(OUT)/obj/crt0.o: $(SDK)/startup/crt0.S
	@mkdir -p $(OUT)/obj
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/pleroma.adx: $(OBJS) app.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJS) -lDriver $(DSPLIB)
	@# build 73: the FPU is single precision only: any double-precision instruction is a crash on the pedal
	@if nds32le-elf-objdump -d $@ | grep -qE '\s(fs2d|fd2s|fsi2d|fui2d|fd2u?iz?|faddd|fsubd|fmuld|fdivd|fsqrtd|fcmp[a-z]+d|fabsd|fcpyn?sd|fmfdr|fmtdr|fn?m(add|sub)d|fcmov[nz]d)\s'; then \
		echo "PLEROMA: double-precision FPU instructions in the image"; rm -f $@; exit 1; fi
$(OUT)/pleroma.bin: $(OUT)/pleroma.adx
	nds32le-elf-objcopy -S -O binary $< $@
	nds32le-elf-size $<

clean:
	rm -rf $(OUT)
.PHONY: all clean
