#pragma once
#include "utils.h"




typedef struct Console Console;

#define ENUM_NAMES \
ENUMPH(Null) \
 \
ENUMPH(DebugBreak) \
ENUMPH(PollInput) \
 \
ENUMPH(PPUSync) \
 \
ENUMPH(StartSleep) \
ENUMPH(WakeSleep) \
 \
ENUMPH(UpdateVMatch7) ENUMPH(UpdateVMatch9) ENUMPH(UpdateVMatchAGB) \
 \
ENUMPH(Scanline) ENUMPH(HBlank) \
ENUMPH(AGBScanline) ENUMPH(AGBHBlank) \
 \
ENUMPH(IRQ9_Raise) \
ENUMPH(IRQ9_Test) \
ENUMPH(IRQ9_Update) \
 \
ENUMPH(IRQ7_Raise) \
ENUMPH(IRQ7_Test) \
ENUMPH(IRQ7_Update) \
 \
ENUMPH(IRQ9_VBlank) ENUMPH(IRQ9_HBlank) ENUMPH(IRQ9_VCount) \
ENUMPH(IRQ9_Time0) ENUMPH(IRQ9_Time1) ENUMPH(IRQ9_Time2) ENUMPH(IRQ9_Time3) \
ENUMPH(IRQ9_DMA0) ENUMPH(IRQ9_DMA1) ENUMPH(IRQ9_DMA2) ENUMPH(IRQ9_DMA3) \
ENUMPH(IRQ9_Keypad) \
ENUMPH(IRQ9_AGBPak) \
ENUMPH(IRQ9_IPCSync) ENUMPH(IRQ9_IPCFIFOEmpty) ENUMPH(IRQ9_IPCFIFONotEmpty) \
ENUMPH(IRQ9_NTRCardTranferComplete) ENUMPH(IRQ9_NTRCard) \
ENUMPH(IRQ9_GXFIFO) \
 \
ENUMPH(IRQ7_VBlank) ENUMPH(IRQ7_HBlank) ENUMPH(IRQ7_VCount) \
ENUMPH(IRQ7_Time0) ENUMPH(IRQ7_Time1) ENUMPH(IRQ7_Time2) ENUMPH(IRQ7_Time3) \
ENUMPH(IRQ7_SIO) \
ENUMPH(IRQ7_DMA0) ENUMPH(IRQ7_DMA1) ENUMPH(IRQ7_DMA2) ENUMPH(IRQ7_DMA3) \
ENUMPH(IRQ7_Keypad) \
ENUMPH(IRQ7_AGBPak) \
ENUMPH(IRQ7_IPCSync) ENUMPH(IRQ7_IPCFIFOEmpty) ENUMPH(IRQ7_IPCFIFONotEmpty) \
ENUMPH(IRQ7_NTRCardTranferComplete) ENUMPH(IRQ7_NTRCard) \
ENUMPH(IRQ7_Lid) \
ENUMPH(IRQ7_SPI) \
ENUMPH(IRQ7_WiFi) \
 \
ENUMPH(A7SampleIRQ) ENUMPH(A7SampleIRQLock) \
 \
ENUMPH(DRQ9_Immediate0) \
ENUMPH(DRQ9_Immediate1) \
ENUMPH(DRQ9_Immediate2) \
ENUMPH(DRQ9_Immediate3) \
ENUMPH(DRQ9_VBlank) \
ENUMPH(DRQ9_HBlank) \
ENUMPH(DRQ9_Video) \
ENUMPH(DRQ9_DisplayFIFO) \
ENUMPH(DRQ9_NTRCard) \
ENUMPH(DRQ9_AGBPak) \
ENUMPH(DRQ9_3DFIFO) \
 \
