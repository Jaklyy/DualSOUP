#include <assert.h>
#include <stddef.h>
#include "bus.h"
#include "core/arm/arm7/arm.h"
#include "core/arm/arm9/arm.h"
#include "core/utils.h"
#include "core/io/dma.h"
#include "core/console.h"
#include "core/carts/gamepak.h"
#include "core/video/video.h"
#include "core/scheduler.h"
#include "vram.h"


bool Bus_DebugBreak(Console* sys, timestamp now, Bus_Breakpoint bkptlist[const Bus_DebugMaxWatch], u64 bkptnum, u32 addr, u8 size, bool write, u8 man, u32 matchdata)
{
    for (u64 i = 0; i < bkptnum; i++)
    {
        if (write ? bkptlist[i].MustRead : bkptlist[i].MustWrite)
            continue;
        if (((u32)bkptlist[i].MaskForMatch & (u32)bkptlist[i].DataToMatch) != ((u32)bkptlist[i].MaskForMatch & matchdata))
            continue;
        if (!(bkptlist[i].ManMask & ((u32)1<<man)))
            continue;
        if ((u32)bkptlist[i].AddrMin > addr)
            continue;
        if ((u32)bkptlist[i].AddrMax < addr)
            continue;
        if (!(bkptlist[i].WidthMask & ((u32)1<<size)))
            continue;

        Sched_AddEvent(sys, now, Evt_DebugBreak);
        return true;
    }
    return false;
}

void AHB_Reset(AHBImpl* ahb)
{
    BusReq stub = {.Lock = false, .Man9 = MAN_NONE, .Type = HTRANS_IDLE};

    ahb->HLock = MAN_NONE;
    ahb->Control = stub;
    ahb->Data = stub;
    ahb->RequestList = 0;
    ahb->LockSched = false;
    ahb->RData = 0; // checkme?
}

void Bus7_Init(BusImpl* bus)
{
    bus->PipeCycles = DSClk33(0);
}

void Bus_Reset(BusImpl* bus)
{
    bus->HLockGeneric = MAN_NONE;
    bus->ComplMan = MAN_NONE;
    bus->GrantMan = MAN_NONE;
    bus->NoPrev = true;
    bus->FIFOEmpty = true;

    bus->LockSched = false;
    bus->FIFOFillPtr = 0;
    bus->FIFODrainPtr = 0;
    bus->ReqList = 0;
    bus->PipeNum = 0;
    bus->CBDIRTY = false;
}

void MainRAM_Init(Console* sys, NTRFCRAM fcramsize)
{
    sys->BusMR.BurstLimitTs = timestamp_max;
    switch(fcramsize)
    {
    case NTRFCRAM_4MiB:  sys->BusMR.AddrSubmMask = (sys->BusMR.AddrLatchMask = (MiB(4)-1)); break;
    case NTRFCRAM_8MiB:  sys->BusMR.AddrSubmMask = (sys->BusMR.AddrLatchMask = (MiB(8)-1)); break;
    case NTRFCRAM_16MiB: sys->BusMR.AddrSubmMask = (sys->BusMR.AddrLatchMask = (MiB(16)-1)); break;
    case NTRFCRAM_32MiB: sys->BusMR.AddrSubmMask = (sys->BusMR.AddrLatchMask = (MiB(32)-1)); break;
    }
    sys->BusMR.AddrLatchMask >>= 1; // latched addresses are halfword addrs, not byte
}

timestamp BusContention(Console* sys, timestamp cur, const NTRAHB_Devices device)
{
    // check if the device we're accessing is busy
    // sequential accesses shouldn't need to be checked on
    if (sys->AHBBusyTS[device] > cur)
        return sys->AHBBusyTS[device] - cur;
    else return 0;
}

void AddBusContention(Console* sys, const timestamp cur, const NTRAHB_Devices device)
{
    sys->AHBBusyTS[device] = cur+DSClk33(1)+DSClk33(1);
}


// Welcome to my special little hell. :D
void MainRAM_Request(Console* sys, timestamp now, const bool a9)
{
    BusMainRAM* mr = &sys->BusMR;

    if (a9) mr->IsReq9 = true;
    else    mr->IsReq7 = true;

    DS_CLAMP(now, <, mr->LastFetchTs)
    Sched_AddEvent(sys, now, Evt_MainRAM);
}

bool MainRAM_KillBurst(Console* sys, timestamp now)
{
    BusMainRAM* mr = &sys->BusMR;

    if (mr->BurstActive)
    {
        // stop main ram burst if still running
        if (mr->PrevWrite) now += DSClk33(5); // stores: 5 cycle cooldown period
        else               now += DSClk33(3); // loads:  3 cycle cooldown period

        if (mr->IsReq9 || mr->IsReq7)
        {
            Sched_AddEvent(sys, now, Evt_MainRAM);
        }
        mr->BurstLimitTs = timestamp_max;
        mr->PrefetchActive = false;
        mr->LastFetchTs = now;
        mr->BurstActive = false;
        mr->CurReq = MainRAM_None;
        return true;
    }
    return false; // burst was already terminated
}

void MainRAM_TestKillBurst(Console* sys, timestamp now, bool a9)
{
    BusMainRAM* mr = &sys->BusMR;
    if (a9) { if (mr->CurReq != MainRAM_A9) return; }
    else    { if (mr->CurReq != MainRAM_A7) return; }
    MainRAM_KillBurst(sys, now+DSClk33(1));
}

