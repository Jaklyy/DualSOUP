#include <stdlib.h>
#include "core/console.h"
#include "3d.h"




u16 VRAM_3DTexel(Console* sys, u32 addr)
{
    addr &= (KiB(512)-1);
    u16 ret = 0;
    if ((sys->VRAMCR[0].Raw & 0x87) == 0x83)
    {
        if ((sys->VRAMCR[0].Offset * KiB(128)) == (addr & 0x60000))
            ret = sys->VRAM_A.b16[(addr & (VRAM_A_Size-1))/sizeof(u16)];
    }
    if ((sys->VRAMCR[1].Raw & 0x87) == 0x83)
    {
        if ((sys->VRAMCR[1].Offset * KiB(128)) == (addr & 0x60000))
            ret |= sys->VRAM_B.b16[(addr & (VRAM_B_Size-1))/sizeof(u16)];
    }
    if ((sys->VRAMCR[2].Raw & 0x87) == 0x83)
    {
        if ((sys->VRAMCR[2].Offset * KiB(128)) == (addr & 0x60000))
            ret |= sys->VRAM_C.b16[(addr & (VRAM_C_Size-1))/sizeof(u16)];
    }
    if ((sys->VRAMCR[3].Raw & 0x87) == 0x83)
    {
        if ((sys->VRAMCR[3].Offset * KiB(128)) == (addr & 0x60000))
            ret |= sys->VRAM_D.b16[(addr & (VRAM_D_Size-1))/sizeof(u16)];
    }
    return ret;
}

u16 VRAM_3DPal(Console* sys, u32 addr)
{
    //addr &= (KiB(512)-1); does this have any wrapping?
    u16 ret = 0;
    bool any [[maybe_unused]] = false;
    if ((sys->VRAMCR[4].Raw & 0x87) == 0x83)
    {
        if (!(addr & ~(KiB(64)-1)))
        {
            ret = sys->VRAM_E.b16[(addr & (VRAM_E_Size-1))/sizeof(u16)];
            any = true;
        }
    }
    if ((sys->VRAMCR[5].Raw & 0x87) == 0x83)
    {
        u32 base = ((sys->VRAMCR[5].Offset & 1) * KiB(16)) + ((sys->VRAMCR[5].Offset >> 1) * KiB(64));
        u32 index = (addr & ~(KiB(16)-1));

        if (base == index)
        {
            ret |= sys->VRAM_F.b16[(addr & (VRAM_F_Size-1))/sizeof(u16)];
            any = true;
        }
    }
    if ((sys->VRAMCR[6].Raw & 0x87) == 0x83)
    {
        u32 base = ((sys->VRAMCR[6].Offset & 1) * KiB(16)) + ((sys->VRAMCR[6].Offset >> 1) * KiB(64));
        u32 index = (addr & ~(KiB(16)-1));

        if (base == index)
        {
            ret |= sys->VRAM_G.b16[(addr & (VRAM_G_Size-1))/sizeof(u16)];
            any = true;
        }
    }
    return ret;
}

s32 SWRen_CalcSlope(u16 x0, u16 x1, u8 y0, u8 y1, u8 y, s16* xstart, s16* xend, s16* aacov, s16* aainc, const bool right)
{
    s16 xlen = x1 - x0;
    u8 ylen = (y1 - y0) & 0xFF; // this can overflow under very specific circumstances.

    s32 slope;
    if (ylen == 0)
    {
         // note: this looks correct, but probably isn't actually correct.
         // This might actually be special cased in the hardware?
         // i'd need to retest this, but i think buggy oob polygons were evidence?
        slope = (1<<18) * xlen;
    }
    else if (ylen == xlen) // note: diagonal slopes need special handling
    {
        slope = (1<<18);
    }
    else if (ylen == -xlen)
    {
        slope = -(1<<18);
    }
    else
    {
        slope = ((1<<18) / ylen) * xlen;
    }

    bool xmajor = (abs(slope) > (1<<18));

    u8 ydiff = (y - y0) & 0xFF; // this can also overflow.

    // multiply slope by distance down the slope.
    s32 xoffs = ydiff * slope;

    // certain slopes need to be adjustments:

    // xmajor slopes round to the right by half a pixel
    if (xmajor) xoffs += (1<<18)/2;
    // negative xmajor slopes are shifted left one pixel
    if (slope < -(1<<18)) xoffs -= (1<<18);
    // save this for aa
    s32 xoffsaa = (xoffs << 3) >> 3;
    // right slopes need to be shifted left one pixel
    if (right) xoffs -= (1<<18);

    // truncate upper bits (s29)
    xoffs = (xoffs << 3) >> 3;

    // we need to round towards zero
    #define round(x) ((slope < 0) ? ((1<<x)-1) : 0)

    // calculate span bounds:
    // note: the start and end coords of the span having different rounding during calc can result in single pixel gaps in the slope.

    // start coordinate is offset by the whole number component of the offset
    *xstart = x0 + ((xoffs + round(18)) >> 18);
    if (xmajor)
        *xend = x0 + (((((xoffs + round(9)) >> 9) + ((slope + round(9)) >> 9)) + round(9)) >> 9);
    else // ymajor slopes are always 1 wide
        *xend = *xstart + ((slope < 0) ? -1 : 1);

    // negative slopes need to have their start and end swapped.
    if (slope < 0) DS_SWAP(*xstart, *xend);

    /*
    ymajor notes:
    step = width * (1<<10) / height;
    adj1 = step - (dx >> 8);
    adj2 = adj1 & (~step & 1);

    disp = (y - y0) * dx;
    fxs = neg ? x0frac - disp : x0frac + disp;
    fxs = (neg ? ((1<<18) - fsx - 1) : fsx) % (1<<18);
    basecov = (fxs >> 8) & ~1;
    bias = step / 2;

    if (basecov + step - adj1 >= (1<<10))
    {
        clamp max min?
    }
    out = base + bias - adj2;

    inv = side == (neg || xmajor);
    */

    // calculate aa coverage
    // algorithm reference: https://github.com/StrikerX3/nds-aa/blob/main/aalinetest-parser/slope.h
    // note: i did not follow the reference algorithm anywhere close to perfectly
    // so this implementation is probably very wrong
    *aainc = 0;
    if ((ylen == 0) || (xlen == 0))
    {
        // full cov
        *aacov = (1<<10)-1;
    }
    else
    {
        if (ylen == abs(xlen)) // diagonals need special handling (though maybe shouldn't?)
        {
            // 50% cov
            *aacov = ((1<<10)-1)/2;

            // certain slopes have inverted coverage
            if (right == (slope<0))
            {
                *aacov = ~*aacov;
            }
        }
        else if (xmajor)
        {
            *aainc = (ylen<<10) / (xlen);

            s32 start = (xoffsaa + round(18)) >> 18;

            *aacov = (((ylen<<10) * ((start*2)+1)) / ((xlen)*2)) % (1<<10);

            // invert right slopes
            if (right)
            {
                *aainc = -*aainc;
                *aacov = -*aacov;
            }

            // negative slopes have their start and end swapped.
            if (slope < 0)
            {
                *aainc = -*aainc;
                *aacov += (*xend - *xstart) * *aainc;
                *aacov = -*aacov;
            }
        }
        else // ymajor
        {
            xoffsaa = (abs(xoffsaa) >> 9) << 1;
            xoffsaa %= (1<<10);
            u32 step = abs(slope)>>8;
            if ((xoffsaa+step) >= (1<<10)) *aacov = (1<<10)-1;
            else *aacov = xoffsaa + (step/2);

            // certain slopes have inverted coverage
            if (right == (slope<0))
            {
                *aacov = ~*aacov;
            }
        }
    }

    return slope;
}

