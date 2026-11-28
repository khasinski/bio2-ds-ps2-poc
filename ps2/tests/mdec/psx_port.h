/* host-test stand-in for ps2/include/psyq/psx_port.h (that directory shadows libc headers) */
#ifndef PSX_PORT_H
#define PSX_PORT_H
#define PSX_RAM_SIZE        0x200000
#define PSX_SCRATCHPAD_SIZE 0x400
extern unsigned char psx_ram[PSX_RAM_SIZE];
extern unsigned char psx_scratchpad[PSX_SCRATCHPAD_SIZE];
void psx_mock_hit(const char *func, const char *file, int line);
void psx_trap(int code);
#define PSX_MOCK() ((void)0)
#endif