void MainRAM_Run(Console* sys, timestamp now)
{
    BusMainRAM* mr = &sys->BusMR;
    MainRAM_Buses grant = MainRAM_None;

    if (now > mr->BurstLimitTs && MainRAM_KillBurst(sys, now)) return;

    if (mr->Locked != MainRAM_None) // main ram interface respects atomic lock signals
    {
        // make sure there's an actual req happening first, just in case; CHECKME: is this check useful?
        if (mr->Locked == MainRAM_A9)
        {
            if (mr->IsReq9) grant = MainRAM_A9;
            //else LogPrint(LOG_ARM9|LOG_FCRAM, "ARM9 Atomic access to fcram but no req?\n"); checkme: i dont think this is actually an issue?
        }
        else // arm7
        {
            if (mr->IsReq7) grant = MainRAM_A7;
            else LogPrint(LOG_ARM7|LOG_FCRAM, "ARM7 Atomic access to fcram but no req?\n");
        }
    }
    else if (sys->ExtMemCR_Shared.MRA7Priority)
    {
        // check arm7 req first
        if      (mr->IsReq7) grant = MainRAM_A7;
        else if (mr->IsReq9) grant = MainRAM_A9;
    }
    else
    {
        // check arm9 req first
        if      (mr->IsReq9) grant = MainRAM_A9;
        else if (mr->IsReq7) grant = MainRAM_A7;
    }

    if (grant == MainRAM_None) { MainRAM_KillBurst(sys, now); return; }

    BusReq* r = ((grant == MainRAM_A9) ? (&sys->AHB9.Data)
                                       : (&sys->Bus7.PipeFIFO[sys->Bus7.ReqActivePtr]));
    AHB_HSIZE size = r->Size;
    u32 addr = (r->Addr >> size) << size; // make sure addr is aligned for word fetches
    bool nseq = r->Type == HTRANS_NONSEQ;
    bool write = r->Write;
    bool lock = r->Lock;
    u32 wrdata;
    if (write) wrdata = ROR32(r->WrData, (addr & 2)*8);

    nseq |= (!mr->BurstActive);
    nseq |= (write != mr->PrevWrite); // split burst if switching from read to write
    nseq |= (addr <= mr->PrevAddr); // this is part of a really stupid theory i have on how dma bursts work
    nseq |= (grant != mr->CurReq); // split burst if switching which bus has grant
    nseq |= (now > mr->BurstLimitTs); // TODO: this should probably be regardless of an access occuring

    if (nseq && MainRAM_KillBurst(sys, now)) return;
    mr->PrevWrite = write;
    mr->PrevAddr = addr;
    mr->CurReq = grant;

    mr->BurstActive = true;

    mr->Locked = (lock ? grant : MainRAM_None);

#define MRStepAddr mr->AddrLatch = (mr->AddrLatch + 1) & mr->AddrLatchMask;

    if (nseq)
    {
        mr->AddrLatch = (addr & mr->AddrSubmMask) >> 1;
        mr->WeirdStart = ((addr & 0x1E) >= 0x1A);
        mr->BurstLimitTs = now + DSClk33(241) + DSClk33(1);
    }
    else MRStepAddr

#ifdef SANITYCHECK
    u32 fauxaddr = (addr & mr->AddrSubmMask) >> 1;
    if ((addr & 0xFF000000) != 0x02000000) printf("BAD ADDRESS????\n");
    if ((r->Type < HTRANS_NONSEQ)) printf("BAD TRANSFER TYPE??\n");
    if ((mr->AddrLatch != fauxaddr) || ((addr & 0xFF000000) != 0x02000000))
    {
        LogPrint(LOG_FCRAM, "MR ADDR MISMATCH: %08X %08X %i %i %i %i\n", mr->AddrLatch << 1, addr, grant == MainRAM_A9, r->Man, r->CB, r->Type);
#ifdef MRTURBOLOG
        BusReq* l;
        for (size_t i = 0; i < countof(mr->REQLOG); i++)
        {
            l = &mr->REQLOG[(mr->REQLOGPTR + i) % countof(mr->REQLOG)];
            printf("%02zu: a: %08"PRIX32" d: %08"PRIX32" w:%i l:%i m:%"PRIu8" p:%01"PRIX8" s:%01"PRIX8" t:%01"PRIX8" c:%02"PRIu8"\n", i, l->Addr, l->WrData, l->Write, l->Lock, l->Man, *(u8*)&l->Prot, l->Size, l->Type, l->CB);
        }
        l = r;
        printf("%02zu: a: %08"PRIX32" d: %08"PRIX32" w:%i l:%i m:%"PRIu8" p:%01"PRIX8" s:%01"PRIX8" t:%01"PRIX8" c:%02"PRIu8"\n", (size_t)32, l->Addr, l->WrData, l->Write, l->Lock, l->Man, *(u8*)&l->Prot, l->Size, l->Type, l->CB);
#endif
    }
#endif

    bool kill = false;
    u32 rdata;
    if (write)
    {
        rdata = 0;
        if (size == HSIZE_8)
        {
#ifdef SANITYCHECK
            if (!nseq) CrashSpectacularly("SEQUENTIAL 8 BIT MAIN RAM WRITE????????????\n");
#endif
            MaskedWrite(sys->MainRAM.b16[mr->AddrLatch], wrdata, 0xFF << ((addr & 1)*8));
            now += DSClk33(3); // takes longer for some reason
            kill = true; // CHECKME: it takes less time for it to cooldown, so i assume it does it early somehow??
        }
        else
        {
            sys->MainRAM.b16[mr->AddrLatch] = wrdata & 0xFFFF;
            if (size < HSIZE_32) now += (nseq ? DSClk33(2) : DSClk33(0));
            else // 32 bit
            {
                MRStepAddr
                sys->MainRAM.b16[mr->AddrLatch] = wrdata >> 16;
                now += nseq ? DSClk33(3) : DSClk33(1);
            }
        }
    }
    else // read
    {
        rdata = sys->MainRAM.b16[mr->AddrLatch];
        if (size < HSIZE_32)
        {
            if (nseq)
                now += DSClk33(4);
            else
                now += DSClk33(0);

            rdata |= rdata << 16; // duplicate data onto both halves of word
        }
        else // 32 bit; do another fetch for high bytes
        {
            MRStepAddr
            if (nseq)
                now += DSClk33(5);
            else if (mr->PrefetchActive && (now > mr->LastFetchTs)) // questionably emulate read prefetching
                now += DSClk33(0);
            else
                now += DSClk33(1);
            rdata |= sys->MainRAM.b16[mr->AddrLatch] << 16;
        }
        mr->PrefetchActive = true;

        // this is presumably enforced by the SoC main ram interface?
        // so im not sure if it actually uses the address signaled on the bus, or if it latches it internally somehow?
        // this may or may not actually matter?
        if (mr->WeirdStart && ((mr->AddrLatch & 0xF) == 0xF))
            kill = true;
    }

    mr->LastFetchTs = now + DSClk33(1);

#ifdef MRTURBOLOG
    mr->REQLOG[mr->REQLOGPTR++] = ((grant == MainRAM_A9) ? (sys->AHB9.Data)
                                                         : (sys->Bus7.PipeFIFO[sys->Bus7.ReqActivePtr]));\
    mr->REQLOGPTR %= countof(mr->REQLOG);
#endif

    if (grant == MainRAM_A9) AHB_FinishTransfer(sys, rdata, !write, now);
    else Bus7_FinishTransfer(sys, rdata, !write, now, false);

    if (grant == MainRAM_A9) mr->IsReq9 = false;
    else                     mr->IsReq7 = false;

    if (kill) MainRAM_KillBurst(sys, mr->LastFetchTs);
    else Sched_AddEvent(sys, mr->BurstLimitTs, Evt_MainRAM);
}
#undef MRStepAddr

u32 Bus_VRAMDebugRead(Console* sys, u32 addr, const bool a9)
{
    const struct
    {
        u32* bank;
        size_t size;
    } vram[VRAMID_MAX] =
    {
        {sys->VRAM_A.b32, VRAM_A_Size},
        {sys->VRAM_B.b32, VRAM_B_Size},
        {sys->VRAM_C.b32, VRAM_C_Size},
        {sys->VRAM_D.b32, VRAM_D_Size},
        {sys->VRAM_E.b32, VRAM_E_Size},
        {sys->VRAM_F.b32, VRAM_F_Size},
        {sys->VRAM_G.b32, VRAM_G_Size},
        {sys->VRAM_H.b32, VRAM_H_Size},
        {sys->VRAM_I.b32, VRAM_I_Size}
    };

    u16 list;
    if (a9)
    {
        switch((addr >> 20) & 0xE)
        {
            case 0:  list = VRAM_BGA (sys, addr); break;
            case 2:  list = VRAM_BGB (sys, addr); break;
            case 4:  list = VRAM_OBJA(sys, addr); break;
            case 6:  list = VRAM_OBJB(sys, addr); break;
            default: list = VRAM_LCD (sys, addr); break;
        }
    }
    else list = VRAM_ARM7(sys, addr);

    if (!list) return 0;
    else if (stdc_count_ones(list) == 1)
    {
        u8 id = stdc_trailing_zeros(list);
        u32* bank = vram[id].bank;
        size_t size = vram[id].size;
        return bank[(addr & (size-1))/4];
    }
    else // overlap; slow handler
    {
        u32 rdata = 0;
        while (list)
        {
            u8 id = stdc_trailing_zeros(list);
            list &= (~1)<<id;
            u32* bank = vram[id].bank;
            size_t size = vram[id].size;
            rdata |= bank[(addr & (size-1))/4];
        }
        return rdata;
    }
}

