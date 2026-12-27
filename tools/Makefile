CROSS_COMPILE ?= aarch64-linux-gnu-
CC := $(CROSS_COMPILE)gcc

all: t2e-reboot-bootloader t2e-display-test

t2e-reboot-bootloader: t2e-reboot-bootloader.c
	$(CC) -nostdlib -static -Os -Wall -Wextra -Werror $< -o $@

t2e-display-test: t2e_display_test.c
	$(CC) -O2 -Wall -Wextra -Werror $< -o $@

clean:
	rm -f t2e-reboot-bootloader t2e-display-test

.PHONY: all clean