s32 SWRen_FindSlope(Polygon* poly, u8 y, s16* xstart, s16* xend, u8* vcur, u8* vnex, s16* aacov, s16* aainc, const bool right)
{
    *vcur = (*vnex = poly->VTop);
    do
    {
        *vcur = *vnex;
        if (poly->Frontfacing ^ right)
        {
            *vnex = (*vcur + 1) % poly->NumVert;
        }
        else
        {
            *vnex = *vcur - 1;
            if (*vnex >= poly->NumVert) *vnex = poly->NumVert-1;
        }
    }
    while ((y >= poly->SlopeY[*vnex]) && (*vcur != poly->VBot));

    return SWRen_CalcSlope(poly->Vertices[*vcur]->X, poly->Vertices[*vnex]->X, poly->Vertices[*vcur]->Y, poly->Vertices[*vnex]->Y, y, xstart, xend, aacov, aainc, right);
}

s32 SWRen_PerspectiveInterp(s16 x, const s16 xdiff, const u32 w0, const u32 w1, s32 a0, s32 a1, const bool yaxis)
{
    u32 inc; // note: this should probably be reused.
    u32 w0n, w0d, w1d;
    u8 shift;
    if (yaxis)
    {
        shift = 9;
        w0n = w0 >> 1;
        w0d = (w0 + (~w1 & 1)) >> 1;
        w1d = w1 >> 1;
    }
    else
    {
        shift = 8;
        w0n = w0;
        w0d = w0;
        w1d = w1;
    }
    u32 num = (x * w0n) << shift;
    u32 den = ((x * w0d) + ((xdiff-x) * w1d));

    if (den == 0) inc = 0;
    else inc = num / den;

    if (a0 < a1)
        return a0 + (((a1-a0) * inc) >> shift);
    else
        return a1 + (((a0-a1) * ((1<<shift)-inc)) >> shift);
}

bool SWRen_CheckPerspectiveLerp(const s32 w0, const s32 w1, const bool yaxis)
{
    u8 mask = yaxis ? 0x7E : 0x7F; // yaxis lerp discards lsb so we dont check it
    return !((w0 == w1) && !(w0 & mask) && !(w1 & mask));
}

s32 SWRen_Interpolate(s16 x, const s16 x0, const s16 x1, const u32 w0, const u32 w1, const s32 a0, const s32 a1, const bool yaxis, const bool persp, const bool borkedlerp)
{
    x -= x0;
    s16 xdiff = x1-x0;
    if ((x == 0) || (xdiff == 0) || a0 == a1) return a0;
    if (x0 <= 0 && x1 > 511) return a1; // yes these values *can* occur. there is probably a better explanation for why this happens, but until we get a better answer we shall hardcode it in. (maybe it breaks the divider logic?)

    if (persp)
    {
        // perspective correct interp using W values
        return SWRen_PerspectiveInterp(x, xdiff, w0, w1, a0, a1, yaxis);
    }
    else
    {
        if (borkedlerp)
        {
            // z interp along X is buggy.
            // it loses a lot of precision based on how wide the polygon is...
            // it seems like the hardware uses an error accumulator, and when interpolating along X it doesn't actually end up accumulating the error properly?
            return a0 + ((a1-a0) / xdiff * x);
        }
        else
        {
            // this is very close to correct.
            // upsettingly close to correct.
            // its not *quite* this simple, but im not sure what exactly its doing.
#if 1
            if (a0 < a1)
                return a0 + ((s64)(a1-a0) * x / xdiff);
            else
                return a1 + ((s64)(a0-a1) * (xdiff-x) / xdiff);
#elif 0
            if (a0 < a1)
            {
                constexpr u8 shiftbase = 17;
                u8 shift = yaxis ? 1 : 0;
                u32 bias = (xdiff << (shift + shiftbase));
                printf("%i: %lX %X\n", x, (((s64)((1<<(shiftbase+13)) / xdiff) * (a1 - a0)) * x) & ((1<<(shiftbase+13))-1), bias);
                return a0 + (((((s64)((1<<(shiftbase+13)) / xdiff) * (a1 - a0)) * x) + bias) >> (shiftbase+13));
            }
            else
            {
                return a1 + ((((s64)((1<<30) / xdiff) * (a0 - a1)) * (xdiff-x)) >> 30);
            }
#elif 1
            if (a0 < a1)
            {
                s32 diff = (a1-a0) / xdiff;
                s32 error = ((a1-a0) % xdiff);

                printf("%i: %08X %08X %08X\n", x, a0 + (diff * x) + ((error * x) / xdiff), (error*x) % xdiff, xdiff);

                u8 shift = yaxis ? 4 : 5;
                u8 bias = (xdiff >> shift) - (x % (xdiff >> shift));
                return a0 + ((diff * x) + (((error * x) + bias) / xdiff));
                //return a0 + ((diff * x) + (((error * x) + (((error * x) / xdiff)>>shift) + 1) / xdiff));
            }
            else
            {
                s32 diff = (a0-a1) / xdiff;
                s32 error = (a0-a1) % xdiff;
                return a1 + ((diff * (xdiff-x)) + ((error * (xdiff-x)/* - (xdiff>>((yaxis) ? 4 : 5))*/) / xdiff));
            }
#elif 0
            if (a0 < a1)
            {
                u8 shift = (yaxis) ? 4 : 5;
                s32 whole = a1;
                s32 frac = 0;
                s32 wholeinc = ((a1-a0) << shift) / xdiff;
                /*s32 fracinc = (a1-a0) % xdiff;
                for (int i = x0; i < x; i++)
                {
                    whole += wholeinc;
                    frac += fracinc;
                    if (frac >= xdiff)
                    {
                        frac -= xdiff;
                        whole += 1;
                    }
                }*/
                return whole + (((wholeinc * x) + xdiff) >> shift);
            }
            else
            {
                s32 diff = (a0-a1) / xdiff;
                s32 error = (a0-a1) % xdiff;
                return a1 + ((diff * (xdiff-x)) + ((error * (xdiff-x)/* - (xdiff>>((yaxis) ? 4 : 5))*/) / xdiff));
            }
#elif 1
            if (a0 < a1)
            {
                s32 diff = (a1-a0) / xdiff;
                s32 error = ((a1-a0) % xdiff);
                s32 out = 0;
                s32 errorcnt = 0;
                for (int i = 0; i < x; i++)
                {
                    out += diff;
                    errorcnt += error;
                    while (errorcnt >= xdiff)
                    {
                        errorcnt -= xdiff;
                        out++;
                    }
                }
                return a0 + out;
            }
            else
            {
                s32 diff = (a0-a1) / xdiff;
                s32 error = (a0-a1) % xdiff;
                return a1 + ((diff * (xdiff-x)) + ((error * (xdiff-x)) / xdiff));
            }
#endif
        }
    }
}

