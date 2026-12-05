#include <stdlib.h>
#include <stdio.h>
#include <locale.h>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_mutex.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_power.h>

#include "imgui/dcimgui_impl_sdl3.h"

#include "main.h"
#include "gui/maingui.h"
#include "soupparser/soupparser.h"

#include "core/utils.h"
#include "core/console.h"
#include "core/arm/arm9/instr_luts.h"
#include "core/arm/arm7/instr_luts.h"




void Mailbox_UpdateTouch(MailBox* mailbox, u16 x, u16 y, bool touched)
{
    TouchCoords tc = {.X = x, .Y = y, .Touched = touched};
    mailbox->TouchCoords = tc;
}

int SDLCALL Core_Init(void* pass)
{
    MailBox* mailbox = pass;

    // initialize main emulator state struct
    SDL_LockMutex(mailbox->CfgMutex);
    Console* sys = Console_Init((Console*)mailbox->Sys, mailbox->Cfg, mailbox->Aud);
    SDL_UnlockMutex(mailbox->CfgMutex);

    mailbox->Sys = sys;

    if (sys == nullptr)
    {
        mailbox->InitFlag = Init_Fail;
        return EXIT_FAILURE;
    }

    mailbox->InitFlag = Init_Success;

#ifdef USEDIRECTBOOT
    Console_DirectBoot(sys);
#endif

    bool internalkill = false;
    Core_Ret ret = Core_EndFrame;
    while(true)
    {
        bool killchk = false;
        bool pollchk = false;
        bool syncchk = false;
        bool pausechk = false;
        switch(ret)
        {
        case Core_Break:
        {
            pausechk = true;
            killchk = true;
            mailbox->Pause = true;
            break;
        }
        case Core_EndFrame:
        {
            pollchk = true;
            pausechk = true;
            syncchk = true;
            killchk = true;
            break;
        }
        case Core_Poll:
        {
            pollchk = true;
            //syncchk = true;
            break;
        }
        case Core_PowerOff:
        {
            internalkill = true;
            killchk = true;
            break;
        }
        case Core_Continue: unreachable();
        }

        Console_SaveFiles(sys, false);

        while (pausechk && mailbox->Pause)
        {
            mailbox->PauseConfirm = true;
            Console_SaveFiles(sys, false);
            if (killchk && mailbox->CoreKill) break; // note: internal kills probably shouldn't override pause
            SDL_Delay(5); // arbitrary delay
        }

        if (killchk && (mailbox->CoreKill || internalkill))
            break;

        if (syncchk) // frame limiter
        {
            double frametimeactual = (double)(SDL_GetPerformanceCounter() - sys->OldTimeActual) * 1000.0 / SDL_GetPerformanceFrequency();
            if (!mailbox->UncapFPS)
            {
                timestamp len = sys->NewSync - sys->LastSync;
                u64 target = sys->OldTime + (((len * SDL_GetPerformanceFrequency()) + sys->TimeFrac) / Sched_Clock);
                sys->TimeFrac =              ((len * SDL_GetPerformanceFrequency()) + sys->TimeFrac) % Sched_Clock;

                while(SDL_GetPerformanceCounter() < target)
                {
                    Console_SaveFiles(sys, false);
                    SDL_CPUPauseInstruction();
                }

                if ((SDL_GetPerformanceCounter() - (SDL_GetPerformanceFrequency() / 60)) > target)
                {
                    sys->OldTime = SDL_GetPerformanceCounter();
                }
                else
                {
                    sys->OldTime = target;
                }

            }
            else
            {
                SDL_ClearAudioStream(sys->Aud); // hack; prevent uncapped fps from adding audio latency infinitely
                sys->OldTime = SDL_GetPerformanceCounter();
            }
            double frametime = (double)(SDL_GetPerformanceCounter() - sys->OldTimeActual) * 1000.0 / SDL_GetPerformanceFrequency();

            sys->LastSync = sys->NewSync;
            if (ret == Core_EndFrame)
            {
                sys->OldTimeActual = SDL_GetPerformanceCounter();
                sys->FrameTime = frametime;
                sys->FrameTimeActual = frametimeactual;
            }

#ifdef FPSLOG
            LogPrint(LOG_ALWAYS, "%lu\n", sys->FrameTime);
#endif
        }

        if (pollchk && Console_TestIfPollingNeeded(sys, sys->NewSync))
        {
            TouchCoords tc = mailbox->TouchCoords;

            SDL_LockMutex(mailbox->CfgMutex);
            u32 newInput = Core_PollInputs(mailbox->Pad, (Core_Input*)mailbox->Mappings);
            SDL_UnlockMutex(mailbox->CfgMutex);

            Console_UpdateInput(sys, newInput & 0xFFFF, (newInput >> 16) & 0xFFFF, tc.X, tc.Y, tc.Touched, sys->NewSync);
        }

        if (pollchk && (sys->NextPowerPoll <= (SDL_GetPerformanceCounter()/SDL_GetPerformanceFrequency())))
        {
            sys->NextPowerPoll = (SDL_GetPerformanceCounter()/SDL_GetPerformanceFrequency()) + 120; // add 2 minutes

            int seconds = -1;
            int percent = -1;
            bool low = false;
            bool charging = true;
            SDL_PowerState state;
            switch(mailbox->Cfg->NTR.Battery)
            {
            case BatteryMode_Device:
            {
                state = SDL_GetPowerInfo(&seconds, &percent);
                goto logic;
            }
            case BatteryMode_Controller:
            {
                state = SDL_GetGamepadPowerInfo(mailbox->Pad, &percent);
                goto logic;
            }
            case BatteryMode_Low: PMIC_UpdateBattery(sys, true, false); break;
            case BatteryMode_Good: PMIC_UpdateBattery(sys, false, false); break;
            case BatteryMode_LowCharging: PMIC_UpdateBattery(sys, true, true); break;
            case BatteryMode_GoodCharging: PMIC_UpdateBattery(sys, false, true); break;
            }
            if (false)
            {
                logic:

                if (state == SDL_POWERSTATE_ON_BATTERY)
                    charging = false;

                // todo: better logic here
                if (percent > 20) low = false;
                else if (percent >= 0) low = true;
                else if (seconds > (30*60)) low = false;
                else if (seconds >= 0) low = false;

                PMIC_UpdateBattery(sys, low, charging);
            }
        }

        ret = Console_MainLoop(sys);
    }

    Console_SaveFiles(sys, true);

    if (internalkill)
    {
        SDL_Event evt = {.user = {.type = mailbox->BaseEvent_ID+UserEvent_CorePowerOff}};
        if (!SDL_PushEvent(&evt)) printf("%s\n", SDL_GetError());
    }

    return EXIT_SUCCESS;
}

