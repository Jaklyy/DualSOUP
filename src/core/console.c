#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_filesystem.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/types.h>
#include "console.h"
#include "arm/arm9/arm.h"
#include "arm/shared/arm.h"
#include "io/dma.h"
#include "irq.h"
#include "scheduler.h"
#include "utils.h"
#include "video/3d.h"
#include "video/ppu.h"
#include "video/video.h"
#include "sram/flash.h"


void Console_DebugDump(Console* sys)
{
    printf("Dumping\n");

    FILE* file = fopen("logfcram.bin", "wb");
    fwrite(sys->MainRAM.b8, sizeof(sys->MainRAM), 1, file);
    fclose(file);

    file = fopen("logdtcm.bin", "wb");
    fwrite(sys->A946ES.DTCM.b8, sizeof(sys->A946ES.DTCM.b8), 1, file);
    fclose(file);

    file = fopen("logitcm.bin", "wb");
    fwrite(sys->A946ES.ITCM.b8, sizeof(sys->A946ES.ITCM.b8), 1, file);
    fclose(file);

    file = fopen("logswram.bin", "wb");
    fwrite(sys->SharedWRAM.b8, sizeof(sys->SharedWRAM.b8), 1, file);
    fclose(file);

    file = fopen("log7wram.bin", "wb");
    fwrite(sys->ARM7WRAM.b8, sizeof(sys->ARM7WRAM.b8), 1, file);
    fclose(file);

    printf("Done.\n");
}

void Console_DebugLog(Console* sys)
{
#if 0
    printf("%i %i\n", sys->A946ES.BIU.WBuffer.Empty, sys->A946ES.BIU.WBuffer.Full);
#elif 1
    A946_Log(&sys->A946ES);
    A946_DumpMPU(&sys->A946ES);
    A7TDMI_Log(&sys->A7TDMI);
    Sched_Log(sys);
    printf("fcram: %i %i\n", sys->BusMR.CurReq, sys->BusMR.Locked);
    Console_DebugDump(sys);
//#elif 0
#elif 0
    for (int i = 0; i < 16; i++)
    {
        printf("channel %i: dmacr:%08X dmats:%08lX dmasa:%08X dmaln%08X dmamd%i\nchraw: %08X cen:%i cfm:%i crm:%i chln%i chlp%i chpr:%08X chmx:%08lX\ntimercr:%06X fifd:%i fiff:%i fifs:%i\n", i, \
        sys->DMA7.Channels[i].CR.Raw, sys->DMA7.ChannelTimestamps[i], sys->DMA7.Channels[i].Latched_SrcAddr, sys->DMA7.Channels[i].Latched_NumWords, sys->DMA7.Channels[i].CurrentMode, \
        sys->SoundChannels[i].CR.Raw, sys->SoundChannels[i].CR.Enable, sys->SoundChannels[i].CR.Format, sys->SoundChannels[i].CR.RepeatMode, sys->SoundChannels[i].SoundLen, sys->SoundChannels[i].LoopOffs, \
        sys->SoundChannels[i].Prog, sys->SoundChannels[i].SampleMax, \
        sys->Timers7[i+4].Regs, sys->SoundChannels[i].FIFO_DrainPtr, sys->SoundChannels[i].FIFO_FillPtr, sys->SoundChannels[i].FIFO_Bytes);
    }
    printf("dma cur: %08X\n", sys->DMA7.CurMask);
#elif 0
    bool seq = false;
    printf("dumping\n");
    {
        FILE* file = fopen("log7.bin", "wb");
        for (int i = 0x02000000; i < 0x08000000; i+=4)
        {
            u32 buf = AHB7_Read(sys, NULL, i, HSIZE_32, false, false, &seq, false, 0);
            fwrite(&buf, 4, 1, file);
        }
        fclose(file);
    }
    {
        FILE* file = fopen("log9dt.bin", "wb");
        fwrite(sys->ARM9.DTCM.b8, A946_DTCMSize, 1, file);
        fclose(file);
    }
    {
        FILE* file = fopen("log9it.bin", "wb");
        fwrite(sys->ARM9.ITCM.b8, A946_ITCMSize, 1, file);
        fclose(file);
    }
    {
        FILE* file = fopen("log9.bin", "wb");
        for (int i = 0x02000000; i < 0x08000000; i+=4)
        {
            u32 buf = AHB9_Read(sys, NULL, i, HSIZE_32, false, false, &seq, false);
            fwrite(&buf, 4, 1, file);
        }
        fclose(file);
    }
    printf("done\n");
    while (SDL_GetGamepadButton(sys->Pad, SDL_GAMEPAD_BUTTON_LEFT_STICK));
#endif
}