Colors SWRen_RGB555to666(Colors color)
{
    // the cast makes it faster i swear.
    color.RGB = (color.RGB << 1) - ((s32x4)color.RGB > 0);
    return color;
}

Colors SWRen_DecodeTextures(Console* sys, Polygon* poly, s16 s, s16 t, u8* texalpha)
{
    // discard fractional component
    s >>= 4;
    t >>= 4;

    u32 texbase = poly->TexAttr.Offset * 8;
    u32 paladdr = poly->TexPal;
    u16 slen = 8<<poly->TexAttr.SizeS;
    u16 tlen = 8<<poly->TexAttr.SizeT;

    s16* coord[2] = {&s, &t};
    u16 lens[2] = {slen, tlen};
    bool repeat[2] = {poly->TexAttr.RepeatS, poly->TexAttr.RepeatT};
    bool flip[2] = {poly->TexAttr.FlipS, poly->TexAttr.FlipT};
    // texcoord wrapping
    for (int i = 0; i < 2; i++)
    {
        if (repeat[i])
        {
            if (flip[i] && (*coord[i] & lens[i])) // handle flipping
            {
                *coord[i] = (lens[i]-1) - (*coord[i] & (lens[i]-1));
            }
            else *coord[i] &= lens[i]-1;
        }
        else // clamp coords
        {
            DS_CLAMP(*coord[i], <, 0);
            DS_CLAMP(*coord[i], >, lens[i]-1);
        }
    }
    u32 texoffs = (t*slen) + s;

    // decode texture based on type
    switch (poly->TexAttr.Format)
    {
    case 1: // A3I5
    {
        u8 texel = (VRAM_3DTexel(sys, texbase + texoffs) >> ((texoffs & 1) * 8)) & 0xFF;

        // isolate out alpha component
        *texalpha = (texel >> 5) & 0x7;
        // expand to 5 bit
        *texalpha = (*texalpha << 2) | (*texalpha >> 1);

        // isolate out texel data
        texel &= 0x1F;

        paladdr = (paladdr * 16) + (texel*2);
        u16 color = VRAM_3DPal(sys, paladdr);
        return SWRen_RGB555to666((Colors){.R = color & 0x1F, .G = (color >> 5) & 0x1F, .B = (color >> 10) & 0x1F});
    }
    case 2: // 2I
    {
        u8 texel = (VRAM_3DTexel(sys, texbase + (texoffs/4)) >> ((texoffs & 0x7) * 2)) & 0x3;

        if ((texel == 0) && poly->TexAttr.Color0Trans)
        {
            *texalpha = 0;
            return (Colors){.R=0x3F, .G=0, .B=0x3F};
        }
        *texalpha = 31;

        paladdr = (paladdr * 8) + (texel*2);
        u16 color = VRAM_3DPal(sys, paladdr);
        return SWRen_RGB555to666((Colors){.R = color & 0x1F, .G = (color >> 5) & 0x1F, .B = (color >> 10) & 0x1F});
    }
    case 3: // 4I
    {
        u8 texel = (VRAM_3DTexel(sys, texbase + (texoffs/2)) >> ((texoffs & 0x3) * 4)) & 0xF;

        if ((texel == 0) && poly->TexAttr.Color0Trans)
        {
            *texalpha = 0;
            return (Colors){.R=0x3F, .G=0, .B=0x3F};
        }
        *texalpha = 31;

        paladdr = (paladdr * 16) + (texel*2);
        u16 color = VRAM_3DPal(sys, paladdr);
        return SWRen_RGB555to666((Colors){.R = color & 0x1F, .G = (color >> 5) & 0x1F, .B = (color >> 10) & 0x1F});
    }
    case 4: // 8I
    {
        u8 texel = (VRAM_3DTexel(sys, texbase + texoffs) >> ((texoffs & 1) * 8)) & 0xFF;

        if ((texel == 0) && poly->TexAttr.Color0Trans)
        {
            *texalpha = 0;
            return (Colors){.R=0x3F, .G=0, .B=0x3F};
        }
        *texalpha = 31;

        paladdr = (paladdr * 16) + (texel*2);
        u16 color = VRAM_3DPal(sys, paladdr);
        return SWRen_RGB555to666((Colors){.R = color & 0x1F, .G = (color >> 5) & 0x1F, .B = (color >> 10) & 0x1F});
    }
    case 5: // 4x4 Compressed
    {
        //u32 addr = texbase + (texoffs/4);
        u32 addr = texbase + ((t & 0x3FC) * (slen / 4)) + (s & 0x3FC) + (t & 3);
        u8 texel;
        // slot 1 cannot be accessed for texel data here.
        if ((addr & 0x60000) == 0x20000) texel = 0;
        else texel = (VRAM_3DTexel(sys, addr) >> (((s & 0x3) + ((t & 0x1) << 2)) * 2)) & 0x3;

        // access slot one for palette index data
        u16 paldat = VRAM_3DTexel(sys, 0x20000 + ((addr & 0x1FFFF)/2) + ((addr >= 0x40000) ? 0x10000 : 0));
        paladdr = (paladdr * 16) + ((paldat & 0x3FFF) * 4);
        u8 mode = paldat >> 14;

        bool buggy;
        enum : u8
        {
            ColorNormal,
            ColorEven,
            Color0Bias,
            Color1Bias,
            ColorTrans,
        };

        switch (mode)
        {
            case 0:
            {
                mode = ((texel == 3) ? ColorTrans : ColorNormal);
                buggy = false;
                break;
            }

            case 1:
            {
                switch(texel)
                {
                    case 2: mode = ColorEven; break;
                    case 3: mode = ColorTrans; break;
                    default: mode = ColorNormal; break;
                }
                buggy = true; // should be disabled for dsi w/ rast rev bit set.
                break;
            }

            case 2:
            {
                mode = ColorNormal;
                buggy = false;
                break;
            }

            case 3:
            {
                switch(texel)
                {
                    case 2: mode = Color0Bias; break;
                    case 3: mode = Color1Bias; break;
                    default: mode = ColorNormal; break;
                }
                buggy = true; // should be disabled for dsi w/ rast rev bit set.
                break;
            }

            default: unreachable();
        }

        switch(mode)
        {
            case ColorNormal:
            {
                u16 color = VRAM_3DPal(sys, paladdr + (texel*2));
                *texalpha = 31;
                Colors colorfin = (Colors){.R = color & 0x1F, .G = (color >> 5) & 0x1F, .B = (color >> 10) & 0x1F};
                if (buggy)
                {
                    colorfin.RGB <<= 1;
                }
                else
                {
                    colorfin = SWRen_RGB555to666(colorfin); 
                }
                return colorfin;
            }

            case ColorTrans:
            {
                *texalpha = 0;
                return (Colors){.R=0x3F, .G=0, .B=0x3F};
            }

            case ColorEven:
            {
                u16 color0 = VRAM_3DPal(sys, paladdr);
                u16 color1 = VRAM_3DPal(sys, paladdr+2);
                *texalpha = 31;
                Colors colorfin0 = (Colors){.R = color0 & 0x1F, .G = (color0 >> 5) & 0x1F, .B = (color0 >> 10) & 0x1F};
                Colors colorfin1 = (Colors){.R = color1 & 0x1F, .G = (color1 >> 5) & 0x1F, .B = (color1 >> 10) & 0x1F};
                colorfin0.RGB += colorfin1.RGB;
                return colorfin0;
            }

            case Color0Bias:
            {
                u16 color0 = VRAM_3DPal(sys, paladdr);
                u16 color1 = VRAM_3DPal(sys, paladdr+2);
                *texalpha = 31;
                Colors colorfin0 = (Colors){.R = color0 & 0x1F, .G = (color0 >> 5) & 0x1F, .B = (color0 >> 10) & 0x1F};
                Colors colorfin1 = (Colors){.R = color1 & 0x1F, .G = (color1 >> 5) & 0x1F, .B = (color1 >> 10) & 0x1F};
                colorfin0.RGB = ((colorfin0.RGB * 5) + (colorfin1.RGB * 3)) / 4;
                return colorfin0;
            }

            case Color1Bias:
            {
                u16 color0 = VRAM_3DPal(sys, paladdr);
                u16 color1 = VRAM_3DPal(sys, paladdr+2);
                *texalpha = 31;
                Colors colorfin0 = (Colors){.R = color0 & 0x1F, .G = (color0 >> 5) & 0x1F, .B = (color0 >> 10) & 0x1F};
                Colors colorfin1 = (Colors){.R = color1 & 0x1F, .G = (color1 >> 5) & 0x1F, .B = (color1 >> 10) & 0x1F};
                colorfin0.RGB = ((colorfin0.RGB * 3) + (colorfin1.RGB * 5)) / 4;
                return colorfin0;
            }

            default: unreachable();
        }
    }
    case 6: // A5I3
    {
        u8 texel = (VRAM_3DTexel(sys, texbase + texoffs) >> ((texoffs & 1) * 8)) & 0xFF;

        // isolate out alpha component
        *texalpha = (texel >> 3) & 0x1F;

        // isolate out texel data
        texel &= 0x7;

        paladdr = (paladdr * 16) + (texel*2);
        u16 color = VRAM_3DPal(sys, paladdr);
        return SWRen_RGB555to666((Colors){.R = color & 0x1F, .G = (color >> 5) & 0x1F, .B = (color >> 10) & 0x1F});
    }
    case 7: // direct color
    {
        u16 color = VRAM_3DTexel(sys, texbase + (texoffs*2));
        *texalpha = ((color & 0x8000) ? 31 : 0);
        return SWRen_RGB555to666((Colors){.R = color & 0x1F, .G = (color >> 5) & 0x1F, .B = (color >> 10) & 0x1F});
    }
    default: unreachable();
    }
}