void Bus_VRAM(Console* sys, u32* rdata, timestamp* now, u32 addr, const BusReq* req, const bool a9)
{
    const struct
    {
        u16* bank;
        size_t size;
    } vram[VRAMID_MAX] =
    {
        {sys->VRAM_A.b16, VRAM_A_Size},
        {sys->VRAM_B.b16, VRAM_B_Size},
        {sys->VRAM_C.b16, VRAM_C_Size},
        {sys->VRAM_D.b16, VRAM_D_Size},
        {sys->VRAM_E.b16, VRAM_E_Size},
        {sys->VRAM_F.b16, VRAM_F_Size},
        {sys->VRAM_G.b16, VRAM_G_Size},
        {sys->VRAM_H.b16, VRAM_H_Size},
        {sys->VRAM_I.b16, VRAM_I_Size}
    };

    u16 list;
    if (a9)
    {
        switch((addr >> 20) & 0xE)
        {
            case 0:  list = VRAM_BGA (sys, addr); break;
            case 2:  list = VRAM_BGB (sys, addr); break;
            case 4:  list = VRAM_OBJA(sys, addr); break;
            case 6:  list = VRAM_OBJB(sys, addr); break;
            default: list = VRAM_LCD (sys, addr); break;
        }
    }
    else list = VRAM_ARM7(sys, addr);

    if (!list)
    {
        // nobody's home
        if (!req->Write) *rdata = 0;
    }
    else if (stdc_count_ones(list) == 1)
    {
        // 1 region, use simpler logic
        // TODO: just use lut for this case?
        u8 id = stdc_trailing_zeros(list);
        u16* bank = vram[id].bank;
        size_t size = vram[id].size;
        if (req->Write)
        {
            u32 wrdata = req->WrData;
            // TODO: PPU contention
            PPU_Sync(sys, *now); // TODO: DO THIS BETTER
            if (req->Size < HSIZE_32)
            {
                wrdata = ROR32(wrdata, (addr & 2) * 8);
                if (req->Size == HSIZE_8)
                {
                    MaskedWrite(bank[(addr & (size-1))/2], wrdata, 0xFF << ((addr&1)*8));
                }
                else bank[(addr & (size-1))/2] = wrdata;
            }
            else
            {
                addr &= ~3;
                bank[(addr & (size-1))/2] = wrdata;
                *now += DSClk33(1);
                PPU_Sync(sys, *now); // TODO: DO THIS BETTER
                bank[((addr+2) & (size-1))/2] = wrdata >> 16;
            }
            AddBusContention(sys, *now, Dev_VRAM_A + id);
        }
        else
        {
            // TODO: PPU contention
            *now += BusContention(sys, *now, Dev_VRAM_A + id);
            if (req->Size < HSIZE_32)
            {
                *rdata = bank[(addr & (size-1))/2];
                *rdata |= *rdata << 16;
            }
            else
            {
                addr &= ~3;
                *rdata = bank[(addr & (size-1))/2];
                *now += DSClk33(1);
                *rdata |= bank[((addr+2) & (size-1))/2] << 16;
            }
        }
    }
    else // overlap; slow handler
    {
        u16 list2 = list;
        u16 contlist = 0;
        // find which ones have contention
        while (list2)
        {
            u8 id = stdc_trailing_zeros(list2);
            if (BusContention(sys, *now, Dev_VRAM_A + id))
                contlist |= 1<<id;

            list2 &= (~1)<<id;
        }
        list2 = list;
        // now interate through handling reads/writes
        // TODO: This is probably all wrong and going to need a rewrite to fix a lot of shit. especially writes and ppu interaction
        if (req->Write)
        {
            const u32 wrdata = req->WrData;
            *now += DSClk33((req->Size < HSIZE_32) ? 0 : 1); // dumb
            PPU_Sync(sys, *now); // no!
            while (list2)
            {
                u32 tmpwrdata = wrdata;
                u8 id = stdc_trailing_zeros(list2);
                u16* bank = vram[id].bank;
                size_t size = vram[id].size;
                if (req->Size < HSIZE_32)
                {
                    tmpwrdata = ROR32(tmpwrdata, (addr & 2) * 8);
                    if (req->Size == HSIZE_8)
                    {
                        MaskedWrite(bank[(addr & (size-1))/2], tmpwrdata, 0xFF << ((addr&1)*8));
                    }
                    else bank[(addr & (size-1))/2] = tmpwrdata;
                }
                else
                {
                    addr &= ~3;
                    bank[(addr & (size-1))/2] = tmpwrdata;
                    bank[((addr+2) & (size-1))/2] = tmpwrdata >> 16;
                }
                AddBusContention(sys, *now, Dev_VRAM_A + id); // TODO: busy ones might resolve their writes before unbusy ones...?
                list2 &= (~1)<<id;
            }
        }
        else
        {
            *now += DSClk33((req->Size < HSIZE_32) ? 0 : 1); // dumb
            if (contlist)
            {
                *now += 1; // TODO: this is handled differently than other contention causes; fix that.
                list2 &= contlist; // yes, this is correct(ish)
            }
            *rdata = 0;
            while (list2)
            {
                u8 id = stdc_trailing_zeros(list2);
                u16* bank = vram[id].bank;
                size_t size = vram[id].size;
                if (req->Size < HSIZE_32)
                {
                    *rdata |= bank[(addr & (size-1))/2];
                    *rdata |= *rdata << 16;
                }
                else
                {
                    addr &= ~3;
                    *rdata |= bank[(addr & (size-1))/2];
                    *rdata |= bank[((addr+2) & (size-1))/2] << 16;
                }
                list2 &= (~1)<<id;
            }
        }
    }
}

void Bus_AGBVRAM(Console* sys, u32* rdata, timestamp* now, u32 addr, const BusReq* req)
{
    const struct
    {
        u16* bank;
        size_t size;
    } vram[VRAMID_MAX] =
    {
        {sys->VRAM_A.b16, VRAM_A_Size>>1},
        {sys->VRAM_B.b16, VRAM_B_Size>>1},
        {sys->VRAM_C.b16, VRAM_C_Size>>1},
        {sys->VRAM_D.b16, VRAM_D_Size>>1},
        {sys->VRAM_E.b16, VRAM_E_Size>>1},
        {sys->VRAM_F.b16, VRAM_F_Size>>1},
        {sys->VRAM_G.b16, VRAM_G_Size>>1},
        {sys->VRAM_H.b16, VRAM_H_Size>>1},
        {sys->VRAM_I.b16, VRAM_I_Size>>1}
    };

    addr &= 0x1FFFF;
    VRAMBankIDs id;
    switch(addr >> 14)
    {
    case 0 ... 3:
        id = VRAMID_E; break;
    case 4: case 6:
        id = VRAMID_F; break;
    case 5: case 7:
        id = VRAMID_G; break;
    }

    addr >>= 1;
    if (req->Write)
    {
        PPU_Sync(sys, *now);
        if ((req->Size == HSIZE_8) && (addr >= 0x8000))
            return LogPrint(LOG_ODD|LOG_ARM7|LOG_VRAM, "AGB Bus: 8 bit writes to OBJ VRAM are ignored. Addr: %08"PRIX32" WData: %08"PRIX32"\n", addr, req->WrData);
        u32 wrdata = req->WrData;
        if (req->Size == HSIZE_32)
        {
            *now += DSClk16(1);
            vram[id].bank[addr & (vram[id].size-1)] = wrdata & 0xFFFF;
            addr++;
            wrdata >>= 16;
            vram[id].bank[addr & (vram[id].size-1)] = wrdata & 0xFFFF;
        }
        else // 16 & 8 bit
        {
            vram[id].bank[addr & (vram[id].size-1)] = ROR32(wrdata, (addr&2)*8) & 0xFFFF;
        }
    }
    else
    {
        if (req->Size == HSIZE_32)
        {
            *now += DSClk16(1);
            *rdata = vram[id].bank[addr & (vram[id].size-1)];
            addr++;
            *rdata |= vram[id].bank[addr & (vram[id].size-1)] << 16;
        }
        else // 16 & 8 bit
        {
            *rdata = vram[id].bank[addr & (vram[id].size-1)];
            *rdata |= *rdata << 16;
        }
    }
}

u32 Bus9_DebugRead(Console* sys, u32 addr)
{
    switch(addr >> 24)
    {
    case 0x02: return MemoryRead(32, sys->MainRAM, addr, sys->BusMR.AddrSubmMask);
    case 0x03:
        switch(sys->WRAMCR)
        {
            case 0: return MemoryRead(32, sys->SharedWRAM,   addr, SharedWRAM_Size  );
            case 1: return MemoryRead(32, sys->SharedWRAMHi, addr, SharedWRAM_Size/2);
            case 2: return MemoryRead(32, sys->SharedWRAMLo, addr, SharedWRAM_Size/2);
            case 3: return 0; break; // unmapped
            default: unreachable();
        }
    case 0x04: return 0; // TODO
    case 0x05: return MemoryRead(32, sys->Palette, addr, Palette_Size);
    case 0x06: return Bus_VRAMDebugRead(sys, addr, true);
    case 0x07: return MemoryRead(32, sys->OAM, addr, OAM_Size);
    case 0x08 ... 0x09: return 0; // TODO
    case 0x0A: return 0; // TODO
    case 0xFF: if ((addr & 0xFFFFF000) == 0xFFFF0000) return MemoryRead(32, sys->NTRBios9, addr, NTRBios9_Size);
               else { [[fallthrough]]; }
    default: return 0;
    }
}