bool Console_ReadFile(u8* buf, const char* path, const size_t num, const char* name)
{
    SDL_IOStream* file;
    if ((file = SDL_IOFromFile(path, "rb")))
    {
        if (SDL_ReadIO(file, buf, num) == num)
        {
            SDL_CloseIO(file);
            return true;
        }
        else
        {
            SDL_CloseIO(file);
            printf("%s File Read Error: idk ask jakly to actually add the proper diagnostics, but ig it couldn't read the full file\n", name);
        }
    }
    else
    {
        printf("%s File Open Error: %s\n", name, SDL_GetError());
    }
    return false;
}

void Console_SaveFiles(Console* sys, bool force)
{
    char* const cardSram = sys->GameCard.SavFolder;
    char* const pakSram = sys->GamePak.SavFolder;
    char* const wifiNvram = sys->WiFiNVRAMFolder;
    if (cardSram && cardSram[0] != '\0')
    {
        u8* buf;
        u64 size;
        if (GameCardSPI_FlushToDisk(&sys->GameCard, &buf, &size, force))
        {
            char path[strlen(cardSram)+sizeof(DSSavFile)];
            strcpy(path, cardSram);
            strcat(path, DSSavFile);
            SDL_SaveFile(path, buf, size);
            printf("Card SRAM Flushed\n");
        }
    }

    if (pakSram && pakSram[0] != '\0')
    {
        {
            u8* buf;
            u64 size;
            if (GamePakSRAM_FlushToDisk(&sys->GamePak, &buf, &size, force))
            {
                char path[strlen(pakSram)+sizeof(DSSavFile)];
                strcpy(path, pakSram);
                strcat(path, DSSavFile);
                SDL_SaveFile(path, buf, size);
                printf("Pak SRAM Flushed\n");
            }
        }
        {
            u64* buf;
            u64 size;
            if (GamePakEEPROM_FlushToDisk(&sys->GamePak, &buf, &size, force))
            {
                char path[strlen(pakSram)+sizeof(DSEepromFile)];
                strcpy(path, pakSram);
                strcat(path, DSEepromFile);
                SDL_SaveFile(path, buf, size);
                printf("Pak EEPROM Flushed\n");
            }
        }
    }

    if (wifiNvram && wifiNvram[0] != '\0')
    {
        u8* buf;
        u64 size;
        if (Flash_FlushToDisk(&sys->Firmware, &buf, &size, force))
        {
            char path[strlen(wifiNvram)+sizeof(ConsoleWiFiNvram)];
            strcpy(path, wifiNvram);
            strcat(path, ConsoleWiFiNvram);
            SDL_SaveFile(path, buf, size);
            printf("Firmware Flushed\n");
        }
    }
}


void Console_Cleanup(Console* sys, bool full)
{
    if (sys == nullptr) return;

    Console_SaveFiles(sys, true);

    SDL_free(sys->WiFiNVRAMFolder);

    // these dont need to be re-init actually?
#ifndef SINGLETHREADRASTER
    // todo: detach threads instead?
    // todo: obliterate threads without asking politely instead?
    sys->KillSWRen = true;
    sys->SWRenStart = true;
    sys->SWRenTarget = timestamp_max;
    SDL_WaitThread(sys->SWRenThread, NULL); 
    sys->RenderedLines = 255;
    sys->KillPPUs = true;
    sys->PPUStart = true;
    sys->PPUTarget = timestamp_max;
    SDL_WaitThread(sys->PPUAThread, NULL);
    SDL_WaitThread(sys->PPUBThread, NULL);
#endif
    // i tried reusing these and it hung, so i gave up, because it probably doesn't matter
    SDL_UnlockMutex(sys->FrameBufferMutex[sys->BackBuf]); // freeing a locked mutex is apparently undefined behavior, neat
    SDL_DestroyMutex(sys->FrameBufferMutex[0]);
    SDL_DestroyMutex(sys->FrameBufferMutex[1]);

    // flash and gamecards need to be recreated from scratch in case we're booting a new game/system
    Flash_Cleanup(&sys->Firmware);
    GameCard_Cleanup(&sys->GameCard);
    GamePak_Cleanup(&sys->GamePak);

    if (full) SDL_aligned_free(sys);
}