Colors SWRen_BlendColors(Console* sys, Polygon* poly, Colors vcolor, s16 s, s16 t, u8* outalpha)
{
    GX3D* gx = &sys->GX3D;
    vcolor.RGB >>= 3;
    Colors outcol;
    u16 toonraw;

    if (poly->Attrs.Mode == 2)
    {
        // red component is used to look up toon color
        toonraw = gx->LatToonTable[vcolor.R>>1];

        // toon mode does blending with the toon color instead of vtx color
        if (!gx->LatRasterCR.ShadingMode)
        {
            vcolor = SWRen_RGB555to666((Colors){.R=(toonraw & 0x1F), .G=((toonraw>>5)&0x1F), .B=((toonraw>>10)&0x1F)});
        }
    }

    if (gx->LatRasterCR.Texture && poly->TexAttr.Format != 0)
    {
        u8 talpha;
        Colors tcolor = SWRen_DecodeTextures(sys, poly, s, t, &talpha);

        if (poly->Attrs.Mode & 1) // decal and shadow
        {
            // 0 and 31 talpha are special cased.
            if      (talpha == 0 ) outcol = vcolor;
            else if (talpha == 31) outcol = tcolor;
            else
            {
                // hardware interpolates the colors for decal mode by using a somewhat questionable algorithm that results in slightly darker colors
                outcol.RGB = ((tcolor.RGB * talpha) + (vcolor.RGB * (31-talpha))) / 32;
            }
            *outalpha = poly->Attrs.Alpha;
        }
        else // modulation / toon / highlight
        {
            outcol.RGB = (((tcolor.RGB+1) * (vcolor.RGB+1)) - 1) / 64;
            *outalpha = ((talpha+1) * (poly->Attrs.Alpha+1) - 1) / 32;
        }
    }
    else
    {
        outcol = vcolor;
        *outalpha = poly->Attrs.Alpha;
    }

    // highlight shading adds the toon colors after blending
    if ((poly->Attrs.Mode == 2) && gx->LatRasterCR.ShadingMode)
    {
        // note: highlight shading converts toon colors differently than most of the rendering hardware, not adding 1
        outcol.RGB += (u32x4){(toonraw & 0x1F), ((toonraw>>5)&0x1F), ((toonraw>>10)&0x1F)};

        // clamp to max 63 (check 4 element to encourage simd optimization)
        for (int i = 0; i < 4; i++)
            if (outcol.Arr[i] > 63) outcol.Arr[i] = 63;
    }

    // wireframes ignore all alpha
    if (poly->Attrs.Alpha == 0) *outalpha = 31;

    return outcol;
}