u32 Bus7_DebugRead(Console* sys, u32 addr)
{
    switch((addr>>20) & 0xFF8)
    {
    case 0x000: if (addr < 0x4000) return MemoryRead(32, sys->NTRBios7, addr, NTRBios7_Size);
                else { [[fallthrough]]; }
    default: return 0;
    case 0x020 ... 0x028: return MemoryRead(32, sys->MainRAM, addr, sys->BusMR.AddrSubmMask);
    case 0x030:
        switch(sys->WRAMCR)
        {
        case 0: return MemoryRead(32, sys->ARM7WRAM,     addr, ARM7WRAM_Size    );
        case 1: return MemoryRead(32, sys->SharedWRAMLo, addr, SharedWRAM_Size/2);
        case 2: return MemoryRead(32, sys->SharedWRAMHi, addr, SharedWRAM_Size/2);
        case 3: return MemoryRead(32, sys->SharedWRAM,   addr, SharedWRAM_Size  );
        default: unreachable();
        }
    case 0x038: return MemoryRead(32, sys->ARM7WRAM, addr, ARM7WRAM_Size);
    case 0x040: return 0; // TODO
    case 0x048: return 0; // TODO
    case 0x060 ... 0x068: return Bus_VRAMDebugRead(sys, addr, false);
    case 0x080 ... 0x098: return 0; // TODO
    case 0x0A0 ... 0x0A8: return 0; // TODO
    }
}

void Bus9_Read(Console* sys, BusReq* req, timestamp now)
{
    if (sys->AGB) CrashSpectacularly("ARM9 READ IN GBA MODE %i\n", req->Man9);
    const u32 addr = req->Addr;
    const AHB_HSIZE size = req->Size;
    const u32 width = 8<<size;
    // checkme: are there any devices on the bus with weird handling of addr misalignment or weird access widths?

    if (size > HSIZE_32) CrashSpectacularly("ARM9 AHB READ TOO WIDE: %"PRIu32"\n", width);

    u32 rdata;
    switch(addr >> 24) // check most signficant byte
    {
    case 0x02: // Main RAM
        return MainRAM_Request(sys, now, true); // defer completion of req to main ram handler

    case 0x03: // Shared WRAM
        // NOTE: it seems to still have write contention even if unmapped?
        // Speculation: like still writing the wram interface? and that's just swallowing the read/write?
        now += BusContention(sys, now, Dev_WRAM9);
        switch(sys->WRAMCR)
        {
            case 0: rdata = MemoryRead(32, sys->SharedWRAM,   addr, SharedWRAM_Size  ); break;
            case 1: rdata = MemoryRead(32, sys->SharedWRAMHi, addr, SharedWRAM_Size/2); break;
            case 2: rdata = MemoryRead(32, sys->SharedWRAMLo, addr, SharedWRAM_Size/2); break;
            case 3: rdata = 0; break; // unmapped
            default: unreachable();
        }
        break;

    case 0x04: // Memory Mapped IO
        // checkme: does all of IO have write contention at the same time?
        // checkme: does all of IO have the exact same timings?
        // checkme: contention would be first here, yes?
        return Sched_AddEvent(sys, now, Evt_IO9); // io is in a separate event for simplicity's sake

    case 0x05: // 2D GPU Palette
        // TODO: 2d gpu contention timings
        if (!((addr & 0x400) ? sys->PowerCR9.PPUBPower : sys->PowerCR9.PPUAPower))
        {
            LogPrint(LOG_ARM9|LOG_ODD, "DISABLED PALETTE READ?\n");
            rdata = 0;
        }
        else
        {
            PPU_Sync(sys, now); // TODO: rework this shit
            now += BusContention(sys, now, Dev_Palette);
            if (size >= HSIZE_32)
            {
                PPU_Sync(sys, now);
                now += DSClk33(1) + BusContention(sys, now, Dev_Palette);
                // should technically be two separate reads
                // not sure if that actually matters?
                rdata = MemoryRead(32, sys->Palette, addr, Palette_Size);
            }
            else
            {
                rdata = MemoryRead(16, sys->Palette, addr, Palette_Size);
                rdata |= rdata << 16; // fetch is mirrored in both halves
            }
        }
        break;

    case 0x06: // VRAM
        Bus_VRAM(sys, &rdata, &now, addr, req, true); break;

    case 0x07: // 2D GPU OAM
        // TODO: 2d gpu contention timings
        if (!((addr & 0x400) ? sys->PowerCR9.PPUBPower : sys->PowerCR9.PPUAPower))
        {
            LogPrint(LOG_ARM9|LOG_ODD, "DISABLED OAM READ?\n");
            rdata = 0;
        }
        else
        {
            now += BusContention(sys, now, Dev_Palette);
            rdata = MemoryRead(32, sys->OAM, addr, OAM_Size);
        }
        break;

    case 0x08 ... 0x09: // GBA Game Pak ROM
        return GamePakBus_ROMHandler(sys, now, 0, false, true);

    case 0x0A: // GBA Game Pak SRAM
        return GamePakBus_RAMHandler(sys, now, false, true);

    case 0xFF: // NDS BIOS
        if ((addr & 0xFFFFF000) == 0xFFFF0000)
        {
            // bios does not have contention, interestingly enough.
            rdata = MemoryRead(32, sys->NTRBios9, addr, NTRBios9_Size);
            break;
        }
        else { [[fallthrough]]; }

    default: // Unmapped Device;
        LogPrint(LOG_ODD|LOG_ARM9|LOG_OOB,"NTR AHB9: %"PRIu32" bit read from unmapped memory at 0x%08"PRIX32"? Something went wrong?\n", width, addr);
        rdata = 0; // always reads 0
        break;
    }

    AHB_FinishTransfer(sys, rdata, true, now);
}