// TODO: this function probably shouldn't manage memory on its own?
// TODO: this function is a complete mess. it NEEDS to be restructured heavily at some point.
Console* Console_Init(Console* sys, CoreCfg* cfg, void* aud)
{
    int cleanup = 0;
    if (sys == nullptr)
    {
        // fresh init, allocate everything

        // use SDL function for this because windows SUCKS
        if ((sys = SDL_aligned_alloc(alignof(Console), sizeof(Console))) == NULL)
        {
            LogPrint(LOG_ALWAYS, "FATAL: Memory allocation failed.\n");
            goto fail;
        }
        cleanup++;
    }
    else
    {
        Console_Cleanup(sys, false);
        // reusing an allocated struct, cleanup internal variables
        cleanup++;
    }

    // wipe entire emulator state
    memset(sys, 0, sizeof(*sys));

    if ((sys->FrameBufferMutex[0] = SDL_CreateMutex()) == NULL)
    {
        LogPrint(LOG_ALWAYS, "FATAL: Mutex init failed. %s\n", SDL_GetError());
        goto fail;
    }
    cleanup++;
    if ((sys->FrameBufferMutex[1] = SDL_CreateMutex()) == NULL)
    {
        LogPrint(LOG_ALWAYS, "FATAL: Mutex init failed. %s\n", SDL_GetError());
        goto fail;
    }
    cleanup++;

#ifndef SINGLETHREADRASTER
    if ((sys->PPUAThread = SDL_CreateThread(PPUA_MainLoop, "SOUP_PPUA", sys)) == NULL)
    {
        LogPrint(LOG_ALWAYS, "FATAL: PPUA Thread creation failed. %s\n", SDL_GetError());
        goto fail;
    }
    cleanup++;
    if ((sys->PPUBThread = SDL_CreateThread(PPUB_MainLoop, "SOUP_PPUB", sys)) == NULL)
    {
        LogPrint(LOG_ALWAYS, "FATAL: PPUB Thread creation failed. %s\n", SDL_GetError());
        goto fail;
    }
    cleanup++;
    if ((sys->SWRenThread = SDL_CreateThread(SWRen_MainLoop, "SOUP_GPUR", sys)) == NULL)
    {
        LogPrint(LOG_ALWAYS, "FATAL: 3D Rasterizer Thread creation failed. %s\n", SDL_GetError());
        goto fail;
    }
    cleanup++;
#else
    cleanup+=3;
#endif

    sys->SysCfg = cfg->SysCfg;
    sys->Aud = aud;

    if (!Console_ReadFile(sys->NTRBios9.b8, cfg->NTR.Bios9, NTRBios9_Size, "DS ARM9 Bios")) goto fail;
    if (!Console_ReadFile(sys->NTRBios7.b8, cfg->NTR.Bios7, NTRBios7_Size, "DS ARM7 Bios")) goto fail;
    Console_ReadFile(sys->AGBBios.b8, cfg->AGB.Bios7, AGBBios_Size, "GBA Bios");

    size_t nvramsize;
    switch(sys->SysCfg.WiFiNVRAMSize)
    {
        //case WiFiNVRAM_4KiB: nvramsize = KiB(4); break; TODO: dumpers typically overdump these as 128KiB(?) The address space is also still 128 KiB, its just most of it is unmapped iirc.
        case WiFiNVRAM_128KiB: nvramsize = KiB(128); break;
        default: LogPrint(LOG_ALWAYS, "UNHANDLED ENUM FOR WIFI NVRAM SIZE DURING CORE INIT!!!\n"); [[fallthrough]];
        case WiFiNVRAM_256KiB: nvramsize = KiB(256); break;
        case WiFiNVRAM_512KiB: nvramsize = KiB(512); break;
    }
    u8* nvram;
    if ((nvram = malloc(nvramsize)) == NULL)
    {
        LogPrint(LOG_ALWAYS, "FATAL: Failed to allocate memory for firmware nvram\n");
        goto fail;
    }
    cleanup++;
    {
        sys->WiFiNVRAMFolder = cfg->FolderPath;
        char nvrampath[strlen(sys->WiFiNVRAMFolder)+sizeof(ConsoleWiFiNvram)];
        strcpy(nvrampath, sys->WiFiNVRAMFolder);
        strcat(nvrampath, ConsoleWiFiNvram);
        if (!Console_ReadFile(nvram, nvrampath, nvramsize, "DS Firmware")) goto fail;
    }
    Flash_Init(&sys->Firmware, nvram, nvramsize, true, 0x010101);

    if (!GameCard_Init(&sys->GameCard, &cfg->NTR.GameCard, sys->NTRBios7.b8)) goto fail;
    cleanup++;

    if (!GamePak_Init(&sys->GamePak, &cfg->AGB.GamePak)) goto fail;
    cleanup++;

    SDL_LockMutex(sys->FrameBufferMutex[sys->BackBuf]);

    // init variables

    A946_Init(&sys->A946ES, sys);
    A7TDMI_Init(&sys->A7TDMI, sys);

    DMA_Init(sys);

    IPC_FIFOInit(&sys->IPCFIFO7);
    IPC_FIFOInit(&sys->IPCFIFO9);

    PMIC_Init(sys);

    sys->GX3D.Status.FIFOHalfEmpty = true;
    sys->GX3D.Status.FIFOEmpty = true;
    sys->GX3D.BufferFree = true;

    sys->GX3D.GXPolyRAM = sys->GX3D.PolyRAMA;
    sys->GX3D.RenderPolyRAM = sys->GX3D.PolyRAMB;
    sys->GX3D.GXVtxRAM = sys->GX3D.VtxRAMA;
    sys->GX3D.RenderVtxRAM = sys->GX3D.VtxRAMB;
    sys->GX3D.TmpVertex.W = 1<<12;
    // checkme?
    sys->GX3D.PositionMatrix = IdentityMatrix;
    sys->GX3D.VectorMatrix = IdentityMatrix;
    sys->GX3D.ProjectionMatrix = IdentityMatrix;
    sys->GX3D.TextureMatrix = IdentityMatrix;

    AHB_Reset(&sys->AHB9);
    Bus7_Reset(&sys->Bus7);
    MainRAM_Init(sys, cfg->SysCfg.NTRFCRAM);

    RTC_Init(&sys->RTC);

    WiFi_Init(sys);

#ifdef DUMPAUDIO
    sys->log = fopen("audioout.bin", "wb");
#endif

    // run power on/reset logic
    Console_Reset(sys, 0);

    return sys;

    fail:
    int dummy;
    switch (cleanup)
    {
        default: LogPrint(LOG_ALWAYS, "UNHANDLED CLEANUP SWITCH\n"); [[fallthrough]];
        case 9: GamePak_Cleanup(&sys->GamePak); [[fallthrough]];
        case 8: GameCard_Cleanup(&sys->GameCard); [[fallthrough]];
        case 7: Flash_Cleanup(&sys->Firmware); [[fallthrough]];
#ifndef SINGLETHREADRASTER
        case 6:
        sys->KillSWRen = true;
        sys->SWRenStart = true;
        sys->SWRenTarget = timestamp_max;
        SDL_WaitThread(sys->SWRenThread, &dummy); // todo: detach thread instead?
        [[fallthrough]];
        case 5:
        sys->RenderedLines = 255;
        sys->KillPPUs = true;
        sys->PPUStart = true;
        sys->PPUTarget = timestamp_max;
        SDL_WaitThread(sys->PPUAThread, &dummy); // todo: detach thread instead?
        [[fallthrough]];
        case 4:
        sys->RenderedLines = 255;
        sys->KillPPUs = true;
        sys->PPUStart = true;
        sys->PPUTarget = timestamp_max;
        SDL_WaitThread(sys->PPUBThread, &dummy); // todo: detach thread instead?
        [[fallthrough]];
#else
        case 4 ... 6: [[fallthrough]]; // unimplemented
#endif
        case 3: SDL_DestroyMutex(sys->FrameBufferMutex[1]); [[fallthrough]];
        case 2: SDL_DestroyMutex(sys->FrameBufferMutex[0]); [[fallthrough]];
        case 1: SDL_aligned_free(sys); [[fallthrough]];
        case 0: return nullptr;
    }
}