void SWRen_AlphaBlend(GX3D* gx, const Polygon* poly, const u16 x, const u8 y, const s32 z, Colors fincolor, u8 finalpha, AttrBuf attr, const bool bot, const bool fill)
{
    const bool shadow = (poly->Attrs.PolyID != 0) && (poly->Attrs.Mode == 3);

    AttrBuf abuf = gx->ABuf[bot][y][x];

    if ((shadow && (attr.OpaquePolygonID == abuf.OpaquePolygonID))
     || (attr.TransCheck == abuf.TransCheck))
        return;

    u32 c = gx->CBuf[bot][y][x];
    Colors oldc = {.R = (c & 0x3F), .G = ((c >> 6) & 0x3F), .B = ((c >> 12) & 0x3F)};
    u8 olda = (c >> 18) & 0x1F;

    if (gx->LatRasterCR.AlphaBlend)
    {
        // checkme: it would be really funny if this inexplicably triggered fill rules
        // checkme: it would be even funnier if this is actually checking if the pixel is "clear" in some way
        if (olda != 0)
            fincolor.RGB = ((fincolor.RGB * (finalpha+1)) + (oldc.RGB * (32-(finalpha+1)))) / 32;
    }
    else if (!fill) // fill applies if alpha blending is disabled
        return;

    // checkme: it just takes the highest alpha of the two?
    DS_CLAMP(finalpha, <, olda)

    gx->CBuf[bot][y][x] = fincolor.R | (fincolor.G << 6) | (fincolor.B << 12) | finalpha << 18;
    gx->ABuf[bot][y][x].TransCheck = attr.TransCheck; // checkme?
    gx->ABuf[bot][y][x].Fog &= attr.Fog; // checkme?
    if (poly->Attrs.TransDepthUpdate)
        gx->ZBuf[bot][y][x] = z;
}

bool SWRen_DepthTest(const GX3D* gx, const bool equaldt, const u16 x, const u8 y, s32 z, const AttrBuf attr, const bool bot)
{
    AttrBuf abuf = gx->ABuf[bot][y][x];
    s32 zbuf = gx->ZBuf[bot][y][x];

    if (equaldt)
    {
        // checkme: this is probably slightly wrong.
        u32 diff = abs((s32)(zbuf - z));
        return (diff <= 256);
    }
    else
    {
        // in certain cases the depth test is actually less than or equals
        if (((!attr.Backfacing && abuf.Backfacing) // frontfacing > backfacing
                && !(attr.BotXMajor && abuf.TopXMajor) // unless the edge flag in the buffer has priority
                && !(attr.RightYMajor && abuf.LeftYMajor))
            || (attr.TopXMajor && abuf.BotXMajor) // top xmajor > bot. xmajor
            || (attr.LeftYMajor && abuf.RightYMajor)) // left y major > right y major
            return (z <= zbuf);
        else
            return (z < zbuf);
    }
}

