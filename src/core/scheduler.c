#include "scheduler.h"
#include "console.h"
#include "core/arm/arm9/arm.h"
#include "core/bus/bus.h"
#include "core/io/timer.h"
#include "core/irq.h"
#include "core/video/3d.h"
#include "core/video/video.h"
#include "core/io/agbsound.h"
#include "utils.h"
#include <stdckdint.h>


void DS_BREAK(Console* sys)
{
    Sched_AddEvent(sys, 0, Evt_DebugBreak);
}

inline timestamp DSClk16(timestamp ts)
{
    return ts * (Sched_Clock / NTR_BaseClock);
}

inline timestamp DSClk33(timestamp ts)
{
    return ts * (Sched_Clock / NTR_SysClock);
}

inline timestamp DSClkSys(timestamp ts, bool agb)
{
    if (agb) return ts * (Sched_Clock / NTR_BaseClock);
    else     return ts * (Sched_Clock / NTR_SysClock);
}

inline timestamp DSClkAlignSys(timestamp ts, bool agb)
{
    timestamp adjust;
    if (agb) adjust = (Sched_Clock / NTR_BaseClock)-1;
    else     adjust = (Sched_Clock / NTR_SysClock)-1;

    return (ts + adjust) & ~adjust;
}

inline timestamp DSClk67(timestamp ts)
{
    return ts * (Sched_Clock / NTR9_Clock);
}

inline timestamp DSClkAlign33(timestamp ts)
{
    constexpr timestamp adjust = (Sched_Clock / NTR_SysClock)-1;
    return (ts + adjust) & ~adjust;
}

void Sched_Dump(Console* sys)
{
    for (int i = 0; i < Evt_MAX; i++)
    {
        if ((i % 3) == 0) printf("\n");
        printf("%02i: %02u %02u %016lX  ", i, sys->Sched.Next[i], sys->Sched.Prev[i], sys->Sched.Times[i]);
    }
    printf("\n");
}

void Sched_Log(Console* sys)
{
    //Sched_Dump(sys);
#if 1
    Sched* sched = &sys->Sched;
    Scheduler_Events evt = Evt_Null;
    printf("sched dump:\n");
    do
    {
        evt = sched->Next[evt];
        printf("%s: %016lX\n", Scheduler_Events_Names[evt], sched->Times[evt]);
    } while(sched->Next[evt] != Evt_Invalid);
#endif
}

void Sched_Reset(Sched* sched)
{
    for (s32 i = 0; i < Evt_MAX; i++)
    {
        sched->Times[i] = timestamp_max;
        sched->Next[i] = Evt_Invalid;
        sched->Prev[i] = Evt_Invalid;
    }
}

void Sched_RemoveEvent(Sched* sched, Scheduler_Events id)
{
    if (sched->Prev[id] != Evt_Invalid) // event was scheduled, unsechedule it
    {
        Scheduler_Events previd = sched->Prev[id];
        Scheduler_Events nextid = sched->Next[id];
        sched->Next[previd] = nextid;
        sched->Prev[nextid] = previd;

        sched->Next[id] = Evt_Invalid;
        sched->Prev[id] = Evt_Invalid;
    }
}

timestamp Sched_GetTime(Sched* sched, Scheduler_Events id)
{
    if (sched->Prev[id] != Evt_Invalid) return sched->Times[id]; // event is scheduled
    else return timestamp_max; // idk
}

bool Sched_CheckEventScheduled(Console* sys, Scheduler_Events id)
{
    return sys->Sched.Prev[id] != Evt_Invalid;
}

#ifdef SANITYCHECK
thread_local timestamp DEBUG_Sched_LastTime = 0;
thread_local Scheduler_Events DEBUG_Sched_LastEvent = 0;
#endif

