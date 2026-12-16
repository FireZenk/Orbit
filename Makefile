TARGET = orbit
OBJS = src/main.o src/util.o src/gfx.o src/image.o src/iso.o src/games.o \
       src/loader.o src/launch.o src/sctrl.o src/config.o src/ui.o \
       src/clockface.o src/slide.o src/audio.o src/osk.o src/plugins.o src/usb.o src/systems.o src/orbitctl_stub.o src/orbitctl_blob.o

INCDIR   = src
CFLAGS   = -O2 -G0 -Wall -Wno-unused-function -std=gnu11
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS  = $(CFLAGS)

LIBS = -lintrafont -lpng -lz -lpspgu -lpsprtc -lpsppower -lpspkubridge -lpspusb -lpspatrac3 -lpspaudio -lpsputility -lm

BUILD_PRX      = 1
PSP_FW_VERSION = 660

EXTRA_TARGETS   = EBOOT.PBP
PSP_EBOOT_TITLE = Orbit
PSP_EBOOT_ICON  = assets/ICON0.PNG
PSP_EBOOT_PIC1  = assets/PIC1.PNG

# make DEMO_SLIDE=1: SELECT fakes the PSP Go slider (for emulators)
ifeq ($(DEMO_SLIDE),1)
CFLAGS += -DORBIT_DEMO_SLIDE
endif

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

# kernel helper that reads the slider, embedded in the EBOOT
kmod/orbitctl.prx: kmod/main.c kmod/exports.exp
	$(MAKE) -C kmod

src/orbitctl_blob.o: kmod/orbitctl.prx

# rebuild every object when a header changes (structs are shared between files)
$(OBJS): $(wildcard src/*.h)