void SWRen_RasterizePixel(Console* sys, Polygon* poly, u16 x, u8 y, s32 z, Colors color, s16 s, s16 t, AttrBuf attr, const bool fill)
{
    GX3D* gx = &sys->GX3D;
    const bool stencil = (poly->Attrs.PolyID == 0) && (poly->Attrs.Mode == 3);
    const bool shadow = (poly->Attrs.PolyID != 0) && (poly->Attrs.Mode == 3);

    u8 finalpha;
    Colors fincolor = SWRen_BlendColors(sys, poly, color, s, t, &finalpha);

    if (finalpha <= gx->LatAlphaThreshold) return;

    if (finalpha < 31 || stencil || shadow)
    {
        attr.EdgeFlags = 0; // checkme?
    }

    bool bot = false;
    if (!SWRen_DepthTest(gx, poly->Attrs.EqualDepthTest, x, y, z, attr, false))
    {
        if (stencil) gx->SBuf[false][y%2][x] = true;
        bot = true;
        if (!SWRen_DepthTest(gx, poly->Attrs.EqualDepthTest, x, y, z, attr, true))
        {
            if (stencil) gx->SBuf[true][y%2][x] = true;
            return;
        }
    }
    if (stencil) return;

    if (shadow && !gx->SBuf[bot][y%2][x]) return;

    if ((finalpha == 31) && !shadow) // opaque
    {
        if (!fill) return;

        // move top pixel to bottom layer.
        gx->CBuf[true][y][x] = gx->CBuf[false][y][x];
        gx->ABuf[true][y][x] = gx->ABuf[false][y][x];
        gx->ZBuf[true][y][x] = gx->ZBuf[false][y][x];

        gx->CBuf[bot][y][x] = fincolor.R | (fincolor.G << 6) | (fincolor.B << 12) | finalpha << 18;
        gx->ABuf[bot][y][x] = attr;
        gx->ZBuf[bot][y][x] = z;
    }
    else // translucent & shadow(?)
    {
        if (finalpha != 31) attr.Trans = true; // checkme: opaque shadows
        if (!bot) SWRen_AlphaBlend(gx, poly, x, y, z, fincolor, finalpha, attr, false, fill);
        SWRen_AlphaBlend(gx, poly, x, y, z, fincolor, finalpha, attr, true, fill);
    }
}

void SWRen_RasterizePoly(Console* sys, Polygon* poly, const u8 y)
{
    GX3D* gx = &sys->GX3D;
    if ((y == poly->Bot) && (y != poly->Top)) return; // checkme: timings?

    const bool stencil = (poly->Attrs.PolyID == 0) && (poly->Attrs.Mode == 3);
    const bool shadow = (poly->Attrs.PolyID != 0) && (poly->Attrs.Mode == 3);

    if (stencil && gx->StencilClear[y%2])
    {
        gx->StencilClear[y%2] = false;
        memset(gx->SBuf[0][y%2], 0, 256);
        memset(gx->SBuf[1][y%2], 0, 256);
    }
    else if (shadow)
    {
        gx->StencilClear[y%2] = true;
    }

    s16 ls, le, rs, re;
    s32 lslope, rslope;
    u8 lc, ln, rc, rn;
    s16 lcov, lcovinc, rcov, rcovinc;
    lslope = SWRen_FindSlope(poly, y, &ls, &le, &lc, &ln, &lcov, &lcovinc, false);
    rslope = SWRen_FindSlope(poly, y, &rs, &re, &rc, &rn, &rcov, &rcovinc, true);

    if ((rslope == 0) && ((lslope != 0) || (ls != re)))
    {
        re--;
        rs--;
    }

    AttrBuf attr = (AttrBuf){.Backfacing = !poly->Frontfacing, .OpaquePolygonID = poly->Attrs.PolyID, .TransPolygonID = poly->Attrs.PolyID, .Fog = poly->Attrs.FogEnable};

    if (ls > re)
    {
        DS_SWAP(ls, re)
        DS_SWAP(lslope, rslope) // checkme?
        attr.Backfacing = !attr.Backfacing;

        // checkme
        lcov = ~lcov;
        lcovinc = ~lcovinc;
        rcov = ~rcov;
        rcovinc = ~rcovinc;
        DS_SWAP(lcov, rcov)
        DS_SWAP(lcovinc, rcovinc)

        rs = re - 1;
        le = ls + 1;
        DS_SWAP(lc, rc)
        DS_SWAP(ln, rn)
    }

    u8 yc = poly->Vertices[lc]->Y;
    u8 yn = poly->Vertices[ln]->Y;
    u32 wc = poly->W[lc];
    u32 wn = poly->W[ln];
    s32 zc = poly->Vertices[lc]->Z;
    s32 zn = poly->Vertices[ln]->Z;
    u8 interpy = y + (lslope <= -(1<<18)); // todo: can this overflow?
    bool persp = SWRen_CheckPerspectiveLerp(wc, wn, true);
    u32 wl = SWRen_Interpolate(interpy, yc, yn, wc, wn, wc, wn, true, persp, false);
    s32 zl = SWRen_Interpolate(interpy, yc, yn, wc, wn, zc, zn, true, gx->LatWBuffer, false);
    Colors cl;
    cl.R = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[lc]->Color.R, poly->Vertices[ln]->Color.R, true, persp, false);
    cl.G = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[lc]->Color.G, poly->Vertices[ln]->Color.G, true, persp, false);
    cl.B = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[lc]->Color.B, poly->Vertices[ln]->Color.B, true, persp, false);
    s32 sl = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[lc]->S, poly->Vertices[ln]->S, true, persp, false);
    s32 tl = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[lc]->T, poly->Vertices[ln]->T, true, persp, false);

    yc = poly->Vertices[rc]->Y;
    yn = poly->Vertices[rn]->Y;
    wc = poly->W[rc];
    wn = poly->W[rn];
    zc = poly->Vertices[rc]->Z;
    zn = poly->Vertices[rn]->Z;
    interpy = y + (rslope >= (1<<18));
    persp = SWRen_CheckPerspectiveLerp(wc, wn, true);
    u32 wr = SWRen_Interpolate(interpy, yc, yn, wc, wn, wc, wn, true, persp, false);
    s32 zr = SWRen_Interpolate(interpy, yc, yn, wc, wn, zc, zn, true, gx->LatWBuffer, false);
    Colors cr;
    cr.R = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[rc]->Color.R, poly->Vertices[rn]->Color.R, true, persp, false);
    cr.G = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[rc]->Color.G, poly->Vertices[rn]->Color.G, true, persp, false);
    cr.B = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[rc]->Color.B, poly->Vertices[rn]->Color.B, true, persp, false);
    s16 sr = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[rc]->S, poly->Vertices[rn]->S, true, persp, false);
    s16 tr = SWRen_Interpolate(interpy, yc, yn, wc, wn, poly->Vertices[rc]->T, poly->Vertices[rn]->T, true, persp, false);

    rs+=1;
    re+=1;

    if (ls < 0) ls = 0;
    if (le <= ls) le = ls+1;
    //if (rs >= re) rs = re-1;

    persp = SWRen_CheckPerspectiveLerp(wl, wr, false);

    s16 x = ls;
    s32 z;
    Colors color;
    s16 s, t;
    bool lfill = true;
    bool rfill = true;
    bool cfill = true;

    attr.EdgeFlags = 0;
    if      (lslope >  (1<<18)) attr.BotXMajor  = true;
    else if (lslope < -(1<<18)) attr.TopXMajor  = true;
    else                        attr.LeftYMajor = true;
    s16 end = le;
    DS_CLAMP(end, >, re)
    DS_CLAMP(end, >, 256)
    for (; x < end; x++)
    {
        z = SWRen_Interpolate(x, ls, re, wl, wr, zl, zr, false, gx->LatWBuffer, true);
        color.R = SWRen_Interpolate(x, ls, re, wl, wr, cl.R, cr.R, false, persp, false);
        color.G = SWRen_Interpolate(x, ls, re, wl, wr, cl.G, cr.G, false, persp, false);
        color.B = SWRen_Interpolate(x, ls, re, wl, wr, cl.B, cr.B, false, persp, false);
        s = SWRen_Interpolate(x, ls, re, wl, wr, sl, sr, false, persp, false);
        t = SWRen_Interpolate(x, ls, re, wl, wr, tl, tr, false, persp, false);

        attr.AACov = lcov >> 5;
        lcov += lcovinc;

        SWRen_RasterizePixel(sys, poly, x, y, z, color, s, t, attr, lfill);
    }

    attr.EdgeFlags = 0;
    if      (y >= (poly->Bot-1)) attr.BotXMajor  = true;
    else if (y == poly->Top) attr.TopXMajor  = true;

    attr.AACov = 0x1F;
    end = rs;
    DS_CLAMP(end, >, re)
    DS_CLAMP(end, >, 256)
    for (; x < end; x++)
    {
        z = SWRen_Interpolate(x, ls, re, wl, wr, zl, zr, false, gx->LatWBuffer, true);
        color.R = SWRen_Interpolate(x, ls, re, wl, wr, cl.R, cr.R, false, persp, false);
        color.G = SWRen_Interpolate(x, ls, re, wl, wr, cl.G, cr.G, false, persp, false);
        color.B = SWRen_Interpolate(x, ls, re, wl, wr, cl.B, cr.B, false, persp, false);
        s = SWRen_Interpolate(x, ls, re, wl, wr, sl, sr, false, persp, false);
        t = SWRen_Interpolate(x, ls, re, wl, wr, tl, tr, false, persp, false);

        SWRen_RasterizePixel(sys, poly, x, y, z, color, s, t, attr, cfill);
    }

    attr.EdgeFlags = 0;
    if      (rslope < -(1<<18)) attr.BotXMajor   = true;
    else if (rslope >  (1<<18)) attr.TopXMajor   = true;
    else                        attr.RightYMajor = true;

    end = re;
    DS_CLAMP(end, >, 256)
    for (; x < end; x++)
    {
        z = SWRen_Interpolate(x, ls, re, wl, wr, zl, zr, false, gx->LatWBuffer, true);
        color.R = SWRen_Interpolate(x, ls, re, wl, wr, cl.R, cr.R, false, persp, false);
        color.G = SWRen_Interpolate(x, ls, re, wl, wr, cl.G, cr.G, false, persp, false);
        color.B = SWRen_Interpolate(x, ls, re, wl, wr, cl.B, cr.B, false, persp, false);
        s = SWRen_Interpolate(x, ls, re, wl, wr, sl, sr, false, persp, false);
        t = SWRen_Interpolate(x, ls, re, wl, wr, tl, tr, false, persp, false);

        attr.AACov = rcov >> 5;
        rcov += rcovinc;

        SWRen_RasterizePixel(sys, poly, x, y, z, color, s, t, attr, rfill);
    }
}