void Bus9_Write(Console* sys, BusReq* req, timestamp now)
{
    if (sys->AGB) CrashSpectacularly("ARM9 WRITE IN GBA MODE %i\n", req->Man9);
    const u32 addr = req->Addr;
    const AHB_HSIZE size = req->Size;
    const u32 width = 8<<size;
    const u32 mask = MakeWriteMask(addr, size);

    const u32 wrdata = req->WrData;
    // checkme: are there any devices on the bus with weird handling of addr misalignment or weird access widths?

    if (size > HSIZE_32) CrashSpectacularly("ARM9 BUS READ TOO WIDE: %"PRIu32"\n", width);

    switch(addr >> 24) // check most signficant byte
    {
    case 0x02: // Main RAM
        return MainRAM_Request(sys, now, true); // defer completion of req to main ram handler

    case 0x03: // Shared WRAM
        // NOTE: it seems to still have write contention even if unmapped?
        AddBusContention(sys, now, Dev_WRAM9);
        switch(sys->WRAMCR)
        {
            case 0: MemoryWrite(32, sys->SharedWRAM  , addr, SharedWRAM_Size  , wrdata, mask); break;
            case 1: MemoryWrite(32, sys->SharedWRAMHi, addr, SharedWRAM_Size/2, wrdata, mask); break;
            case 2: MemoryWrite(32, sys->SharedWRAMLo, addr, SharedWRAM_Size/2, wrdata, mask); break;
            case 3: break;
            default: unreachable();
        }
        break;

    case 0x04: // Memory Mapped IO
        return Sched_AddEvent(sys, now, Evt_IO9); // io is in a separate event for simplicity's sake

    case 0x05: // 2D GPU Palette
        // TODO: 2d gpu contention timings
        if (!((addr & 0x400) ? sys->PowerCR9.PPUBPower : sys->PowerCR9.PPUAPower) || (size == HSIZE_8))
        {
            if (size == HSIZE_8) LogPrint(LOG_ARM9|LOG_ODD, "8 BIT PALETTE WRITE?\n");
            else                 LogPrint(LOG_ARM9|LOG_ODD, "DISABLED PALETTE WRITE?\n");
            // CHECKME: contention for bytes?
        }
        else
        {
            if (mask & 0x0000FFFF)
            {
                PPU_Sync(sys, now);
                //BusContention(sys->AHBBusyTS, &sys->AHB9.Timestamp, Dev_Palette);
                //AddBusContention(sys->AHBBusyTS, sys->AHB9.Timestamp, Dev_Palette);

                MemoryWrite(32, sys->Palette, addr, Palette_Size, wrdata, mask & 0x0000FFFF);
            }
            if (mask & 0xFFFF0000)
            {
                if (size >= HSIZE_32) now += DSClk33(1);
                PPU_Sync(sys, now);
                //BusContention(sys->AHBBusyTS, &sys->AHB9.Timestamp, Dev_Palette);
                //AddBusContention(sys->AHBBusyTS, sys->AHB9.Timestamp, Dev_Palette);

                MemoryWrite(32, sys->Palette, addr, Palette_Size, wrdata, mask & 0xFFFF0000);
            }
        }
        break;

    case 0x06: // VRAM
        // TODO: 2d gpu contention timings
        if (size == HSIZE_8)
        {
            LogPrint(LOG_ARM9|LOG_ODD, "ARM9: 8 BIT VRAM WRITE?\n");
            // CHECKME: contention for bytes?
        }
        else Bus_VRAM(sys, nullptr, &now, addr, req, true);
        break;

    case 0x07: // 2D GPU OAM
        // TODO: 2d gpu contention timings
        if (!((addr & 0x400) ? sys->PowerCR9.PPUBPower : sys->PowerCR9.PPUAPower) || (width == 8))
        {
            // for some reason oam doesn't support byte writes
            // CHECKME: does it support halfwords?
            if (size == HSIZE_8) LogPrint(LOG_ARM9|LOG_ODD, "8 BIT OAM WRITE?\n");
            else                 LogPrint(LOG_ARM9|LOG_ODD, "DISABLED OAM WRITE?\n");
            // CHECKME: contention for bytes?
        }
        else
        {
            PPU_Sync(sys, now);
            AddBusContention(sys, now, Dev_OAM);
            MemoryWrite(32, sys->OAM, addr, OAM_Size, wrdata, mask);
        }
        break;

    case 0x08 ... 0x09: // GBA Game Pak ROM
        return GamePakBus_ROMHandler(sys, now, 0, false, true);

    case 0x0A: // GBA Game Pak SRAM
        return GamePakBus_RAMHandler(sys, now, false, true);

    default: // Unmapped Device;
        LogPrint(LOG_ODD|LOG_ARM9|LOG_OOB,"NTR AHB9: %"PRIu32" bit write to unmapped memory at 0x%08"PRIX32"? Something went wrong?\n", width, addr);
        break;
    }

    AHB_FinishTransfer(sys, 0, false, now);
}

void Bus7_AGBDecodeRead(Console* sys, BusReq* req, const u32 addr, const u32 width, const AHB_HSIZE size, timestamp now)
{
    u32 rdata = sys->Bus7.ReadBus;
    switch((addr>>24) & 0xFF) // check most signficant byte
    {
    case 0x00: // ARM7 BIOS
        if (addr < 0x4000)
        {
            // a7 bios reads have protection
            // TODO: contemplate exact bios protection mechanism further
            // non-arm7 accesses are rejected entirely
            // CHECKME: this may or may not avoid accessing the bus entirely judging by gba dma behavior?
            if ((req->Man7 != MAN7_ARM7) || addr < sys->Bios7ProtCur)
            {
                rdata = sys->BiosAGBLast; // *special* open bus
                LogPrint(LOG_ARM7|LOG_ODD|LOG_OOB, "AGB Bus: Protected Bios Read? Addr: %08"PRIX32" PC: %08"PRIX32" Something went wrong?\n", addr, sys->A7TDMI.ARM.PC); //gba; so this will get annoying quickly i presume
            }
            else rdata = (sys->BiosAGBLast = MemoryRead(32, sys->AGBBios, addr, AGBBios_Size));
            break;
        }
        else { [[fallthrough]]; }

    default: // Unmapped Device;
        LogPrint(LOG_ODD|LOG_ARM7|LOG_OOB, "AGB Bus: %"PRIu32" bit read from unmapped memory at %08"PRIX32"? PC: %08"PRIX32" Something went wrong?\n", width, addr, sys->A7TDMI.ARM.PC);
        break;

    case 0x02: // External WRAM
    {
        if (size == HSIZE_32)
        {
            now += DSClk16(5);
            rdata = MemoryRead(32, sys->EWRAM, addr, EWRAM_Size);
        }
        else
        {
            now += DSClk16(2);
            rdata = MemoryRead(16, sys->EWRAM, addr, EWRAM_Size);
            rdata |= rdata << 16;
        }
        break;
    }

    case 0x03: // Internal WRAM
        // checkme: do byte accesses only update 8 lanes or 16?
        // TODO: confirm if it actually updates the full 32 bit lanes on NTR hardware
        MaskedWrite(rdata, MemoryRead(32, sys->IWRAM, addr, IWRAM_Size), MakeWriteMask(addr, size));
        //rdata = MemoryRead(32, sys->IWRAM, addr, IWRAM_Size); NTR behavior?
        break;

    case 0x04: // Memory Mapped IO
        return Sched_AddEvent(sys, now, Evt_IOAGB); // io is in a separate event for simplicity's sake

    case 0x05: // Palette RAM
        if (size == HSIZE_32)
        {
            now += DSClk16(1);
            rdata = MemoryRead(32, sys->Palette, addr, PaletteAGB_Size);
        }
        else
        {
            rdata = MemoryRead(16, sys->Palette, addr, PaletteAGB_Size);
            rdata |= rdata << 16;
        }
        break;

    case 0x06: // VRAM
        Bus_AGBVRAM(sys, &rdata, &now, addr, req); break;

    case 0x07: // OAM
        rdata = MemoryRead(32, sys->OAM, addr, OAMAGB_Size);
        break;

    case 0x08 ... 0x0D: // GBA Game Pak ROM
        return GamePakBus_ROMHandler(sys, now, ((addr >> 25) - 4), true, false);

    case 0x0E ... 0x0F: // GBA Game Pak SRAM
        return GamePakBus_RAMHandler(sys, now, true, false);
    }

    Bus7_FinishTransfer(sys, rdata, true, now, false);
}

