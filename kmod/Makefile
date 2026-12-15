TARGET = orbitctl
OBJS = main.o

CFLAGS  = -Os -G0 -Wall -std=gnu11
ASFLAGS = $(CFLAGS)

BUILD_PRX       = 1
PRX_EXPORTS     = exports.exp
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
PSP_FW_VERSION  = 660

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