void SWRen_RasterizeScanline(Console* sys, u8 y)
{
    GX3D* gx = &sys->GX3D;
    for (int i = 0; i < gx->RenderPolyCount; i++)
    {
        if ((y >= gx->RenderPolyRAM[i].Top) && (y <= gx->RenderPolyRAM[i].Bot))
        {
            SWRen_RasterizePoly(sys, &gx->RenderPolyRAM[i], y);
        }
    }
}

void SWRen_ClearScanline(GX3D* gx, u8 y)
{
    for (int x = 0; x < 256; x++)
    {
        gx->ZBuf[true][y][x] = (gx->ZBuf[false][y][x] = (((gx->LatRearDepth+1) << ((gx->LatWBuffer) ? 9 : 8)) - 1)); // checkme
        // checkme: does it default to front or back facing?
        // checkme: how does this work with translucency?
        gx->ABuf[true][y][x] = (gx->ABuf[false][y][x] = (AttrBuf){.OpaquePolygonID = gx->LatRearAttr.ID, .Fog = gx->LatRearAttr.Fog});

        Colors color = SWRen_RGB555to666((Colors){.R = gx->LatRearAttr.R, .G = gx->LatRearAttr.G, .B = gx->LatRearAttr.B});
        gx->CBuf[true][y][x] = (gx->CBuf[false][y][x] = (color.R | (color.G << 6) | (color.B << 12) | (gx->LatRearAttr.Alpha << 18)));
    }
}

