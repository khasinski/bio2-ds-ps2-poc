#ifndef BIO2_PS2_SPU2_H
#define BIO2_PS2_SPU2_H
void ps2_spu2_probe(void);
int ps2_spu2_init(void);
int ps2_spu2_upload(unsigned int addr, unsigned int size);
void ps2_spu2_voice(int n, unsigned int addr, unsigned short a1, unsigned short a2);
void ps2_spu2_note(int n, unsigned int addr, unsigned short pitch, short left, short right,
                   unsigned short adsr1, unsigned short adsr2);
void ps2_spu2_noise_clock(int clock);
void ps2_spu2_loop(int n, unsigned int addr);
void ps2_spu2_pitch(int n, unsigned short pitch);
void ps2_spu2_volume(int n, short left, short right);
void ps2_spu2_xa_volume(int left, int right);
void ps2_spu2_restore_volume(void);
void ps2_spu2_main(short left, short right);
void ps2_spu2_key(unsigned int voices, int on);
int ps2_spu2_level(int n);
void ps2_spu2_noise(unsigned int voices);
void ps2_spu2_wet(unsigned int voices);
void ps2_spu2_effect(int on, int left, int right, int mode);
#endif
