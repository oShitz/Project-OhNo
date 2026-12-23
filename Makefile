TARGET   := game
SOURCES  := src
INCLUDES := include

export PATH := $(DEVKITARM)/bin:$(PATH)
PREFIX := arm-none-eabi-

CC      := $(PREFIX)gcc
OBJCOPY := $(PREFIX)objcopy
GBAFIX  := gbafix

ARCH    := -mthumb -mthumb-interwork
CFLAGS  := -g -Wall -O2 -mcpu=arm7tdmi -mtune=arm7tdmi -fomit-frame-pointer -ffast-math $(ARCH)
LDFLAGS := $(ARCH) -specs=gba.specs -Wl,-Map,$(TARGET).map

CFILES  := $(wildcard $(SOURCES)/*.c)
OFILES  := $(CFILES:.c=.o)

all: $(TARGET).gba

$(TARGET).gba: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@
	$(GBAFIX) $@

$(TARGET).elf: $(OFILES)
	$(CC) $(OFILES) $(LDFLAGS) -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OFILES) $(TARGET).elf $(TARGET).gba $(TARGET).map
