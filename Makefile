TARGET  := game
SOURCES := src

include $(DEVKITARM)/ds_rules

ARCH    := -march=armv5te -mtune=arm946e-s -mthumb
CFLAGS  := -g -Wall -O2 $(ARCH) -DARM9 -D__NDS__ -I$(LIBNDS)/include -I$(CALICO)/include
LDFLAGS := -specs=$(CALICO)/share/ds9.specs $(ARCH)
LIBS    := -L$(LIBNDS)/lib -L$(CALICO)/lib -lnds9 -lcalico_ds9

CFILES  := $(wildcard $(SOURCES)/*.c)
OFILES  := $(CFILES:.c=.o)

all: $(TARGET).nds

$(TARGET).elf: $(OFILES) ; $(CC) $(LDFLAGS) $(OFILES) $(LIBS) -o $@

%.o: %.c ; $(CC) $(CFLAGS) -c $< -o $@

clean: ; rm -f $(OFILES) $(TARGET).elf $(TARGET).nds