void Bus7_NTRDecodeRead(Console* sys, BusReq* req, const u32 addr, const u32 width, const u32 size, timestamp now)
{
    u32 rdata = 0;
    switch((addr>>20) & 0xFF8) // check most signficant 9 bits
    {
    case 0x000: // ARM7 BIOS
        if (addr < 0x4000)
        {
            // CHECKME: does bios7 write contention work weirdly with bios prot?
            // CHECKME: does bios7 write contention exist?
            //BusContention(sys->AHBBusyTS, &sys->AHB7.Timestamp, Dev_Bios7);

            // a7 bios reads have protection
            // TODO: contemplate exact bios protection mechanism further
            // non-arm7 accesses are rejected entirely
            // CHECKME: this may or may not avoid accessing the bus entirely judging by gba dma behavior?
            if ((req->Man7 != MAN7_ARM7) || addr < sys->Bios7ProtCur)
            {
                rdata = 0xFFFFFFFF; // returns all 1s for some reason?
                LogPrint(LOG_ARM7|LOG_ODD|LOG_OOB, "NTR Bus7: Protected Bios7 Read? Addr: %08"PRIX32"\n", addr);
            }
            else rdata = MemoryRead(32, sys->NTRBios7, addr, NTRBios7_Size);
            break;
        }
        else { [[fallthrough]]; }

    default: // Unmapped Device;
        LogPrint(LOG_ODD|LOG_ARM7|LOG_OOB, "AGB Bus: %"PRIu32" bit read from unmapped memory at %08"PRIX32"? Something went wrong?\n", width, addr);
        rdata = 0; // always reads 0
        break;

    case 0x020 ... 0x028: // Main RAM
        return MainRAM_Request(sys, now, false); // defer completion of req to main ram handler

    case 0x030: // Shared WRAM
        now += BusContention(sys, now, Dev_WRAM7);
        // CHECKME: it might be possible that contention could delay wram access until after its remapped by arm9?
        switch(sys->WRAMCR)
        {
        case 0: rdata = MemoryRead(32, sys->ARM7WRAM,     addr, ARM7WRAM_Size    ); break;
        case 1: rdata = MemoryRead(32, sys->SharedWRAMLo, addr, SharedWRAM_Size/2); break;
        case 2: rdata = MemoryRead(32, sys->SharedWRAMHi, addr, SharedWRAM_Size/2); break;
        case 3: rdata = MemoryRead(32, sys->SharedWRAM,   addr, SharedWRAM_Size  ); break;
        default: unreachable();
        }
        break;

    case 0x038: // ARM7 WRAM
        now += BusContention(sys, now, Dev_WRAM7 /* checkme: i think this is wrong actually...? */);
        rdata = MemoryRead(32, sys->ARM7WRAM, addr, ARM7WRAM_Size);
        break;

    case 0x040: // Memory Mapped IO
        return Sched_AddEvent(sys, now, Evt_IO7); // io is in a separate event for simplicity's sake

    case 0x048: // WiFi
        WiFi_Read(sys, &rdata, &now, addr, size); break;

    case 0x060 ... 0x068: // VRAM
        Bus_VRAM(sys, &rdata, &now, addr, req, false); break;

    case 0x080 ... 0x098: // GBA Game Pak ROM
        return GamePakBus_ROMHandler(sys, now, 0, false, false);

    case 0x0A0 ... 0x0A8: // GBA Game Pak SRAM
        return GamePakBus_RAMHandler(sys, now, false, false);
    }

    Bus7_FinishTransfer(sys, rdata, true, now, false);
}

void Bus7_AGBDecodeWrite(Console* sys, BusReq* req, const u32 addr, const u32 mask, const AHB_HSIZE size, u32 width, timestamp now)
{
    const u32 wrdata = req->WrData;
    // checkme: are there any devices on the bus with weird handling of addr misalignment or weird access widths?

    switch((addr>>24) & 0xFF) // check most signficant byte
    {
    case 0x02: // EWRAM
        if (size == HSIZE_32) now += DSClk16(5);
        else now += DSClk16(2);
        MemoryWrite(32, sys->EWRAM, addr, EWRAM_Size, wrdata, mask);
        break;

    case 0x03: // IWRAM
        MemoryWrite(32, sys->IWRAM, addr, IWRAM_Size, wrdata, mask);
        break;

    case 0x04: // Memory Mapped IO
        return Sched_AddEvent(sys, now, Evt_IOAGB); // io is in a separate event for simplicity's sake

    case 0x05: // Palette RAM
        PPU_Sync(sys, now);
        if (size == HSIZE_32) now += DSClk16(1);
        if (mask & 0x0000FFFF) sys->Palette.b16[((addr & (PaletteAGB_Size-4))/2)+0] = (wrdata>> 0)&0xFFFF;
        if (mask & 0xFFFF0000) sys->Palette.b16[((addr & (PaletteAGB_Size-4))/2)+1] = (wrdata>>16)&0xFFFF;
        break;

    case 0x06: // VRAM
        Bus_AGBVRAM(sys, 0, &now, addr, req); break;

    case 0x07: // OAM
        if (size == HSIZE_8)
        {
            LogPrint(LOG_ODD|LOG_ARM7, "AGB Bus: 8 bit writes to OAM are ignored. Addr: %08"PRIX32" WData: %08"PRIX32"\n", addr, req->WrData);
            break;
        }
        PPU_Sync(sys, now);
        MemoryWrite(32, sys->OAM, addr, OAMAGB_Size, wrdata, mask);
        break;

    case 0x08 ... 0x0D: // GBA Game Pak ROM
        return GamePakBus_ROMHandler(sys, now, ((addr >> 25) - 4), true, false);

    case 0x0E ... 0x0F: // GBA Game Pak SRAM
        return GamePakBus_RAMHandler(sys, now, true, false);

    default: // Unmapped Device;
        LogPrint(LOG_ODD|LOG_ARM7|LOG_OOB,"AGB Bus: %"PRIu32" bit write to unmapped memory at 0x%08"PRIX32"?\n", width, addr);
        break;
    }

    Bus7_FinishTransfer(sys, 0, false, now, false);
}

void Bus7_NTRDecodeWrite(Console* sys, BusReq* req, const u32 addr, const u32 mask, const AHB_HSIZE size [[maybe_unused]], const u32 width, timestamp now)
{
    const u32 wrdata = req->WrData;
    // checkme: are there any devices on the bus with weird handling of addr misalignment or weird access widths?

    switch((addr>>20) & 0xFF8) // check most signficant 9 bits
    {
    case 0x020 ... 0x028: // Main RAM
        return MainRAM_Request(sys, now, false); // defer completion of req to main ram handler

    case 0x030: // Shared WRAM
        AddBusContention(sys, now, Dev_WRAM7);
        switch(sys->WRAMCR)
        {
            case 0: MemoryWrite(32, sys->ARM7WRAM,     addr, ARM7WRAM_Size,     wrdata, mask); break;
            case 1: MemoryWrite(32, sys->SharedWRAMLo, addr, SharedWRAM_Size/2, wrdata, mask); break;
            case 2: MemoryWrite(32, sys->SharedWRAMHi, addr, SharedWRAM_Size/2, wrdata, mask); break;
            case 3: MemoryWrite(32, sys->SharedWRAM ,  addr, SharedWRAM_Size,   wrdata, mask); break;
            default: unreachable();
        }
        break;

    case 0x038: // ARM7 WRAM
        AddBusContention(sys, now, Dev_WRAM7 /* checkme: probably wrong? */);
        MemoryWrite(32, sys->ARM7WRAM, addr, ARM7WRAM_Size, wrdata, mask);
        break;

    case 0x040: // Memory Mapped IO
        return Sched_AddEvent(sys, now, Evt_IO7); // io is in a separate event for simplicity's sake

    case 0x048: // WiFi
        WiFi_Write(sys, &now, addr, wrdata, mask); break;

    case 0x060 ... 0x068: // VRAM
        Bus_VRAM(sys, nullptr, &now, addr, req, false); break;

    case 0x080 ... 0x098: // GBA Game Pak ROM
        return GamePakBus_ROMHandler(sys, now, 0, false, false);

    case 0x0A0 ... 0x0A8: // GBA Game Pak SRAM
        return GamePakBus_RAMHandler(sys, now, false, false);

    default: // Unmapped Device;
        LogPrint(LOG_ODD|LOG_ARM7|LOG_OOB,"NTR Bus7: %"PRIu32" bit write to unmapped memory at 0x%08"PRIX32"? Something went wrong?\n", width, addr);
        break;
    }

    Bus7_FinishTransfer(sys, 0, false, now, false);
}

void Bus7_Read(Console* sys, BusReq* req, timestamp now)
{
    const u32 addr = req->Addr;
    const AHB_HSIZE size = req->Size;
    const u32 width = 8<<size;

    if (size > HSIZE_32) CrashSpectacularly("ARM7 BUS READ TOO WIDE: %"PRIu32"\n", width);
    // checkme: are there any devices on the bus with weird handling of addr misalignment or weird access widths?

    if (!req->Prot.Data && (req->Man7 == MAN7_ARM7)) // code access by ARM7TDMI
    {
        // set bios protection level depending on if bios is selected by arbiter and word address sent to bios rom interface
        if (addr >= 0x4000) sys->Bios7ProtCur = 0x4000; // bios fully protected
        else if (addr >= sys->Bios7Prot) sys->Bios7ProtCur = sys->Bios7Prot;
        else sys->Bios7ProtCur = 0;
    }

    if (sys->AGB) Bus7_AGBDecodeRead(sys, req, addr, width, size, now);
    else          Bus7_NTRDecodeRead(sys, req, addr, width, size, now);
}

