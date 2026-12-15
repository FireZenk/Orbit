TARGET = orbit
OBJS = src/main.o src/util.o src/gfx.o src/image.o src/iso.o src/games.o \
       src/loader.o src/launch.o src/sctrl.o src/config.o src/ui.o

INCDIR   = src
CFLAGS   = -O2 -G0 -Wall -Wno-unused-function -std=gnu11
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS  = $(CFLAGS)

LIBS = -lintrafont -lpng -lz -lpspgu -lpsprtc -lpsppower -lm

BUILD_PRX      = 1
PSP_FW_VERSION = 660

EXTRA_TARGETS   = EBOOT.PBP
PSP_EBOOT_TITLE = Orbit
PSP_EBOOT_ICON  = assets/ICON0.PNG
PSP_EBOOT_PIC1  = assets/PIC1.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
