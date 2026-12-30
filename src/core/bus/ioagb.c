#include "core/console.h"
#include "core/video/video.h"
#include "core/io/agbsound.h"


void IOAGB_Read(Console* sys, const u32 addr, const timestamp now)
{
    u32 rdata = sys->Bus7.DataBus;
    switch(addr & 0xFF'FF'FC)
    {
    // video A
    case 0x00'00'00: // dispcnt
    case 0x00'00'08
     ... 0x00'00'5C: // ppu/lcd block
        PPU_IORead(&sys->PPU_A, &rdata, addr);  break;

    case 0x00'00'04: rdata = (sys->VCountAGB << 16) | sys->DispStatRO7.Raw | sys->DispStatRW7.Raw; break;

    case 0x00'00'60
     ... 0x00'00'AC: // sound block
        AGBSound_IORead(sys, addr, &rdata); break;


    case 0x00'00'B8: rdata = (sys->DMA7[DMA7_NormalBase+0].CR.Raw & 0xFFFF0000); break;
    case 0x00'00'C4: rdata = (sys->DMA7[DMA7_NormalBase+1].CR.Raw & 0xFFFF0000); break;
    case 0x00'00'D0: rdata = (sys->DMA7[DMA7_NormalBase+2].CR.Raw & 0xFFFF0000); break;
    case 0x00'00'DC: rdata = (sys->DMA7[DMA7_NormalBase+3].CR.Raw & 0xFFFF0000); break;

    case 0x00'01'00 ... 0x00'01'0C: rdata = Timer_IOReadHandler(sys, now, addr, false); break;

    case 0x00'01'30:
        if (Console_TestIfPollingNeeded(sys, now))
        {
            Sched_AddEvent(sys, now, Evt_PollInput);
            Sched_AddEvent(sys, now, Evt_IO7); // resolves last due to scheduler priority
            return;
        }
        else rdata = sys->InputMain | (sys->InputIRQ[0].Raw << 16);
        break;

    case 0x00'01'34: rdata = sys->RCR; break;

    case 0x00'02'00: rdata = sys->IE7 | (sys->IF7 << 16); break;

    case 0x00'02'04: rdata = sys->ExtMemCR_AGB.Raw; break;

    case 0x00'02'08: rdata = sys->IME7; break;


    case 0x00'03'00: rdata = sys->PostFlag; break;

    default:
        LogPrint(LOG_ARM7 | LOG_UNIMP | LOG_IO, "UNIMPLEMENTED IOAGB READ: %08"PRIX32" @ %08"PRIX32"\n", addr, sys->A7TDMI.ARM.PC);
        break;
    }
    LogPrint(LOG_IOALL|LOG_ARM7, "IOAGB READ: ADDR:%08X RDATA:%08X\n", addr, rdata);

    Bus7_FinishTransfer(sys, rdata, true, now);
}