void Console_DirectBoot(Console* sys)
{
    u32 arm9_romoffs = sys->GameCard.ROM[0x20/4];
    u32 arm9_entryaddr = sys->GameCard.ROM[0x24/4];
    u32 arm9_ramaddr = sys->GameCard.ROM[0x28/4];
    u32 arm9_romsize = sys->GameCard.ROM[0x2C/4];

    u32 arm7_romoffs = sys->GameCard.ROM[0x30/4];
    u32 arm7_entryaddr = sys->GameCard.ROM[0x34/4];
    u32 arm7_ramaddr = sys->GameCard.ROM[0x38/4];
    u32 arm7_romsize = sys->GameCard.ROM[0x3C/4];

    if (((arm9_romoffs + arm9_romsize) > sys->GameCard.RomSize)
     || ((arm7_romoffs + arm7_romsize) > sys->GameCard.RomSize))
    {
        LogPrint(LOG_ALWAYS, "ROM CONTAINS INVALID A9/A7 PROGRAMS\n");
        return;
    }

    // wram should probably be enabled...?
    sys->WRAMCR = 3;
    sys->PostFlag = true;
    sys->Bios7Prot = 0x1204;
    sys->PowerCR9.Raw = 0x820F;

    sys->GameCard.Mode = Key2;

    // set main ram bits to be enabled
    sys->ExtMemCR_Shared.MRSomething1 = true;
    sys->ExtMemCR_Shared.MRSomething2 = true;
    sys->ExtMemCR_Shared.MRA7Priority = true; // ARM7
    sys->ExtMemCR_Shared.GBAPakA7Access = true;
    sys->ExtMemCR_Shared.NDSCardA7Access = true;

    ARM_SetMode((ARM*)&sys->A946ES, ARMMode_SYS);
    ARM_SetMode((ARM*)&sys->A7TDMI, ARMMode_SYS);
    sys->A946ES.ARM.SP = 0x03002F7C;
    sys->A946ES.ARM.IRQ_Bank.R[0] = 0x03003F80;
    sys->A946ES.ARM.SVC_Bank.R[0] = 0x03003FC0;
    sys->A7TDMI.ARM.SP = 0x0380FD80;
    sys->A7TDMI.ARM.IRQ_Bank.R[0] = 0x0380FF80;
    sys->A7TDMI.ARM.SVC_Bank.R[0] = 0x0380FFC0;

    sys->A946ES.ARM.R12 = arm9_entryaddr;
    sys->A946ES.ARM.R14 = arm9_entryaddr;
    sys->A7TDMI.ARM.R12 = arm7_entryaddr;
    sys->A7TDMI.ARM.R14 = arm7_entryaddr;

    const u32 mrmask = (MainRAM_Size-1) & (sys->BusMR.AddrSubmMask);
    // load arm9 rom
    for (u32 i = 0; i < arm9_romsize; i+=4)
    {
        u32 addr = arm9_ramaddr+i;
        u32 romaddr = arm9_romoffs+i;
        if ((addr & 0xFF000000) == 0x02000000)
        {
            sys->MainRAM.b32[(addr & mrmask)/4] = sys->GameCard.ROM[(romaddr & (sys->GameCard.RomSize-1))/4];
        }
    }

    // load arm7 rom
    for (u32 i = 0; i < arm7_romsize; i+=4)
    {
        u32 addr = arm7_ramaddr+i;
        u32 romaddr = arm7_romoffs+i;
        if ((addr & 0xFF000000) == 0x02000000)
        {
            sys->MainRAM.b32[(addr & mrmask)/4] = sys->GameCard.ROM[(romaddr & (sys->GameCard.RomSize-1))/4];
        }
        else if ((addr & 0xFF800000) == 0x03000000) // assume its always fully mapped to arm7
        {
            sys->SharedWRAM.b32[(addr & (SharedWRAM_Size-1))/4] = sys->GameCard.ROM[(romaddr & (sys->GameCard.RomSize-1))/4];
        }
        else if ((addr & 0xFF800000) == 0x03800000)
        {
            sys->ARM7WRAM.b32[(addr & (ARM7WRAM_Size-1))/4] = sys->GameCard.ROM[(romaddr & (sys->GameCard.RomSize-1))/4];
        }
    }

    sys->A946ES.CP15.CR.DTCMEnable = true;
    sys->A946ES.CP15.DTCMCR.Raw = 0x0300000A;
    A946_ConfigureDTCM(&sys->A946ES);

    // load header
    memcpy(&sys->MainRAM.b8[0x27FFE00 & mrmask], sys->GameCard.ROM, 0x170);
    // "load" chipid
    sys->MainRAM.b32[(0x27FF800 & mrmask)/4] = 0x010101C2;
    sys->MainRAM.b32[(0x27FF804 & mrmask)/4] = 0x010101C2;
    sys->MainRAM.b32[(0x27FFC00 & mrmask)/4] = 0x010101C2;
    sys->MainRAM.b32[(0x27FFC04 & mrmask)/4] = 0x010101C2;

    // header checksum
    memcpy(&sys->MainRAM.b8[0x27FF808 & mrmask], (void*)(((intptr_t)&(sys->GameCard.ROM[0x15E/4]))+2), 2);

    memcpy(&sys->MainRAM.b8[0x27FFC08 & mrmask], (void*)(((intptr_t)&sys->GameCard.ROM[0x15E/4])+2), 2);

    // secure area checksum
    memcpy(&sys->MainRAM.b8[0x27FF80A & mrmask], &sys->GameCard.ROM[0x6C/4], 2);

    memcpy(&sys->MainRAM.b8[0x27FFC0A & mrmask], &sys->GameCard.ROM[0x6C/4], 2);

    // idk
    sys->MainRAM.b16[(0x27FF850 & mrmask)/2] = 0x5835;
    sys->MainRAM.b16[(0x27FFC10 & mrmask)/2] = 0x5835;
    sys->MainRAM.b16[(0x27FFC30 & mrmask)/2] = 0xFFFF;
    sys->MainRAM.b16[(0x27FFC40 & mrmask)/2] = 0x0001;

    u16 usersettings = (sys->Firmware.RAM[0x20] | (sys->Firmware.RAM[0x21] << 8))*8;

    sys->MainRAM.b32[((0x27FF864) & mrmask)/4] = 0;
    sys->MainRAM.b32[((0x27FF868) & mrmask)/4] = usersettings;

    sys->MainRAM.b16[((0x27FF874) & mrmask)/2] = (sys->Firmware.RAM[0x26] | (sys->Firmware.RAM[0x27] << 8));

    sys->MainRAM.b16[((0x27FF876) & mrmask)/2] = (sys->Firmware.RAM[4] | (sys->Firmware.RAM[5] << 8));

    for (int i = 0; i < 0x70; i++)
        sys->MainRAM.b8[((0x27FFC80 + i) & mrmask)] = sys->Firmware.RAM[usersettings+i];

    A9ES_SetPC(&sys->A946ES, arm9_entryaddr);
    A7TDMI_SetPC(&sys->A7TDMI, arm7_entryaddr);
    // hack
    memset(&sys->Bus7, 0, sizeof(sys->Bus7));
    Bus7_Reset(&sys->Bus7);
    A7TDMI_InstrRead(&sys->A7TDMI, 0);
    sys->DirectBoot = true;
}