void Sched_AddEvent(Console* sys, timestamp time, Scheduler_Events id)
{
    Sched* sched = &sys->Sched;
    Scheduler_Events prev = Evt_Null;
    Scheduler_Events next = Evt_Null;

    Sched_RemoveEvent(sched, id);

#ifdef SANITYCHECK
    if (DEBUG_Sched_LastTime > time) LogPrint(LOG_EMUBUG, "ERROR: Scheduling event before last ran: Prev Event: %s %"PRIu64" New Event: %s %"PRIu64"\n",
                                                Scheduler_Events_Names[DEBUG_Sched_LastEvent], DEBUG_Sched_LastTime,
                                                Scheduler_Events_Names[id], time);
#endif

    do
    {
        prev = next;
        next = sched->Next[next];
    }
    while ((time > sched->Times[next]) // find next and previous events
        || ((time == sched->Times[next]) && (id > next /* determine priority? */))); // break ties

    // insert event into adjacent
    sched->Prev[next] = id;
    sched->Next[prev] = id;

    sched->Prev[id] = prev;
    sched->Next[id] = next;
    sched->Times[id] = time;
}

void Sched_AddEventIfEarlier(Console* sys, timestamp time, Scheduler_Events id)
{
    if (time < Sched_GetTime(&sys->Sched, id)) Sched_AddEvent(sys, time, id);
}

