static const char cmd[] = "bootloader";

void _start(void) {
    register unsigned long x0 __asm__("x0") = 0xfee1deadUL;
    register unsigned long x1 __asm__("x1") = 0x28121969UL;
    register unsigned long x2 __asm__("x2") = 0xa1b2c3d4UL;
    register unsigned long x3 __asm__("x3") = (unsigned long)cmd;
    register unsigned long x8 __asm__("x8") = 142UL; /* __NR_reboot */
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x8) : "memory");

    x0 = 1;
    x8 = 93UL; /* __NR_exit */
    __asm__ volatile("svc #0" : : "r"(x0), "r"(x8));
    __builtin_unreachable();
}