void Bus7_Write(Console* sys, BusReq* req, timestamp now)
{
    const u32 addr = req->Addr;
    const AHB_HSIZE size = req->Size;
    const u32 width = 8<<size;
    const u32 mask = MakeWriteMask(addr, size);

    // disgusting hack
    if (req->Man7 == MAN7_DMA)
        req->WrData = sys->DMA7[(req->CB-CB7_DMARead) % DMA7_Max].RData;

    sys->Bus7.ReadBus = req->WrData; // update open bus value for gba mode

    if (sys->AGB) Bus7_AGBDecodeWrite(sys, req, addr, mask, size, width, now);
    else          Bus7_NTRDecodeWrite(sys, req, addr, mask, size, width, now);
}

void Bus9_KillBursts(Console* sys, const timestamp now)
{
    if (sys->BusMR.CurReq == MainRAM_A9)
        MainRAM_KillBurst(sys, now);

    GamePakBus_KillBurst(sys, now, true);
}

void Bus9_Idle(Console* sys, const timestamp now)
{
    // no access performed this cycle
    // speculation: treat as signal to kill bursts
    Bus9_KillBursts(sys, now);
}

void Bus9_Busy(Console* sys [[maybe_unused]], const timestamp now [[maybe_unused]])
{
    // no access performed this cycle
    // speculation: do *not* kill bursts
}

void Bus7_KillBursts(Console* sys, const timestamp now)
{
    if (sys->BusMR.CurReq == MainRAM_A7)
        MainRAM_KillBurst(sys, now);

    GamePakBus_KillBurst(sys, now, false);
}

void Bus7_Idle(Console* sys, const timestamp now)
{
    // no access performed this cycle
    // speculation: treat as signal to kill bursts
    Bus7_KillBursts(sys, now);
}

void Bus7_Busy(Console* sys [[maybe_unused]], const timestamp now [[maybe_unused]])
{
    // no access performed this cycle
    // speculation: do *not* kill bursts
}

void Bus7_A7Wake(Console* sys, const timestamp now)
{
    sys->A7ClkDisable = false;
    if ((sys->Bus7.ReqList & (1<<MAN7_ARM7)) && !sys->Bus7.LockSched)
    {
        sys->Bus7.LockSched = true;
        Sched_AddEventIfEarlier(sys, now, Evt_Bus7Comp);
    }
}

void Bus7_Req(Console* sys, const BusReq* req, const timestamp now)
{
    BusImpl* bus = &sys->Bus7;

    if (bus->ReqList & ((typeof(bus->ReqList))1 << req->Man))
    {
        Sched_AddEvent(sys, now, Evt_DebugBreak);
        LogPrint(LOG_ALWAYS, "BUS REQ OVERWRITE!!!!! %"PRIu8" %i %i\n", req->Man, req->CB, bus->Reqs[req->Man].CB);
    }
    bus->ReqList |= ((typeof(bus->ReqList))1 << req->Man);
    bus->Reqs[req->Man] = *req;

    if (!bus->LockSched)
    {
        bus->LockSched = true;
        Sched_AddEventIfEarlier(sys, now, Evt_Bus7Comp);
    }
}

void Bus7_FinishTransfer(Console* sys, const u32 rdata, const bool isread, const timestamp end, const bool noprev)
{
    BusImpl* bus = &sys->Bus7;
    if (isread) bus->ReadBus = rdata;
    bus->NoPrev = noprev;
    Sched_AddEvent(sys, end+DSClkSys(1, sys->AGB), Evt_Bus7Comp);
}

void Bus7_RunCompCB(Console* sys, timestamp now)
{
    BusImpl* bus = &sys->Bus7;

#if 0
    if (a9 && bus->ComplMan == MAN9_DMA0 && bus->GrantMan == MAN9_DMA0) printf("COMP + GRANT %lu\n", now);
    else if (a9 && bus->ComplMan == MAN9_DMA0) printf("COMP %lu\n", now);
    else if (a9 && bus->GrantMan == MAN9_DMA0) printf("GRANT %lu\n", now);
#endif

    // completion callback
    bus->CBDIRTY = false;
    switch(bus->ComplCB)
    {
    case CB_None: break;
    case CB9_BIU9InstrNormal ... CB9_BIU9Idle:
    case CB9_DMA: unreachable();
    case CB7_7TDMIData: A7TDMI_DataPost(&sys->A7TDMI, now, bus->ComplRead); break;
    case CB7_7TDMIInstr: A7TDMI_InstrReadPost(&sys->A7TDMI, now, bus->ComplRead); break;
    case CB7_DMARead ... CB7_DMABusyMAX: DMA_CompPost(sys, now, (bus->ComplCB-CB7_DMARead) % DMA7_Max, (bus->ComplCB-CB7_DMARead) / DMA7_Max, false); break;
    case CB7_DMAControllerBusy: break;
    }
}

void Bus7_RunGrantCB(Console* sys, timestamp now)
{
    BusImpl* bus = &sys->Bus7;

    // arbitration grant
    switch(bus->GrantCB)
    {
    case CB_None: break;
    case CB9_BIU9InstrNormal ... CB9_BIU9Idle:
    case CB9_DMA: unreachable();
    case CB7_7TDMIData: break;
    case CB7_7TDMIInstr: break;
    case CB7_DMARead ... CB7_DMAControllerBusy: DMA_Step(sys, now, false); break;
    }
}

#define reqlista7deny (((!sys->A7ClkDisable) ? u32_max : ~(1<<MAN7_ARM7)) & bus->ReqList) // speculative method of implementing arm7 halt

void Bus7_RunComp(Console* sys, timestamp now)
{
    BusImpl* bus = &sys->Bus7;
    bus->ComplRead = bus->ReadBus;
    bus->ComplCB = CB_None;
    bus->ComplMan = MAN_NONE;
    bus->ComplLoad = false;

    timestamp len = DSClkSys(1, sys->AGB);

    // process last completion
    if (!bus->NoPrev)
    {
        BusReq* reqold = &bus->PipeFIFO[bus->ReqActivePtr];
        bus->ComplMan = reqold->Man;
        u8 mandebug = bus->ComplMan;
        bus->ComplCB = reqold->CB;
        bus->ComplLoad = !reqold->Write;

        Bus_DebugBreak(sys, now, sys->Bus7_Watch, sys->Bus7_NumWatch, reqold->Addr, reqold->Size, reqold->Write, mandebug, (reqold->Write ? reqold->WrData : bus->ComplRead));

        len = now - bus->PipeExitTs[bus->ReqActivePtr];
        // hack for dma
        if (reqold->CB >= CB7_DMARead && reqold->CB <= CB7_DMAReadMAX) DMA_RDataHack(sys, reqold->CB-CB7_DMARead, false, bus->ReadBus, len);
        if (len > DSClkSys(1, sys->AGB))
        {
            for (size_t i = 0; i < countof(bus->PipeExitTs); i++)
                bus->PipeExitTs[i] += (len-DSClkSys(1, sys->AGB));
        }
    }

    Bus7_RunCompCB(sys, now);
    Sched_AddEvent(sys, now, Evt_Bus7Grant);
}

