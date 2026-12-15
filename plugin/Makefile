TARGET = orbitboot
OBJS = main.o

CFLAGS  = -Os -G0 -Wall -fno-builtin -std=gnu11
ASFLAGS = $(CFLAGS)

BUILD_PRX       = 1
PRX_EXPORTS     = exports.exp
USE_KERNEL_LIBS = 1
PSP_FW_VERSION  = 660

LIBS = -lpspsystemctrl_kernel -lpsploadcore_kernel_660 -lpsprtc_driver

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
