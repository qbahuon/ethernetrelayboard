// Exécution temporaire sur Repos V2. GPIO quasi-bidirectionnels.
#define PIN(n) (*(volatile unsigned *)(0x50004200u + 4u*(n)))
static unsigned transfer(unsigned v) {
    unsigned r = 0;
    for (unsigned mask=128; mask; mask>>=1) {
        PIN(5) = !!(v & mask);
        __asm volatile("nop; nop; nop; nop");
        PIN(7) = 1;
        r = (r<<1) | PIN(6);
        PIN(7) = 0;
    }
    return r;
}
static unsigned command(unsigned op, unsigned data) {
    PIN(4)=0;
    transfer(op);
    unsigned result=transfer(data);
    PIN(4)=1;
    return result;
}
__attribute__((section(".start"))) void start(void) {
    volatile unsigned *out=(void *)0x20000300;
    PIN(7)=0;
    unsigned bank=command(0x1f,0)&3;
    command(0x9f,3); // BFS ECON1
    out[1]=command(0x12,0); // EREVID
    out[2]=command(0x12,0);
    command(0xbf,3); // BFC ECON1
    out[3]=command(0x1f,0)&3;
    command(0x9f,3);
    out[4]=command(0x1f,0)&3;
    command(0xbf,3^bank);
    PIN(5)=1;
    PIN(7)=1;
    out[0]=42;
    __asm volatile("bkpt 0");
    for (;;) {}
}
