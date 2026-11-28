/*
 *  PS2 port: GS -> EE VRAM readback for frame dumps.
 *
 *  Same transfer as PS2SDK's ps2_screenshot (ee/debug/src/screenshot.c, ps2dev, Academic Free
 *  License 2.0, see the ps2sdk LICENSE), with every busy-wait bounded: ps2_screenshot could hang
 *  forever waiting for GS FINISH / VIF1 while the game draws heavily, which looked like a game
 *  stall. On a timeout the transfer is aborted, the registers restored, and 0 is returned.
 */
#include <tamtypes.h>
#include <kernel.h>

#define EE_SYNCL() __asm__ volatile("sync.l")
#define WAIT_LIMIT 20000000

#define PS2SS_GIF_AD    0x0e

#define PS2SS_GIFTAG(NLOOP,EOP,PRE,PRIM,FLG,NREG) \
    ((u64)(NLOOP) << 0)   | \
    ((u64)(EOP)   << 15)  | \
    ((u64)(PRE)   << 46)  | \
    ((u64)(PRIM)  << 47)  | \
    ((u64)(FLG)   << 58)  | \
    ((u64)(NREG)  << 60)

#define PS2SS_GSBITBLTBUF_SET(sbp, sbw, spsm, dbp, dbw, dpsm) \
  ((u64)(sbp)         | ((u64)(sbw) << 16) | \
  ((u64)(spsm) << 24) | ((u64)(dbp) << 32) | \
  ((u64)(dbw) << 48)  | ((u64)(dpsm) << 56))

#define PS2SS_GSTRXREG_SET(rrw, rrh) \
  ((u64)(rrw) | ((u64)(rrh) << 32))

#define PS2SS_GSTRXPOS_SET(ssax, ssay, dsax, dsay, dir) \
  ((u64)(ssax)        | ((u64)(ssay) << 16) | \
  ((u64)(dsax) << 32) | ((u64)(dsay) << 48) | \
  ((u64)(dir) << 59))

#define PS2SS_GSTRXDIR_SET(xdr) ((u64)(xdr))

#define PS2SS_GSBITBLTBUF         0x50
#define PS2SS_GSFINISH            0x61
#define PS2SS_GSTRXPOS            0x51
#define PS2SS_GSTRXREG            0x52
#define PS2SS_GSTRXDIR            0x53

#define PS2SS_GSPSMCT32           0
#define PS2SS_GSPSMCT24           1
#define PS2SS_GSPSMCT16           2

#define PS2SS_D1_CHCR             ((volatile unsigned int *)(0x10009000))
#define PS2SS_D1_MADR             ((volatile unsigned int *)(0x10009010))
#define PS2SS_D1_QWC              ((volatile unsigned int *)(0x10009020))
#define PS2SS_D1_TADR             ((volatile unsigned int *)(0x10009030))
#define PS2SS_D1_ASR0             ((volatile unsigned int *)(0x10009040))
#define PS2SS_D1_ASR1             ((volatile unsigned int *)(0x10009050))

#define PS2SS_CSR_FINISH          (1 << 1)
#define PS2SS_GS_CSR              ((volatile u64 *)(0x12001000))
#define PS2SS_GS_BUSDIR           ((volatile u64 *)(0x12001040))

#define PS2SS_VIF1_STAT           ((volatile u32 *)(0x10003c00))
#define PS2SS_VIF1_STAT_FDR       (1<< 23)
#define PS2SS_VIF1_MSKPATH3(mask) ((u32)(mask) | ((u32)0x06 << 24))
#define PS2SS_VIF1_NOP            0
#define PS2SS_VIF1_FLUSHA         (((u32)0x13 << 24))
#define PS2SS_VIF1_DIRECT(count)  ((u32)(count) | ((u32)(0x50) << 24))
#define PS2SS_VIF1_FIFO           ((volatile u128 *)(0x10005000))

static int wait_clear32(volatile u32 *r, u32 mask)
{
  int n = WAIT_LIMIT;
  while ((*r & mask) && --n)
    ;
  return n != 0;
}

static int wait_set64(volatile u64 *r, u64 mask)
{
  int n = WAIT_LIMIT;
  while (!(*r & mask) && --n)
    ;
  return n != 0;
}

