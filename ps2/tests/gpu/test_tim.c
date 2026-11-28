/* TIM block lengths are bytes. Coordinates, sizes and pixels are packed into 32-bit words. */
#include <assert.h>
#include <LIBGPU.H>

int main(void)
{
    static u_long tim[] = {
        0x10, 0x08,
        44, 490u << 16, (1u << 16) | 16, 0, 0, 0, 0, 0, 0, 0, 0,
        20, (256u << 16) | 896, (2u << 16) | 2, 0x11111111, 0x11111111,
        0
    };
    TIM_IMAGE image;
    OpenTIM(tim);
    assert(ReadTIM(&image) == &image);
    assert(image.crect->x == 0 && image.crect->y == 490 && image.crect->w == 16);
    assert(image.caddr == tim + 5);
    assert(image.prect->x == 896 && image.prect->y == 256);
    assert(image.prect->w == 2 && image.prect->h == 2);
    assert(image.paddr == tim + 16);
    assert(ReadTIM(&image) == 0);
    return 0;
}
