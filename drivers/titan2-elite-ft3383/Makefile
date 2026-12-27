obj-m += titan2-elite-ft3383.o
titan2-elite-ft3383-y := t2e-ft3383-drv.o ft3383-core.o

KDIR ?= $(CURDIR)/../../out/kbuild
ARCH ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

test:
	gcc -O2 -g -fsanitize=address,undefined -Wall -Wextra -Werror \
		test_ft3383.c ft3383-core.c -o /tmp/test_ft3383
	/tmp/test_ft3383

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
	rm -f /tmp/test_ft3383
