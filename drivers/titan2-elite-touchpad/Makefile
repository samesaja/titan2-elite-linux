obj-m += titan2-elite-touchpad.o
titan2-elite-touchpad-y := t2e-touchpad-drv.o cst76xx-core.o

KDIR ?= $(CURDIR)/../../out/kbuild
ARCH ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

test:
	gcc -O2 -g -fsanitize=address,undefined -Wall -Wextra -Werror \
		test_cst76xx.c cst76xx-core.c -o /tmp/test_cst76xx
	/tmp/test_cst76xx

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
	rm -f /tmp/test_cst76xx