ENUMPH(DRQ7_Immediate0) \
ENUMPH(DRQ7_Immediate1) \
ENUMPH(DRQ7_Immediate2) \
ENUMPH(DRQ7_Immediate3) \
ENUMPH(DRQ7_VBlank) \
ENUMPH(DRQ7_NTRCard) \
ENUMPH(DRQ7_HBlank) \
ENUMPH(DRQ7_WiFi) \
ENUMPH(DRQ7_AGBPak) \
ENUMPH(DRQ7_AGBAudioA) \
ENUMPH(DRQ7_AGBAudioB) \
ENUMPH(DRQ7_Video) \
 \
ENUMPH(ARM9) ENUMPH(ARM9WBFill) ENUMPH(ARM9BIU) \
 \
ENUMPH(DMA90Init) ENUMPH(DMA91Init) ENUMPH(DMA92Init) ENUMPH(DMA93Init) \
ENUMPH(DMA90Activate) ENUMPH(DMA91Activate) ENUMPH(DMA92Activate) ENUMPH(DMA93Activate) \
 \
ENUMPH(Timer90CR) ENUMPH(Timer91CR) ENUMPH(Timer92CR) ENUMPH(Timer93CR) \
ENUMPH(Timer90Run) ENUMPH(Timer91Run) ENUMPH(Timer92Run) ENUMPH(Timer93Run) \
ENUMPH(AHBReq_DMA) ENUMPH(AHBReq_ARM9) \
ENUMPH(AHB9) \
ENUMPH(Divider) ENUMPH(Sqrt) \
ENUMPH(GX) \
 \
ENUMPH(ARM7) \
 \
ENUMPH(DMA7CAP0Init) ENUMPH(DMA7CAP1Init) \
ENUMPH(DMA7SND0Init) ENUMPH(DMA7SND1Init) ENUMPH(DMA7SND2Init) ENUMPH(DMA7SND3Init) ENUMPH(DMA7SND4Init) ENUMPH(DMA7SND5Init) ENUMPH(DMA7SND6Init) ENUMPH(DMA7SND7Init) \
ENUMPH(DMA7SND8Init) ENUMPH(DMA7SND9Init) ENUMPH(DMA7SNDAInit) ENUMPH(DMA7SNDBInit) ENUMPH(DMA7SNDCInit) ENUMPH(DMA7SNDDInit) ENUMPH(DMA7SNDEInit) ENUMPH(DMA7SNDFInit) \
ENUMPH(DMA70Init)    ENUMPH(DMA71Init)    ENUMPH(DMA72Init)    ENUMPH(DMA73Init) \
ENUMPH(DMA7CAP0Activate) ENUMPH(DMA7CAP1Activate) \
ENUMPH(DMA7SND0Activate) ENUMPH(DMA7SND1Activate) ENUMPH(DMA7SND2Activate) ENUMPH(DMA7SND3Activate) ENUMPH(DMA7SND4Activate) ENUMPH(DMA7SND5Activate) ENUMPH(DMA7SND6Activate) ENUMPH(DMA7SND7Activate) \
ENUMPH(DMA7SND8Activate) ENUMPH(DMA7SND9Activate) ENUMPH(DMA7SNDAActivate) ENUMPH(DMA7SNDBActivate) ENUMPH(DMA7SNDCActivate) ENUMPH(DMA7SNDDActivate) ENUMPH(DMA7SNDEActivate) ENUMPH(DMA7SNDFActivate) \
ENUMPH(DMA70Activate)    ENUMPH(DMA71Activate)    ENUMPH(DMA72Activate)    ENUMPH(DMA73Activate) \
 \