void Console_Reset(Console* sys, timestamp now)
{
    Sched_Reset(&sys->Sched);
    Sched_Reset(&sys->SleepSched);

    GamePakBus_Reset(sys);

    AHB_Reset(&sys->AHB9);
    Bus7_Reset(&sys->Bus7);
    A946_Reset(&sys->A946ES, false /*unverified I guess?*/, true);
    A7TDMI_Reset(&sys->A7TDMI);

    // TODO: are these always running?
    Sched_AddEvent(sys, now, Evt_MixAudio);
    Sched_AddEvent(sys, now, Evt_Scanline);

    sys->AudioFreqDirty = true;

    // todo: move into actual reset handlers
    A9ES_InstrGo(&sys->A946ES, false);
    Sched_AddEvent(sys, now, Evt_ARM9);

    A7TDMI_InstrRead(&sys->A7TDMI, now+DSClkSys(3, false));
    // TODO: reset dma?
}

void Console_ResetAGB(Console* sys, timestamp now)
{
    // TMP HACK: align to the maximum possible timer divider
    // attempt to work around a hang (race condition?) in the mgba suite
    //now = DSClkAlignSys(now, true);
    now += (1<<12)-1;
    now &= ~((1<<12)-1);
    Sched_Reset(&sys->Sched);
    Sched_Reset(&sys->SleepSched);

    // TODO: are these always running?
    Sched_AddEvent(sys, now, Evt_MixAudio);
    //Sched_AddEvent(sys, now, Evt_Scanline); // TODO: NDS VCount should probably still be running?
    Sched_AddEvent(sys, now, Evt_AGBScanline);

    sys->AudioFreqDirty = true;

    Sched_AddEvent(sys, (now + GB_DIVAPUTICK(1)) & ~(GB_DIVAPUTICK(1)-1), Evt_CGBSndAPUDIV);

    for (int i = 0; i < 4; i++)
        CGBSnd_KillChannel(sys, i);

    sys->PPUStart = false;
    sys->PPUTarget = timestamp_max; // pretend this is a good solution.

    sys->AGB = true;
    sys->IME7 = false;
    sys->A7ClkDisable = false;
    sys->PostFlag = false;
    sys->IE7 = 0;
    sys->IF7 = 0;
    sys->IF7Persist = 0;
    sys->DispStatRW7.Raw = 0;
    memset(sys->Timers7, 0, sizeof(sys->Timers7)); // TODO
    sys->PowerCR9.LCDPower = true;
    sys->PowerCR9.PPUAPower = true;
    sys->PowerCR9.GPURasterizerPower = false;
    sys->PowerCR9.GPUGeometryPower = false;
    sys->PowerCR9.PPUBPower = false; // checkme: ppu a not b?
    // LCD select from nds mode is used.
    sys->PowerCR7.AudioPower = true;
    sys->PowerCR7.WifiPower = false;

    memset(&sys->PPU_A, 0, sizeof(sys->PPU_A)); // idk

    sys->Bios7Prot = 0;

    // note: PMIC state seems largely untouched

    GamePakBus_Reset(sys);

    memset(&sys->BusMR, 0, sizeof(sys->BusMR)); // probably prevents something from breaking

    Bus7_Reset(&sys->Bus7);

    // hacky
    memset(sys->DMA7, 0, sizeof(sys->DMA7));
    DMA_Init(sys);

    A7TDMI_Reset(&sys->A7TDMI);
    sys->A7TDMI.Clk16 = true;
    A7TDMI_InstrRead(&sys->A7TDMI, now+DSClkSys(3, true));
}