void IOAGB_Write(Console* sys, const u32 addr, timestamp now, const u32 wrdata, const u32 mask)
{
    switch(addr & 0xFF'FF'FC)
    {
    case 0x00'00'00:
    case 0x00'00'08 ... 0x00'00'5C: // ppu/lcd block
        PPU_Sync(sys, now);
        PPU_IOWrite(&sys->PPU_A, addr, wrdata, mask, false, true, true);
        break;

    case 0x00'00'04:
        MaskedWrite(sys->DispStatRW7.Raw, wrdata, mask & 0xFF38);
        // handle vcount match updates
        u16 oldtarget = sys->TargetVCount7;
        sys->TargetVCount7 = sys->DispStatRW7.VCountLSB;
        if (oldtarget != sys->TargetVCount7) Sched_AddEvent(sys, now+DSClk16(1), Evt_UpdateVMatchAGB);
        break;

    case 0x00'00'60
     ... 0x00'00'AC: // sound block
        AGBSound_IOWrite(sys, addr, wrdata, mask, now); break;

    case 0x00'00'B0 ... 0x00'00'DC: DMA7_IOWriteHandler(sys, now, &sys->DMA7[DMA7_NormalBase], addr, wrdata, mask); break;

    case 0x00'01'00 ... 0x00'01'0C: Timer_IOWriteHandler(sys, now, addr, wrdata, mask, false); break;

    case 0x00'01'30:
        if (mask & 0xFFFF0000) Console_WriteInputIRQ(sys, wrdata>>16, mask>>16, now, false);
        break;

    case 0x00'01'34: MaskedWrite(sys->RCR, wrdata, mask & 0x83); break;


    case 0x00'02'00:
        MaskedWrite(sys->IE7, wrdata, mask & 0x1FFF);
        IF7_Clear(sys, (wrdata & mask) >> 16, now);
        //Sched_AddEvent(sys, now+DSClk16(1), Evt_UpdateIRQ7); called by IF7_Clear
        break;

    case 0x00'02'04:
        bool pftch = sys->ExtMemCR_AGB.PakPrefetcher;
        MaskedWrite(sys->ExtMemCR_AGB.Raw, wrdata, mask&0x6FFF);
        if (pftch && !sys->ExtMemCR_AGB.PakPrefetcher) // turn prefetcher off
            GamePakROMPrefetcher_Kill(sys);
        break;

    case 0x00'02'08:
        MaskedWrite(sys->IME7, wrdata, mask & 1);
        Sched_AddEvent(sys, now+DSClk16(3), Evt_UpdateIRQ7);
        break;

    case 0x00'03'00:
        if (sys->Bios7ProtCur < 0x4000) // can only be written from bios. for... some reason?
        {
            if (mask & 0x1) sys->PostFlag |= wrdata & 0x1;
            if (mask & 0xFF00) // wait control
            {
                switch((wrdata >> 15) & 0x1)
                {
                case 0: // halt; stop clocking arm7tdmi until IE & IF
                    // checkme: can keypad wake it instantly without its irq enabled in keycnt?
                    if (!Console_CheckARM7Wake(sys)) // checkme: might still halt for a little?
                        sys->A7ClkDisable = true;
                    break;
                case 1: // stop/sleep
                    // allgedly this should disable (almost?) every clock in the system?

                    // wakes on IF & IE (checkme?)
                        // keypad irq is able to trigger
                            // keypad can also wake it up regardless of an irq being enabled in the keycnt register; requires keypad irq enabled in IE though.
                        // sio general purpose mode irqs supposedly work too?
                        // game pak irqs work too allegedly?
                        // NOTE: 3DS seems to replace this logic in order to control wake up entirely on arm11 side

                    // gba mode vcount is stopped (tested on 3ds) (...but contradictory evidence was found on agb-001? needs more testing)
                        // unsure how the lcd is driven during this...?
                            // supposedly disabled by an external signal somehow...?
                            // ags it seemed to pause sending anything to the lcd resulting in the screen gradually whiting out
                            // seems like the lcd just isn'd driven any more?
                            // not sure how that works with nds mode, since the lcd is seemingly driven entirely independently of gba mode?
                        // gbatek says the video needs to be disabled before or else "video just freezes, but still keeps consuming battery power"
                        // i dont know what that means

                    // sound is stopped
                        // not sure if this stops channels (probably)
                        // and/or pwm output (probably)
                        // at the very least some software doesn't stop sound before going to bed, so this is needed

                    if (!Console_CheckARM7Wake(sys)) // checkme: might still halt for a little?
                        Sched_AddEvent(sys, now, Evt_StartSleep);
                    break;
                }
            }
        }
        break;

    case 0x00'03'04: MaskedWrite(sys->PowerCR7.Raw, wrdata, mask & 0x3); break;

    default:
        LogPrint(LOG_ARM7 | LOG_UNIMP | LOG_IO, "UNIMPLEMENTED IOAGB WRITE: %08"PRIX32" %08"PRIX32" %08"PRIX32" @ %08"PRIX32"\n", addr, wrdata, mask, sys->A7TDMI.ARM.PC);
        break;
    }
    LogPrint(LOG_IOALL|LOG_ARM7, "IOAGB WRITE: ADDR:%08X WRDATA:%08X LANES:%08X\n", addr, wrdata, mask);

    Bus7_FinishTransfer(sys, 0, false, now);
}

void IOAGB_Handler(Console* sys, timestamp now)
{
    BusReq* req = &sys->Bus7.ActiveReq;
    const u32 addr = req->Addr;

    if (req->Write) IOAGB_Write(sys, addr, now, req->WrData, MakeWriteMask(addr, req->Size));
    else            IOAGB_Read (sys, addr, now);
}