void CoreThread_Shutdown(MailBox* mailbox, SDL_Thread** cthrd)
{
    if (*cthrd)
    {
        int waity;
        mailbox->CoreKill = true;
        SDL_WaitThread(*cthrd, &waity);
        *cthrd = NULL;
        mailbox->CoreKill = false;
    }
}

void CoreThread_Reset(Console** sys, MailBox* mailbox, SDL_Thread** cthrd)
{
    CoreThread_Shutdown(mailbox, cthrd);

    mailbox->InitFlag = Init_Busy;
    if ((*cthrd = SDL_CreateThread(Core_Init, "SOUP_Core", (void*)mailbox)) == NULL)
    {
        printf("ERROR: thread init failure :( %s\n", SDL_GetError());
        exit(EXIT_FAILURE);
    }

    while(mailbox->InitFlag == Init_Busy);

    if (mailbox->InitFlag == Init_Fail)
    {
        int waity;
        SDL_WaitThread(*cthrd, &waity);
        *cthrd = NULL;
    }
    else *sys = (Console*)mailbox->Sys;
}

int main()
{
    if (setlocale(LC_CTYPE, "en_US.UTF-8") == NULL)
        printf("could not set character locale\n");

    //SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "X11");

    SDL_SetAppMetadata("DualSOUP", NULL, NULL);

    if (!SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"))
        printf("%s\n", SDL_GetError());
    if (!SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1"))
        printf("%s\n", SDL_GetError());
#if SDL_VERSION_ATLEAST(3, 4, 0)
    if (!SDL_SetHint(SDL_HINT_AUDIO_DEVICE_RAW_STREAM, "1"))
        printf("%s\n", SDL_GetError());
#endif

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS | SDL_INIT_AUDIO))
    {
        printf("SDL_Init Error!!! %s\n", SDL_GetError());
        return EXIT_FAILURE;
    }

    atexit(SDL_Quit); // apparently this is a thing i should be doing.

    DualSOUPFolder = SDL_GetPrefPath("DualSOUP", "DualSOUP");
    char cfgpath[strlen(DualSOUPFolder)+sizeof(DualSOUPCfgName)];
    strcpy(cfgpath, DualSOUPFolder);
    strcat(cfgpath, DualSOUPCfgName);

    MainCfg mcfg = {.Dirty = false};
    Config_Load(cfgpath, &mcfg, MainCfgData, countof(MainCfgData), &mcfg.Dirty, &mcfg.Mutex);
    LogMask = mcfg.LoggingMask;

    MainGUI mgui = MainGUI_Init(&mcfg);

    SDL_AudioSpec audiospec = {SDL_AUDIO_S16LE, 2, SoundMixerBaseOutput};
    SDL_AudioStream* aud = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &audiospec, NULL, NULL);
    if (aud == NULL)
    {
        printf("ERROR: SDL Audio open failure :( %s\n", SDL_GetError());
    }

    int numjoy;
    SDL_JoystickID* joysticks = NULL;
    SDL_Gamepad* pad = NULL;

    SDL_Thread* cthrd = NULL;
    Console* sys = nullptr;

    if (aud != NULL)
    {
        if (!SDL_ResumeAudioStreamDevice(aud))
        {
            printf("ERROR: why audio no turn on? %s\n", SDL_GetError());
        }
    }

    // TODO: do this at compile time?
    // init arm luts
    A9ES_InitInstrLUT();
    T9ES_InitInstrLUT();
    A7TDMI_InitInstrLUT();
    T7TDMI_InitInstrLUT();

    u32 sdlevent_base = SDL_RegisterEvents(UserEvent_MAX);
    mgui.UserEventBase = sdlevent_base;
    MailBox mailbox = {.Sys = sys, .Pad = pad, .Aud = aud, .InitFlag = Init_Busy, .Cfg = &mcfg.CoreCfg, .CfgMutex = mcfg.Mutex, .BaseEvent_ID = sdlevent_base, .Mappings = mcfg.InputCfg};

    SDL_Event evt;
    while(true)
    {
        while (SDL_PollEvent(&evt))
        {
            cImGui_ImplSDL3_ProcessEvent(&evt);
            switch(evt.type)
            {
            case SDL_EVENT_QUIT:
                CoreThread_Shutdown(&mailbox, &cthrd);
                Console_Cleanup(sys, true);
                return EXIT_SUCCESS;
// TODO: reimplement
#if 0
            case SDL_EVENT_DROP_FILE:
            {
                printf("%s\n", ((SDL_DropEvent*)&evts)->data);
                mcfg.CoreCfg.NTR.CardROM = ((SDL_DropEvent*)&evts)->data;
                CoreThread_Reset(&sys, &mailbox, &cthrd);
                break;
            }
#endif
            case SDL_EVENT_GAMEPAD_ADDED:
            {
                joysticks = SDL_GetGamepads(&numjoy);
                printf("joysticks: %i\n", numjoy);
                if (numjoy) pad = SDL_OpenGamepad(joysticks[0]);
                else pad = NULL;
                SDL_free(joysticks);

                mailbox.Pad = pad;
                break;
            }
            case SDL_EVENT_WINDOW_RESIZED:
            {
                if (!mcfg.GuiCfg.MainWinMaximized)
                {
                    int w;
                    int h;
                    SDL_GetWindowSize(mgui.Win, &w, &h);
                    mcfg.GuiCfg.MainWinHeight = h;
                    mcfg.GuiCfg.MainWinWidth = w;
                    mcfg.Dirty = true;
                }
                break;
            }
            case SDL_EVENT_WINDOW_MOVED:
            {
                if (!mcfg.GuiCfg.MainWinMaximized)
                {
                    int x;
                    int y;
                    SDL_GetWindowPosition(mgui.Win, &x, &y);
                    mcfg.GuiCfg.MainWinX = x;
                    mcfg.GuiCfg.MainWinY = y;
                    mcfg.Dirty = true;
                }
                break;
            }
            case SDL_EVENT_WINDOW_MAXIMIZED:
            {
                mcfg.GuiCfg.MainWinMaximized = true;
                mcfg.Dirty = true;
                break;
            }
            case SDL_EVENT_WINDOW_RESTORED:
            {
                mcfg.GuiCfg.MainWinMaximized = false;
                mcfg.Dirty = true;
                break;
            }
            case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            {
                if (mgui.CurRebind != -1)
                {
                    SDL_GamepadAxisEvent* evtT = (SDL_GamepadAxisEvent*)&evt;
                    if (evtT->value <= s16_min*3/4)
                    {
                        SDL_LockMutex(mcfg.Mutex);
                        mcfg.InputCfg[mgui.CurRebind].Type = InputType_Axis;
                        mcfg.InputCfg[mgui.CurRebind].PadAxis.Id = evtT->axis;
                        mcfg.InputCfg[mgui.CurRebind].PadAxis.Threshold = s16_min*3/4;
                        mgui.CurRebind = -1;
                        mcfg.Dirty = true;
                        SDL_UnlockMutex(mcfg.Mutex);
                    }
                    else if (evtT->value >= (s16_max*3/4))
                    {
                        SDL_LockMutex(mcfg.Mutex);
                        mcfg.InputCfg[mgui.CurRebind].Type = InputType_Axis;
                        mcfg.InputCfg[mgui.CurRebind].PadAxis.Id = evtT->axis;
                        mcfg.InputCfg[mgui.CurRebind].PadAxis.Threshold = s16_max*3/4;
                        mgui.CurRebind = -1;
                        mcfg.Dirty = true;
                        SDL_UnlockMutex(mcfg.Mutex);
                    }
                }
                break;
            }
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            {
                if (mgui.CurRebind != -1)
                {
                    SDL_LockMutex(mcfg.Mutex);
                    SDL_GamepadButtonEvent* evtT = (SDL_GamepadButtonEvent*)&evt;
                    mcfg.InputCfg[mgui.CurRebind].Type = InputType_Button;
                    mcfg.InputCfg[mgui.CurRebind].PadAxis.Id = evtT->button;
                    mcfg.InputCfg[mgui.CurRebind].PadAxis.Threshold = 0;
                    mgui.CurRebind = -1;
                    mcfg.Dirty = true;
                    SDL_UnlockMutex(mcfg.Mutex);
                }
                break;
            }
            case SDL_EVENT_KEY_DOWN:
            {
                if (mgui.CurRebind != -1)
                {
                    SDL_LockMutex(mcfg.Mutex);
                    SDL_KeyboardEvent* evtT = (SDL_KeyboardEvent*)&evt;
                    mcfg.InputCfg[mgui.CurRebind].Type = InputType_Keyboard;
                    mcfg.InputCfg[mgui.CurRebind].Scancode = evtT->scancode;
                    mcfg.InputCfg[mgui.CurRebind].PadAxis.Threshold = 0;
                    mgui.CurRebind = -1;
                    mcfg.Dirty = true;
                    SDL_UnlockMutex(mcfg.Mutex);
                }
                break;
            }
            default:
            {
                switch(evt.type-sdlevent_base)
                {
                case UserEvent_CorePowerOff:
                {
                    CoreThread_Shutdown(&mailbox, &cthrd);
                    break;
                }
                case UserEvent_BootRom:
                {
                    CoreThread_Reset(&sys, &mailbox, &cthrd);
                    break;
                }
                }
                break;
            }
            }
        }

        MainGUI_Loop(sys, &mailbox, &mgui, &mcfg, cthrd != NULL);

        if (mcfg.Dirty)
        {
            Config_Write(cfgpath, &mcfg, MainCfgData, countof(MainCfgData), &mcfg.Dirty, mcfg.Mutex);
        }
    }
}