void IRQ9_Raise(Console* sys, const timestamp now)
{
    sys->A946ES.ARM.InterruptRequest = sys->IRQ9_Delay;

    // arm946e-s wakes when interrupt is raised, regardless of cpsr bit
    if (sys->A946ES.ARM.InterruptRequest && sys->A946ES.ARM.WaitForInterrupt)
    {
        sys->A946ES.ARM.WaitForInterrupt = false;
        Sched_AddEvent(sys, now, Evt_ARM9);
    }
}

void IRQ9_Test(Console* sys, const timestamp now)
{
    // test irq condition
    sys->IRQ9_Delay = (sys->IME9 && (sys->IF9 & sys->IE9));

    Sched_AddEvent(sys, now+DSClk33(1), Evt_IRQ9_Raise);
}

void IRQ9_Update(Console* sys, const timestamp now)
{
    sys->IF9 &= sys->IF9_AckDelay | sys->IF9Persist;
    sys->IF9_AckDelay = ~(typeof(sys->IF9_AckDelay))0;

    sys->IE9 = sys->IE9_Delay;
    sys->IME9 = sys->IME9_Delay;

    Sched_AddEvent(sys, now+DSClk33(1), Evt_IRQ9_Test);
}

void IF9_Clear(Console* sys, u32 wrdata, const timestamp now)
{
    sys->IF9_AckDelay = ~wrdata;
    Sched_AddEvent(sys, now+DSClk33(1), Evt_IRQ9_Update);
}