void SWRen_PostProcessScanline(GX3D* gx, u8 y)
{
    if (gx->LatRasterCR.Fog)
    {
        Colors fogcolor = SWRen_RGB555to666((Colors){.R = ((gx->LatFogColor >> 0) & 0x1F), .G = ((gx->LatFogColor >> 5) & 0x1F), .B = ((gx->LatFogColor >> 10) & 0x1F)});
        u8 fogalpha = (gx->LatFogColor >> 16) & 0x1F;
        for (int i = 0; i < 2; i++)
        {
            for (int x = 0; x < 256; x++)
            {
                if (!gx->ABuf[i][y][x].Fog) continue;

                s32 z = gx->ZBuf[i][y][x];
                if (!gx->LatWBuffer)
                {
                    // TODO: idk if im handling Z depth properly.
                    z <<= 1;
                }
                z -= gx->LatFogOffset * 0x200;
                z >>= 2;
                z <<= gx->LatRasterCR.FogShift;

                DS_CLAMP(z, <, 0)
                DS_CLAMP(z, >, 32<<17)

                // interpolate fog table
                s8 index = ((z >> 17) - 1);
                u32 frac = z & ((1<<17)-1);
                frac = ((gx->LatFogTable[index+(index<0)] * ((1<<17)-frac)) + (gx->LatFogTable[index+(index<31)] * frac)) >> 17;
                if (frac >= 127) frac = 128;

                Colors color = (Colors){.R = ((gx->CBuf[i][y][x] >> 0) & 0x3F), .G = ((gx->CBuf[i][y][x] >> 6) & 0x3F), .B = ((gx->CBuf[i][y][x] >> 12) & 0x3F)};
                if (!gx->LatRasterCR.FogMode)
                {
                    color.RGB = ((fogcolor.RGB * frac) + (color.RGB * (128-frac))) / 128;
                }
                u8 alpha = (gx->CBuf[i][y][x] >> 18);
                alpha = ((fogalpha * frac) + (alpha * (128-frac))) / 128;

                gx->CBuf[i][y][x] = color.R | (color.G << 6) | (color.B << 12) | (alpha << 18);
            }
        }
    }

    if (gx->LatRasterCR.EdgeMark)
    {
        for (int x = 0; x < 256; x++)
        {
            AttrBuf attr = gx->ABuf[false][y][x];
            if (attr.EdgeFlags)
            {
                for (int i = 0; i < 4; i++)
                {
                    constexpr s8 ytable[4] = {-1, 1, 0 ,0};
                    constexpr s8 xtable[4] = {0, 0, -1, 1};
                    u8 yc = y + ytable[i];
                    u16 xc = x + xtable[i];
                    // NOTE: the hardware does not handle overflow/underflow of the framebuffer gracefully
                    // this results in it either reading the clear plane attrs/depth *or* the 2nd scanline prior/after
                    if (((yc > 191) || (xc > 255))
                        ? ((attr.OpaquePolygonID != gx->LatRearAttr.ID)
                            && (gx->ZBuf[false][y][x] < (((gx->LatRearDepth+1) << ((gx->LatWBuffer) ? 9 : 8)) - 1)))
                        : ((attr.OpaquePolygonID != gx->ABuf[false][yc][xc].OpaquePolygonID)
                            && (gx->ZBuf[false][y][x] < gx->ZBuf[false][yc][xc])))
                    {
                        // force coverage to 50%.
                        // checkme: exact value?
                        gx->ABuf[false][y][x].AACov = ((1<<5)-1)/2;

                        gx->CBuf[false][y][x] = gx->LatEdgeTable[attr.OpaquePolygonID/8];
                        break;
                    }
                }
            }
        }
    }

    if (gx->LatRasterCR.AntiAlias)
    {
        for (int x = 0; x < 256; x++)
        {
            u8 cov = gx->ABuf[false][y][x].AACov;

            cov += (cov != 0);
            u32 outc = 0;
            if ((gx->CBuf[true][y][x] >> 18) != 0)
            {
                for (int i = 0; i < 6*4; i+=6)
                {
                    u8 tc = (gx->CBuf[false][y][x] >> i) & 0x3F;
                    u8 bc = (gx->CBuf[true][y][x] >> i) & 0x3F;
                    outc |= (((tc * cov) + (bc * (32-cov))) / 32) << i;
                }
                gx->CBuf[false][y][x] = outc;
            }
        }
    }
}

void SWRen_RasterizerFrame(Console* sys)
{
    if (!sys->PowerCR9.GPURasterizerPower)
    {
        sys->RenderedLines+=192;
        return;
    }

    SWRen_ClearScanline(&sys->GX3D, 0);
    SWRen_RasterizeScanline(sys, 0);
    for (int y = 1; y < 192; y++)
    {
        SWRen_ClearScanline(&sys->GX3D, y);
        SWRen_RasterizeScanline(sys, y);
        SWRen_PostProcessScanline(&sys->GX3D, y-1);
        sys->RenderedLines = y;
    }
    SWRen_PostProcessScanline(&sys->GX3D, 191);
    sys->RenderedLines = 192;
}

void SWRen_SetTarget(Console* sys, const timestamp now)
{
    if (sys->SWRenTarget < now)
        sys->SWRenTarget = now;
}

void SWRen_Sync(Console* sys, timestamp now)
{
    if (!sys->SWRenStart) return;
    SWRen_SetTarget(sys, now);
    while (sys->SWRenTimestamp < now) SDL_CPUPauseInstruction();
}

void SWRen_SyncRenderedLines(Console* sys, u8 y)
{
    while (sys->RenderedLines < y);
}

void SWRen_Wait(Console* sys, const timestamp now)
{
    while (now >= sys->SWRenTarget) SDL_CPUPauseInstruction();
}

void SWRen_Init(Console* sys, const timestamp now)
{
    if (sys->SWRenStart) return;
    sys->SWRenTarget = now;
    sys->SWRenTimestamp = now;
    sys->SWRenStart = true;
}

void SWRen_Skip(Console* sys, const timestamp now)
{
    if (!sys->SWRenStart) return;
    while (sys->SWRenTimestamp < sys->SWRenTarget) SDL_CPUPauseInstruction();

    timestamp diff = now - sys->SWRenTarget;
    sys->SWRenTarget += diff;
    sys->SWRenTimestamp += diff;
}

int SDLCALL SWRen_MainLoop(void* ptr)
{
    Console* sys = ptr;
    while (!sys->SWRenStart) SDL_CPUPauseInstruction();

    while (!sys->KillSWRen)
    {
        SWRen_Wait(sys, sys->SWRenTimestamp);
        SWRen_RasterizerFrame(sys);
        sys->SWRenTimestamp += DSClk33(NTRScanline_Cycles*263);
    }
    return 0;
}