ENUMPH(CGBSndAPUDIV) \
ENUMPH(CGBSnd1) ENUMPH(CGBSnd2) ENUMPH(CGBSnd3) ENUMPH(CGBSnd4) \
ENUMPH(TimerSnd0CR) ENUMPH(TimerSnd1CR) ENUMPH(TimerSnd2CR) ENUMPH(TimerSnd3CR) ENUMPH(TimerSnd4CR) ENUMPH(TimerSnd5CR) ENUMPH(TimerSnd6CR) ENUMPH(TimerSnd7CR) \
ENUMPH(TimerSnd8CR) ENUMPH(TimerSnd9CR) ENUMPH(TimerSndACR) ENUMPH(TimerSndBCR) ENUMPH(TimerSndCCR) ENUMPH(TimerSndDCR) ENUMPH(TimerSndECR) ENUMPH(TimerSndFCR) \
ENUMPH(TimerSnd0Run) ENUMPH(TimerSnd1Run) ENUMPH(TimerSnd2Run) ENUMPH(TimerSnd3Run) ENUMPH(TimerSnd4Run) ENUMPH(TimerSnd5Run) ENUMPH(TimerSnd6Run) ENUMPH(TimerSnd7Run) \
ENUMPH(TimerSnd8Run) ENUMPH(TimerSnd9Run) ENUMPH(TimerSndARun) ENUMPH(TimerSndBRun) ENUMPH(TimerSndCRun) ENUMPH(TimerSndDRun) ENUMPH(TimerSndERun) ENUMPH(TimerSndFRun) \
ENUMPH(Timer70CR) ENUMPH(Timer71CR) ENUMPH(Timer72CR) ENUMPH(Timer73CR) \
ENUMPH(Timer70Run) ENUMPH(Timer71Run) ENUMPH(Timer72Run) ENUMPH(Timer73Run) \
ENUMPH(PakPrefetch) \
ENUMPH(Bus7Req_DMA) ENUMPH(Bus7Req_ARM7) \
ENUMPH(Bus7) ENUMPH(Bus72) \
ENUMPH(SPI) \
ENUMPH(MixAudio) \
 \
ENUMPH(IO9) ENUMPH(IO7) ENUMPH(IOAGB) \
ENUMPH(MainRAM) \
 \
ENUMPH(CardROM) ENUMPH(CardSPI9) ENUMPH(CardSPI7) \
 \
ENUMPH(ConsolePowerOff) \
ENUMPH(EndFrame) \
ENUMPH(SleepEndFrame) \
 \
ENUMPH(Invalid) \
ENUMPH(MAX)

#define ENUMPH(name) Evt_##name ,

typedef enum : u8 { ENUM_NAMES } Scheduler_Events;

#undef ENUMPH
#define ENUMPH(name) #name ,

static const char* Scheduler_Events_Names[] = { ENUM_NAMES };

#undef ENUMPH
#undef ENUM_NAMES

static_assert(Evt_PollInput < Evt_IO9 && Evt_PollInput < Evt_IO7, "POLL EVENT RESOLVES BEFORE IO EVENTS\n");

typedef struct
{
    timestamp Times[Evt_MAX];
    Scheduler_Events Next[Evt_MAX];
    Scheduler_Events Prev[Evt_MAX];
} Sched;

typedef enum : u8
{
    Core_Continue,
    Core_EndFrame,
    Core_Break,
    Core_Poll,
    Core_PowerOff,
} Core_Ret;

// clock conversion helpers

// convert system clock to standardized scheduler clock
timestamp DSClkSys(timestamp ts, bool agb);
 // convert 16 mhz clock to standardized scheduler clock
timestamp DSClk16(timestamp ts);
 // convert 33 mhz clock to standardized scheduler clock
timestamp DSClk33(timestamp ts);
 // convert 67 mhz clock to standardized scheduler clock
timestamp DSClk67(timestamp ts);

 // align standardized scheduler clock with system clock
timestamp DSClkAlignSys(timestamp ts, bool agb);
 // align standardized scheduler clock with 33 mhz clock
timestamp DSClkAlign33(timestamp ts);


void Sched_Log(Console* sys);
void Sched_Reset(Sched* sched);
void Sched_RemoveEvent(Sched* sched, Scheduler_Events id);
timestamp Sched_GetTime(Sched* sched, Scheduler_Events id);
bool Sched_CheckEventScheduled(Console* sys, Scheduler_Events id);
void Sched_AddEvent(Console* sys, timestamp time, Scheduler_Events id);
void Sched_AddEventIfEarlier(Console* sys, timestamp time, Scheduler_Events id);
Core_Ret Sched_RunEvent(Console* sys);

void DS_BREAK(Console* sys);