int ps2_gs_readback( void *pDest, unsigned int VramAdress, unsigned int x,
                    unsigned int y, unsigned int Width, unsigned int Height,
                    unsigned int Psm )
{
  static union {
	u32 value_u32[4];
	u128 value;
  } enable_path3 ALIGNED(16) = {
    {PS2SS_VIF1_MSKPATH3(0), PS2SS_VIF1_NOP, PS2SS_VIF1_NOP, PS2SS_VIF1_NOP}
  };

  u32  dma_chain[20*2] ALIGNED(16);
  u32* p_dma32 = (u32*)&dma_chain;
  u64 *p_dma64 = (u64*)(p_dma32 + 4);
  u32  uQSize;
  u32  prev_imr;
  u32  prev_chcr;

  // Calc size depending on Psm

  if( Psm == PS2SS_GSPSMCT16 )
    uQSize = ((Width*Height*2)/16);
  else if( Psm == PS2SS_GSPSMCT24 )
    uQSize = ((Width*Height*3)/16);
  else
    uQSize = (Width*Height*4)/16;

  // Setup transfer texture back to memory

  p_dma32[0] = PS2SS_VIF1_NOP;
  p_dma32[1] = PS2SS_VIF1_MSKPATH3(0x8000);
  p_dma32[2] = PS2SS_VIF1_FLUSHA;
  p_dma32[3] = PS2SS_VIF1_DIRECT(6);

  // Setup the blit

  p_dma64[0]  = PS2SS_GIFTAG(5, 1, 0, 0, 0, 1); // GIFTAG(NLOOP, EOP, PRE, PRIM, FLG, NREG)
  p_dma64[1]  = PS2SS_GIF_AD;

  p_dma64[2]  = PS2SS_GSBITBLTBUF_SET(VramAdress, 16, Psm, 0, 0, Psm);
  p_dma64[3]  = PS2SS_GSBITBLTBUF;

  p_dma64[4]  = PS2SS_GSTRXPOS_SET(x, y, 0, 0, 0); // SSAX, SSAY, DSAX, DSAY, DIR
  p_dma64[5]  = PS2SS_GSTRXPOS;

  p_dma64[6]  = PS2SS_GSTRXREG_SET(Width, Height); // RRW, RRh
  p_dma64[7]  = PS2SS_GSTRXREG;

  p_dma64[8]  = 0;
  p_dma64[9]  = PS2SS_GSFINISH;

  p_dma64[10] = PS2SS_GSTRXDIR_SET(1); // XDIR
  p_dma64[11] = PS2SS_GSTRXDIR;

  prev_chcr = *PS2SS_D1_CHCR;
  if (prev_chcr & 0x100) return 0;
  prev_imr = GsPutIMR(GsGetIMR() | 0x0200);

  // set the FINISH event

  *PS2SS_GS_CSR = PS2SS_CSR_FINISH;

  // DMA from memory and start DMA transfer

  FlushCache(0);

  *PS2SS_D1_QWC  = 0x7;
  *PS2SS_D1_MADR = (u32)p_dma32;
  *PS2SS_D1_CHCR = 0x101;

  EE_SYNCL();

  // check if DMA is complete (STR=0)

  if (!wait_clear32(PS2SS_D1_CHCR, 0x0100)) goto fail;
  if (!wait_set64(PS2SS_GS_CSR, PS2SS_CSR_FINISH)) goto fail;

  // Wait for viffifo to become empty

  if (!wait_clear32(PS2SS_VIF1_STAT, 0x1f000000)) goto fail;

  // Reverse busdir and transfer image to host

  *PS2SS_VIF1_STAT = PS2SS_VIF1_STAT_FDR;
  *PS2SS_GS_BUSDIR = (u64)0x00000001;

  FlushCache(0);

  *PS2SS_D1_QWC  = uQSize;
  *PS2SS_D1_MADR = (u32)pDest;
  *PS2SS_D1_CHCR = 0x100;

  EE_SYNCL();

  // check if DMA is complete (STR=0)

  if (!wait_clear32(PS2SS_D1_CHCR, 0x0100)) goto fail;
  *PS2SS_D1_CHCR = prev_chcr;
  EE_SYNCL();
  *PS2SS_VIF1_STAT = 0;
  *PS2SS_GS_BUSDIR = (u64)0;

  // Put back prew imr and set finish event

  GsPutIMR( prev_imr );
  *PS2SS_GS_CSR = PS2SS_CSR_FINISH;

  // Enable path3 again


  /* VIF FIFO requires one quadword store. GCC splits a volatile u128
   * assignment into two 64-bit stores with this toolchain. */
  __asm__ volatile ("lq $8, 0(%0)\n\tsq $8, 0(%1)\n\tsync.l"
                    :: "r"(&enable_path3), "r"(PS2SS_VIF1_FIFO) : "$8", "memory");

  InvalidDCache(pDest, (char *)pDest + uQSize * 16);
  return 1;

fail:
  /* timed out: stop VIF1, give the bus back to the EE, restore state, skip this dump */
  *PS2SS_D1_CHCR = 0;
  EE_SYNCL();
  *PS2SS_VIF1_STAT = 0;
  *PS2SS_GS_BUSDIR = (u64)0;
  GsPutIMR( prev_imr );
  *PS2SS_GS_CSR = PS2SS_CSR_FINISH;
  /* VIF FIFO requires one quadword store. GCC splits a volatile u128
   * assignment into two 64-bit stores with this toolchain. */
  __asm__ volatile ("lq $8, 0(%0)\n\tsq $8, 0(%1)\n\tsync.l"
                    :: "r"(&enable_path3), "r"(PS2SS_VIF1_FIFO) : "$8", "memory");
  return 0;
}