Core_Ret Sched_RunEvent(Console* sys)
{
    Sched* sched = &sys->Sched;
    Scheduler_Events evt = sched->Next[Evt_Null];
    timestamp now = sched->Times[evt];

    Sched_RemoveEvent(sched, evt);

#ifdef SANITYCHECK
    if (DEBUG_Sched_LastTime > now) LogPrint(LOG_EMUBUG, "ERROR: Next event is in the past: Prev Event: %s %"PRIu64" Next Event: %s %"PRIu64"\n",
                                                Scheduler_Events_Names[DEBUG_Sched_LastEvent], DEBUG_Sched_LastTime,
                                                Scheduler_Events_Names[evt], now);
    DEBUG_Sched_LastEvent = evt;
    DEBUG_Sched_LastTime = now;
#endif

    switch(evt)
    {
    case Evt_Null:
    case Evt_MAX:
    case Evt_Invalid:
    default:
        CrashSpectacularly("FATAL: INVALID SCHEDULER EVENT: %"PRIu8"\n", evt);

    case Evt_PollInput:     sys->NewSync = now; return Core_Poll;
    case Evt_DebugBreak:    sys->NewSync = now; return Core_Break;

    case Evt_PPUSync:       sys->PPUTarget = now; Sched_AddEvent(sys, now+DSClk33(213), Evt_PPUSync); break;

    case Evt_StartSleep:    Console_StartSleep(sys, now); break;
    case Evt_WakeSleep:     Console_WakeSleep(sys, now); break;

    case Evt_UpdateVMatch7:     VCountMatch_Update(sys, now, false, false); break;
    case Evt_UpdateVMatch9:     VCountMatch_Update(sys, now, false, true); break;
    case Evt_UpdateVMatchAGB:   VCountMatch_Update(sys, now, true, false); break;

    case Evt_Scanline:      LCD_Scanline(sys, now); break;
    case Evt_HBlank:        LCD_HBlank(sys, now); break;
    case Evt_AGBScanline:   LCDAGB_Scanline(sys, now); break;
    case Evt_AGBHBlank:     LCDAGB_HBlank(sys, now); break;

    case Evt_IRQ9_Raise:    IRQ9_Raise(sys, now); break;
    case Evt_IRQ9_Test:     IRQ9_Test(sys, now); break;
    case Evt_IRQ9_Update:   IRQ9_Update(sys, now); break;

    case Evt_IRQ7_Raise:    IRQ7_Raise(sys); break;
    case Evt_IRQ7_Test:     IRQ7_Test(sys, now); break;
    case Evt_IRQ7_Update:   IRQ7_Update(sys, now); break;

    case Evt_IRQ9_VBlank
     ... Evt_IRQ9_Time3:    IF9_Set(sys, (evt - Evt_IRQ9_VBlank + IRQ_VBlank), now); break;
    case Evt_IRQ9_DMA0
     ... Evt_IRQ9_AGBPak:   IF9_Set(sys, (evt - Evt_IRQ9_DMA0 + IRQ_DMA0), now); break;
    case Evt_IRQ9_IPCSync
     ... Evt_IRQ9_GXFIFO:   IF9_Set(sys, (evt - Evt_IRQ9_IPCSync + IRQ_IPCSync), now); break;

    case Evt_IRQ7_VBlank
     ... Evt_IRQ7_AGBPak:   IF7_Set(sys, (evt - Evt_IRQ7_VBlank + IRQ_VBlank), now); break;
    case Evt_IRQ7_IPCSync
     ... Evt_IRQ7_NTRCard:  IF7_Set(sys, (evt - Evt_IRQ7_IPCSync + IRQ_IPCSync), now); break;
    case Evt_IRQ7_Lid
     ... Evt_IRQ7_WiFi:     IF7_Set(sys, (evt - Evt_IRQ7_Lid + IRQ_LidOpen), now); break;

    case Evt_A7SampleIRQ:       A7TDMI_SampleIRQ(&sys->A7TDMI); break;
    case Evt_A7SampleIRQLock:   A7TDMI_SampleIRQLock(&sys->A7TDMI); break;

    case Evt_DRQ9_Immediate0:   StartDMAImmediate(sys, now, 0, true); break;
    case Evt_DRQ9_Immediate1:   StartDMAImmediate(sys, now, 1, true); break;
    case Evt_DRQ9_Immediate2:   StartDMAImmediate(sys, now, 2, true); break;
    case Evt_DRQ9_Immediate3:   StartDMAImmediate(sys, now, 3, true); break;
    case Evt_DRQ9_VBlank:       StartDMA(sys, now, DMAStart_VBlank, true); break;
    case Evt_DRQ9_HBlank:       StartDMA(sys, now, DMAStart_HBlank, true); break;
    case Evt_DRQ9_Video:        StartDMA(sys, now, DMAStart_Video, true); break;
    case Evt_DRQ9_DisplayFIFO:  StartDMA(sys, now, DMAStart_DisplayFIFO, true); break;
    case Evt_DRQ9_NTRCard:      StartDMA(sys, now, DMAStart_NTRCard, true); break;
    case Evt_DRQ9_AGBPak:       StartDMA(sys, now, DMAStart_AGBPakIRQ, true); break;
    case Evt_DRQ9_3DFIFO:       StartDMA(sys, now, DMAStart_3DFIFO, true); break;

    case Evt_DRQ7_Immediate0:   StartDMAImmediate(sys, now, 0, false); break;
    case Evt_DRQ7_Immediate1:   StartDMAImmediate(sys, now, 1, false); break;
    case Evt_DRQ7_Immediate2:   StartDMAImmediate(sys, now, 2, false); break;
    case Evt_DRQ7_Immediate3:   StartDMAImmediate(sys, now, 3, false); break;
    case Evt_DRQ7_VBlank:       StartDMA(sys, now, DMAStart_VBlank, false); break;
    case Evt_DRQ7_NTRCard:      StartDMA(sys, now, DMAStart_NTRCard, false); break;
    case Evt_DRQ7_HBlank:       StartDMA(sys, now, DMAStart_HBlank, false); break;
    case Evt_DRQ7_WiFi:         StartDMA(sys, now, DMAStart_WiFiIRQ, false); break;
    case Evt_DRQ7_AGBPak:       StartDMA(sys, now, DMAStart_AGBPakIRQ, false); break;
    case Evt_DRQ7_AGBAudioA:    StartDMA(sys, now, DMAStart_AGBAudioA, false); break;
    case Evt_DRQ7_AGBAudioB:    StartDMA(sys, now, DMAStart_AGBAudioB, false); break;
    case Evt_DRQ7_Video:        StartDMA(sys, now, DMAStart_Video, false); break;

    case Evt_ARM9:          A946_Run(&sys->A946ES, now); break;
    case Evt_ARM9WBFill:    A946_WriteBufferFillRun(&sys->A946ES, now); break;
    case Evt_ARM9BIU:       A946_BIURun(&sys->A946ES, now); break;

    case Evt_DMA90Init
     ... Evt_DMA93Init:     DMA9_InitChannel(sys, evt-Evt_DMA90Init, now); break;
    case Evt_DMA90Activate
     ... Evt_DMA93Activate: DMA9_ActivateChannel(sys, evt-Evt_DMA90Activate); break;
    case Evt_Timer90CR
     ... Evt_Timer93CR:     Timer_UpdateCR(sys, sys->Timers9, evt-Evt_Timer90CR, now, TimerType_9); break;
    case Evt_Timer90Run
     ... Evt_Timer93Run:    Timer_Run(sys, sys->Timers9, evt-Evt_Timer90Run, now, TimerType_9); break;

    case Evt_AHBReq_DMA
     ... Evt_AHBReq_ARM9:   AHB_RaiseReq(sys, evt-Evt_AHBReq_DMA, now); break;
    case Evt_AHB9:          AHB_Step(sys, now); break;
    case Evt_Divider:       IO9_FinishDiv(sys); break;
    case Evt_Sqrt:          IO9_FinishSqrt(sys); break;

    case Evt_GX:            GX_RunFIFO(sys, now); break;

    case Evt_ARM7:          A7TDMI_Run(&sys->A7TDMI, now); break;

    case Evt_DMA7CAP0Init
     ... Evt_DMA73Init:     DMA7_InitChannel(sys, evt-Evt_DMA7CAP0Init, now); break;
    case Evt_DMA7CAP0Activate
     ... Evt_DMA73Activate: DMA7_ActivateChannel(sys, evt-Evt_DMA7CAP0Activate); break;

    case Evt_CGBSndAPUDIV:  AGBSnd_APUDivTick(sys, now); break;
    case Evt_CGBSnd1:       AGBPulse_Run(sys, now, 0); break;
    case Evt_CGBSnd2:       AGBPulse_Run(sys, now, 1); break;
    case Evt_CGBSnd3:       AGBWave_Run(sys, now); break;
    case Evt_CGBSnd4:       AGBNoise_Run(sys, now); break;

    case Evt_TimerSnd0CR
     ... Evt_TimerSndFCR:   Timer_UpdateCR(sys, sys->TimersSound, evt-Evt_TimerSnd0CR, now, TimerType_Snd); break;
    case Evt_TimerSnd0Run
     ... Evt_TimerSndFRun:  Timer_Run(sys, sys->TimersSound, evt-Evt_TimerSnd0Run, now, TimerType_Snd); break;

    case Evt_Timer70CR
     ... Evt_Timer73CR:     Timer_UpdateCR(sys, sys->Timers7, evt-Evt_Timer70CR, now, TimerType_7); break;
    case Evt_Timer70Run
     ... Evt_Timer73Run:    Timer_Run(sys, sys->Timers7, evt-Evt_Timer70Run, now, TimerType_7); break;

    case Evt_PakPrefetch:   GamePakROMPrefetcher_Run(sys, now); break;

    case Evt_Bus7Req_DMA
     ... Evt_Bus7Req_ARM7:  Bus7_RaiseReq(sys, evt-Evt_Bus7Req_DMA, now); break;
    case Evt_Bus7:          Bus7_StepComplete(sys, now); break;
    case Evt_Bus72:         Bus7_Step(sys, now); break;

    case Evt_SPI:           SPI_Finish(sys, now); break;
    case Evt_MixAudio:      AudioMixer_Sample(sys, now); break;

    case Evt_IO9:           IO9_Handler(sys, now); break;
    case Evt_IO7:           IO7_Handler(sys, now); break;
    case Evt_IOAGB:         IOAGB_Handler(sys, now); break;
    case Evt_MainRAM:       MainRAM_Run(sys, now); break;

    case Evt_CardROM:       GameCard_HandleSchedulingROM(sys, now); break;
    case Evt_CardSPI9:      GameCard_SPIFinish(sys, true); break;
    case Evt_CardSPI7:      GameCard_SPIFinish(sys, false); break;

    case Evt_ConsolePowerOff:   sys->NewSync = now; return Core_PowerOff;
    case Evt_SleepEndFrame:     Sched_AddEvent(sys, now + DSClk33(NTRFrame_Cycles / 4), Evt_SleepEndFrame); [[fallthrough]];
    case Evt_EndFrame:          sys->NewSync = now; return Core_EndFrame;
    }
    return Core_Continue;
}