void IF9_Set(Console* sys, const IRQIDs id, const timestamp now)
{
    sys->IF9 |= (u32)1<<id;
    sys->IF9Persist |= ((u32)1<<id) & IRQ9_LevelSens;
    Sched_AddEvent(sys, now+DSClk33(1), Evt_IRQ9_Test);
}

void LevelIRQ9_Stop(Console* sys, const IRQIDs id)
{
    sys->IF9Persist &= ~((u32)1<<id);
}

// arm7 halt and agb stop is implemented by the SoC hardware
// it checks for IE and IF; IME only prevents irqs from signaling the processor
bool Console_CheckARM7Wake(Console* sys)
{
    return (sys->IE7 & sys->IF7);
}

void Console_StartSleep(Console* sys, timestamp now)
{
    // really hacky way to stop most events without making the scheduler any slower
    // save and unschedule paused events in a separate copy of the scheduler.
    for (typeof(Scheduler_Events) i = Evt_Null+1; i < Evt_Invalid; i++)
    {
        // certain events should be allowed to run during sleep/stop mode
        if (i != Evt_DebugBreak && i != Evt_PollInput // internal stuff
         //&& i != Evt_UpdateIRQ9 && i != Evt_UpdateIRQ7 && !((i >= Evt_IRQ9_VBlank) && (i <= Evt_IRQ7_WiFi)) // allow irqs to raise if in progress (checkme?)
         && i != Evt_ConsolePowerOff)
        {
            sys->SleepSched.Prev[i] = sys->Sched.Prev[i];
            if (sys->SleepSched.Prev[i] != Evt_Invalid)
            {
                sys->SleepSched.Times[i] = sys->Sched.Times[i] - now; // preserve offsets
            }
            Sched_RemoveEvent(&sys->Sched, i); // remove event
        }
    }

    // catch these guys up to the point where their clocks get stopped
    PPU_Sync(sys, now);
    SWRen_Sync(sys, now);

    Sched_AddEvent(sys, now, Evt_SleepEndFrame);
    sys->AGBClkDisable = true;
}

void Console_WakeSleep(Console* sys, timestamp now)
{
    for (typeof(Scheduler_Events) i = Evt_Null+1; i < Evt_Invalid; i++)
    {
        if (sys->SleepSched.Prev[i] != Evt_Invalid)
            Sched_AddEvent(sys, sys->SleepSched.Times[i] + now, i); // restore events with their prior offsets from now
    }

    // skip the ppus/3d renderer ahead to catch them up with now; since they're likely several frames behind.
    PPU_Skip(sys, now);
    SWRen_Skip(sys, now);

    Sched_RemoveEvent(&sys->Sched, Evt_SleepEndFrame);
    sys->AGBClkDisable = false;
}

void IRQ7_Raise(Console* sys)
{
    sys->A7TDMI.ARM.InterruptRequest = sys->IRQ7_Delay;
}

void IRQ7_Test(Console* sys, const timestamp now)
{
    // send irq to arm7
    sys->IRQ7_Delay = (sys->IME7 && (sys->IF7 & sys->IE7));

    // gba/nds uses an external mechanism for power saving for the arm7tdmi
    if (sys->A7ClkDisable && Console_CheckARM7Wake(sys))
        Bus7_A7Wake(sys, now);

    // check if sleep mode should wake up
    // checkme: i dont think i actually need this?
    //if (sys->AGBClkDisable && Console_CheckARM7Wake(sys))
    //    Sched_AddEvent(sys, now, Evt_WakeSleep);
    Sched_AddEvent(sys, now + DSClkSys(1, sys->AGB), Evt_IRQ7_Raise);
}

