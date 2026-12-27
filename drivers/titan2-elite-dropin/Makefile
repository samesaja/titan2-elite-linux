# Build wrapper to compile drop-in titan2-keyboard.ko (AW9523B @ 11e01000/0x58)
# directly from npushkarev/titan2-linux against our Linux 7.2 tree.
KDIR ?= $(CURDIR)/../../out/kbuild
TITAN2_LINUX ?= $(CURDIR)/../../src/titan2-linux
KBD_SRC := $(TITAN2_LINUX)/platform-driver/native-keyboard-dev/keyboard
ARCH ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KDIR) M=$(KBD_SRC) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

clean:
	$(MAKE) -C $(KDIR) M=$(KBD_SRC) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