void Bus7_RunGrant(Console* sys, timestamp now)
{
    BusImpl* bus = &sys->Bus7;
    bus->GrantCB = CB_None;
    bus->GrantMan = MAN_NONE;
    // arbitrate next req
    if (reqlista7deny)
    {
        u8 manager;
        // handle locked transfers
        if (bus->HLockGeneric == MAN_NONE) // not locked
            manager = stdc_trailing_zeros(reqlista7deny);
        else
        {
            manager = bus->HLockGeneric; // locked, manager stays the original

            if (!(bus->ReqList & (1<<manager))) // make sure it's actually trying to do a transfer
                goto nvm; // assume its holding lock with idle transfers
        }

        bus->ReqList &= ~(1<<manager); // clear req list

        // put entry into fifo
        bus->PipeFIFO[bus->FIFOFillPtr] = bus->Reqs[manager];
        bus->PipeExitTs[bus->FIFOFillPtr] = now + bus->PipeCycles;
        bus->GrantCB = bus->Reqs[manager].CB;
        bus->GrantMan = manager;
        // update lock flag
        bus->HLockGeneric = ((bus->Reqs[manager].Lock) ? manager : MAN_NONE);

        // step fill ptr
        bus->FIFOFillPtr = (bus->FIFOFillPtr + 1) % countof(bus->PipeFIFO);
        bus->PipeNum++;
        if (bus->PipeNum > (s8)countof(bus->PipeFIFO))
        {
            Console_DebugLog(sys);
            CrashSpectacularly("PIPE OVERFILL!!!\n");
        }
        bus->FIFOEmpty = false;
    }
    nvm:

    Bus7_RunGrantCB(sys, now);

    // try to run next access
    BusReq* req = &bus->PipeFIFO[bus->FIFODrainPtr];
    if (!bus->FIFOEmpty && ((bus->PipeExitTs[bus->FIFODrainPtr] <= now)))
    {
        bus->ReqActivePtr = bus->FIFODrainPtr;

        bus->FIFODrainPtr = (bus->FIFODrainPtr + 1) % countof(bus->PipeFIFO);
        if (bus->FIFODrainPtr == bus->FIFOFillPtr) bus->FIFOEmpty = true;
        bus->PipeNum--;
        if (bus->PipeNum < 0)
        {
            Console_DebugLog(sys);
            CrashSpectacularly("PIPE UNDERFILL!!!\n");
        }

        if (req->Type >= HTRANS_NONSEQ)
        {
            if (req->Man != bus->ComplMan) req->Type = HTRANS_NONSEQ; // note: this should technically be enforced by the manager

            // split bursts on nonsequential access
            if (req->Type == HTRANS_NONSEQ) Bus7_KillBursts(sys, now);
            // its time; begin transfer!
            if (req->Write) Bus7_Write(sys, req, now);
            else            Bus7_Read(sys, req, now);
            return; // rest of logic is for handling idle/busy cycles
        }
        else if (req->Type == HTRANS_BUSY)
        {
            if (req->Man != bus->ComplMan) Bus7_KillBursts(sys, now); // HACK
            Bus7_Busy(sys, now);
        }
        else
        {
            // explicit idle transfer
            Bus7_Idle(sys, now);
        }
        Bus7_FinishTransfer(sys, 0, false, now, false);
        return;
    }

    // nothing running; implied idle transfer
    if (!bus->NoPrev) // if previous req was not an implied idle transfer, run one
    {
        Bus7_Idle(sys, now);

        Bus7_FinishTransfer(sys, 0, false, now, true);
        return;
    }

    // try to sleep the bus as an optimization
    timestamp new;
    if ((bus->HLockGeneric != MAN_NONE) ? (bus->ReqList & (1<<bus->HLockGeneric)) : reqlista7deny) // check if something can be granted bus
    {
        new = now+DSClkSys(1, sys->AGB);
    }
    else if (!bus->FIFOEmpty) // if something is progressing through the pipeline just wait for it's time
    {
        new = now+DSClkSys(1, sys->AGB);
        //bus->LockSched = false;
        //new = bus->PipeExitTs[bus->FIFODrainPtr]
    }
    else
    {
        bus->LockSched = false;
        return; // nothing to do; ahb go nini
    }

    Sched_AddEvent(sys, new, Evt_Bus7Comp);
}

void AHB_SchedReq(Console* sys, const BusReq* req, const timestamp now)
{
    AHBImpl* ahb = &sys->AHB9;

    if (ahb->RequestList & ((typeof(ahb->RequestList))1 << req->Man) || Sched_CheckEventScheduled(sys, Evt_AHBReq_DMA + req->Man))
    {
        Sched_AddEvent(sys, now, Evt_DebugBreak);
        LogPrint(LOG_ALWAYS, "BUS REQ OVERWRITE!!!!! %"PRIu8" %i %i\n", req->Man, req->CB, ahb->Requests[req->Man].CB);
    }
    ahb->Requests[req->Man] = *req;

    Sched_AddEvent(sys, now+DSClk33(1), Evt_AHBReq_DMA + req->Man);
}

void AHB_RaiseReq(Console* sys, const Bus9_Managers man, const timestamp now)
{
    AHBImpl* ahb = &sys->AHB9;

    ahb->RequestList |= ((typeof(ahb->RequestList))1 << man);

    if (!ahb->LockSched)
    {
        ahb->LockSched = true;
        Sched_AddEventIfEarlier(sys, now, Evt_AHB9);
    }
}

void AHB_FinishTransfer(Console* sys, const u32 rdata, const bool read, const timestamp end)
{
    if (read) sys->AHB9.RData = rdata;
    Sched_AddEvent(sys, end+DSClk33(1), Evt_AHB9);
}

// ahb steps once every HREADY (when the memory accessed completes its transaction)
void AHB_Step(Console* sys, timestamp now)
{
    AHBImpl* ahb = &sys->AHB9;

    // completion of prior data stage
    switch(ahb->Data.CB)
    {
    case CB9_BIU9InstrNormal ... CB9_BIU9Idle: A946_BIUCompPost(&sys->A946ES, now, ahb->RData, ahb->Data.CB); break;
    case CB9_DMA: DMA9_DataCB(sys, &ahb->Data, ahb->RData, now); break;
    default: break;
    }

    // completion of control stage
    switch(ahb->Control.CB)
    {
    case CB9_BIU9InstrNormal ... CB9_BIU9Idle: break;
    case CB9_DMA: DMA9_SubmitControl(sys, &ahb->Control, now); break;
    default: break;
    }
    if (ahb->Data.Man9 != ahb->Control.Man9) Bus9_KillBursts(sys, now); // this is kinda sorta a hack?
    ahb->Data = ahb->Control;

    bool needResched = false;
    // begin next data stage
    switch(ahb->Data.Type)
    {
    case HTRANS_IDLE: Bus9_Idle(sys, now); needResched = true; break;
    case HTRANS_BUSY: Bus9_Busy(sys, now); needResched = true; break;
    case HTRANS_NONSEQ: Bus9_KillBursts(sys, now); [[fallthrough]];
    case HTRANS_SEQ:
    {
        if (ahb->Data.Write)
            Bus9_Write(sys, &ahb->Data, now);
        else
            Bus9_Read(sys, &ahb->Data, now);
        break;
    }
    }

    redo:
    if (ahb->RequestList)
    {
        Bus9_Managers manager;
        // arbitration
        if (ahb->HLock == MAN_NONE) // not locked
        {
            manager = stdc_trailing_zeros(ahb->RequestList);
        }
        else
        {
            manager = ahb->HLock; // locked, manager cannot be changed

            if (!(ahb->RequestList & (1<<manager))) // make sure it's actually trying to do a transfer
            {
                // assume its holding lock with idle transfers
                ahb->Control = (BusReq) {
                    .Lock = true,
                    .Man9 = ahb->HLock,
                    .Type = HTRANS_IDLE,
                };

                goto reqSkip;
            }
        }

        ahb->RequestList &= ~(1<<manager); // clear req list

        ahb->Control = ahb->Requests[manager];
        switch(ahb->Control.CB)
        {
        case CB9_BIU9InstrNormal ... CB9_BIU9Idle: A946_BIUSubmPost(&sys->A946ES, now); break;
        case CB9_DMA: if (DMA9_GrantCB(sys, now)) goto redo; break;
        default: break;
        }
        // update lock flag
        ahb->HLock = ((ahb->Requests[manager].Lock) ? manager : MAN_NONE);
    }
    else // nobody's home
    {
        // report default manager or whoever's holding lock.
        ahb->Control = (BusReq) {
            .Lock = ahb->HLock != MAN_NONE,
            .Man9 = ahb->HLock, // TODO: i suspect default manager can be the arm9 on dsi w/ scfg clock bit 0 set
            .Type = HTRANS_IDLE,
        };
    }
    reqSkip:

    // check if manual reschedule is needed
    if (needResched)
    {
        if ((ahb->Data.Man != MAN_NONE) || (ahb->Control.Man != MAN_NONE) || ahb->RequestList)
            Sched_AddEvent(sys, now+DSClk33(1), Evt_AHB9);
        else // assume endless 0 wait idle cycles; put bus to 'sleep' to save on performance; allow any new request to restart the bus loop.
            ahb->LockSched = false;
    }
}