void IRQ7_Update(Console* sys, const timestamp now)
{
    sys->IF7 &= sys->IF7_AckDelay | sys->IF7Persist;
    sys->IF7_AckDelay = ~(typeof(sys->IF7_AckDelay))0;

    sys->IE7 = sys->IE7_Delay;
    sys->IME7 = sys->IME7_Delay;

    Sched_AddEvent(sys, now + DSClkSys(1, sys->AGB), Evt_IRQ7_Test);
}

void IF7_Clear(Console* sys, u32 wrdata, const timestamp now)
{
    sys->IF7_AckDelay = ~wrdata;
    Sched_AddEvent(sys, now+DSClkSys(1, sys->AGB), Evt_IRQ7_Update);
}

void IF7_Set(Console* sys, const IRQIDs id, const timestamp now)
{
    sys->IF7 |= (u64)1<<id;
    sys->IF7Persist |= ((u64)1<<id) & IRQ7_LevelSens;
    Sched_AddEvent(sys, now + DSClkSys(1, sys->AGB), Evt_IRQ7_Test);
}

void Console_WriteInputIRQ(Console* sys, const u16 newVal, const u16 mask, const timestamp now, const bool a9)
{
    const u16 inputs = ~sys->InputMain;
    const u16 oldInputMask = sys->InputIRQ[a9].InputBitField;

    const bool oldIRQ = sys->InputIRQ[a9].IRQEnable
        && (sys->InputIRQ[a9].IRQSel
            ? ((inputs & oldInputMask) == oldInputMask)
            : (inputs & oldInputMask));

    MaskedWrite(sys->InputIRQ[a9].Raw, newVal, 0xC3FF & mask);

    const u16 newInputMask = sys->InputIRQ[a9].InputBitField;

    const bool newIRQ = sys->InputIRQ[a9].IRQEnable
        && (sys->InputIRQ[a9].IRQSel
            ? ((inputs & newInputMask) == newInputMask)
            : (inputs & newInputMask));

    if (!oldIRQ && newIRQ)
        Sched_AddEvent(sys, now, a9 ? Evt_IRQ9_Keypad : Evt_IRQ7_Keypad);
}

void Console_UpdateInput(Console* sys, const u16 newButtonsAGB, const u16 newButtonsNTR, const u16 tscX, const u16 tscY, const bool tscPress, const timestamp pollTs)
{
    // handle key irq
    for (int i = 0; i < 2; i++)
    {
        bool raise = false;
        const u16 mask = sys->InputIRQ[i].InputBitField;
        u16 old = (~sys->InputMain) & mask;
        u16 new = (~newButtonsAGB ) & mask;
        if (sys->InputIRQ[i].IRQSel) // AND
            raise = ((old ^ new) && (new == mask)); // inputs changed && new inputs match target
        else // OR
            raise = ((!old && new)); // previous inputs did not raise irq; new does. // CHECKME: is this correct?

        if (raise)
        {
            if (sys->InputIRQ[i].IRQEnable) Sched_AddEvent(sys, pollTs, (i == 0) ? Evt_IRQ7_Keypad : Evt_IRQ9_Keypad);
            if ((i == 0) && (sys->IE7 & (1<<IRQ_Keypad))) // ARM 7; IE must be set
            {
                // keycnt can wake even gba/arm7 without actually raising an irq.
                // CHECKME: does this apply to NDS sleep as well?
                // TODO: apparently its inconsistent whether an irq will actually be raised when waking the console?
                if (sys->A7ClkDisable) Bus7_A7Wake(sys, pollTs);
                if (sys->AGBClkDisable) Sched_AddEvent(sys, pollTs, Evt_WakeSleep);
            }
        }
    }

    sys->InputMain = newButtonsAGB;
    sys->InputExtra = newButtonsNTR & ~((u16)tscPress<<6);

    sys->TSC.State.X = tscX;
    sys->TSC.State.Y = tscY;
    sys->TSC.State.Touched = tscPress;
    sys->LastPoll = sys->NewSync;
}

bool Console_TestIfPollingNeeded(Console* sys, timestamp now)
{
    return (now - sys->LastPoll) > DSClk33(NTRFrame_Cycles / 4);
}

Core_Ret Console_MainLoop(Console* sys)
{
    Core_Ret ret;
    do
    {
        ret = Sched_RunEvent(sys);
    } while(ret == Core_Continue);
    return ret;
}
