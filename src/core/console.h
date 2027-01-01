#pragma once

#include <stdatomic.h>
#include <stdio.h>

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_mutex.h>

#include "scheduler.h"
#include "utils.h"
#include "irq.h"
#include "arm/arm9/arm.h"
#include "arm/arm7/arm.h"
#include "bus/bus.h"
#include "io/sound.h"
#include "io/agbsound.h"
#include "io/timer.h"
#include "io/dma.h"
#include "io/rtc.h"
#include "io/tsc.h"
#include "io/pmic.h"
#include "carts/gamecard.h"
#include "carts/gamepak.h"
#include "sram/flash.h"
#include "video/ppu.h"
#include "video/3d.h"



// system clocks
// not sure if these are actually going to be used for anything but they're useful reminders
// Source: gbatek, pandocs.

// game boy
constexpr u32 DMG_SysClock      = 4'194'304;         // 4.1943 MHz; Clock used by the Game Boy.
constexpr u32 CGB_SysClock      = DMG_SysClock * 2;  // 8.3886 MHz; Clock used by the Game Boy Color.
constexpr u32 AGB_SysClock      = CGB_SysClock * 2;  // 16.777 MHz; Clock used by the Game Boy Advance.

// ds
constexpr u32 NTR_BaseClock     = 16'756'991;        // 16.757 MHz; Clock used by NTR models (and onward) without any extra multipliers applied; used as the clock for everything(?) in gba compat mode.
constexpr u32 NTR_SysClock      = NTR_BaseClock * 2; // 33.514 MHz; Clock used as a base for NDS in NDS mode; used for most components.
constexpr u32 NTR9_Clock        = NTR_SysClock * 2;  // 67.028 MHz; ARM9 processor clock.
constexpr u32 TWL9_Clock        = NTR9_Clock * 2;    // 134.06 MHz; ARM9 processor clock on DSi models.
constexpr u32 CTR_SysClock      = NTR_BaseClock * 4; // 67.028 MHz; Citation needed (i think this is the arm9 bus clock on 3ds in 3ds mode at least?)
constexpr u32 CTR9_Clock        = CTR_SysClock * 2;  // 134.06 MHz; Clock used for arm9 and dsp on 3ds in 3ds mode.
constexpr u32 CTR11_Clock       = CTR_SysClock * 4;  // 268.11 MHz; Clock used for ARM11 in 3ds mode.
constexpr u32 KTR11_UnusedClock = CTR11_Clock * 2;   // 536.22 MHz; Unused clock for ARM11 on n3ds.
constexpr u32 KTR11_Clock       = CTR11_Clock * 3;   // 804.34 MHz; Used clock for ARM11 on n3ds.

// soup
constexpr u32 Sched_Clock       = NTR9_Clock;       // 67.028 MHz; Clock everything is converted to for scheduling purposes

// audio clocks
// source: gbatek 
// these numbers seem odd? not sure if these should actually be
constexpr u32 SoundMixerFreq = NTR_BaseClock/16; // 1'048'760; // >(1/16); (is this info relevant?)
                                                               // note: still haven't for sure verified that this is exact.
constexpr u32 SoundMixerBaseOutput = NTR_BaseClock/512; // 32'768; // not entirely sure if it uses an output frequency of 32.768 Hz or 32.728 Hz
                                                               // it's a difference of roughly 0.1% so idk if it matters, but it bothers me
                                                               // fun note: you can set this to Base_Clock/16 to get very high quality audio output.

// yoinked from melonDS; should be validated personally.
// they're written this way in melonDS; I'm not sure why? Probably makes sense with 2d gpu knowledge.
constexpr u16 NTRScanline_Cycles     = (355*6); // total length of a scanline in 33 MHz cycles.
constexpr u16 NTRActiveRender_Cycles = ((12+256)*6)-1; // How long the PPUs are actively rendering graphics in a given scanline.
constexpr u16 NTRHBlank_Cycles       = NTRScanline_Cycles-NTRActiveRender_Cycles; // length of the HBlank period.
constexpr u32 NTRFrame_Cycles        = NTRScanline_Cycles * 263; // total frame length.

constexpr u16 AGBScanline_Cycles     = (308*4); // total length of a scanline in 16 MHz cycles.
constexpr u16 AGBActiveRender_Cycles = ((12+240)*4)-1; // How long the PPU is actively rendering graphics in a given scanline.
constexpr u16 AGBHBlank_Cycles       = AGBScanline_Cycles-AGBActiveRender_Cycles; // length of the HBlank period.
constexpr u32 AGBFrame_Cycles        = AGBScanline_Cycles * 228; // total frame length.
constexpr double FPS       = 59.8260982881; // how do I represent this losslessly.
constexpr double Framems   = 16.7151131131; // see above.
constexpr double VCountus  = 63.5555631677; // length of a scanline in us; see above.


// GBA
constexpr size_t EWRAM_Size       = KiB(256);
constexpr size_t IWRAM_Size       = KiB(32);
constexpr size_t AGBBios_Size     = KiB(16);

// NDS
constexpr size_t MainRAM_Size     = MiB(4); // TODO: raise to 32MiB in future? (dynamically allocate?)
constexpr size_t SharedWRAM_Size  = KiB(32);
constexpr size_t ARM7WRAM_Size    = KiB(64);
constexpr size_t NTRBios9_Size    = KiB(4);
constexpr size_t NTRBios7_Size    = KiB(16);
constexpr size_t VRAM_A_Size      = KiB(128);
constexpr size_t VRAM_B_Size      = KiB(128);
constexpr size_t VRAM_C_Size      = KiB(128);
constexpr size_t VRAM_D_Size      = KiB(128);
constexpr size_t VRAM_E_Size      = KiB(64);
constexpr size_t VRAM_F_Size      = KiB(16);
constexpr size_t VRAM_G_Size      = KiB(16);
constexpr size_t VRAM_H_Size      = KiB(32);
constexpr size_t VRAM_I_Size      = KiB(16);
constexpr size_t Palette_Size     = KiB(2);
constexpr size_t PaletteAGB_Size  = KiB(1);
constexpr size_t OAM_Size         = KiB(2);
constexpr size_t OAMAGB_Size      = KiB(1);
constexpr size_t WiFiRAM_Size     = KiB(8);

typedef enum : u8
{
    VRAMID_A,
    VRAMID_B,
    VRAMID_C,
    VRAMID_D,
    VRAMID_E,
    VRAMID_F,
    VRAMID_G,
    VRAMID_H,
    VRAMID_I,

    VRAMID_MAX [[maybe_unused]], 
} VRAMBankIDs;

typedef union
{
    u8 Raw;
    struct
    {
        u32 Mode : 3;
        u32 Offset : 2;
        u32 : 2;
        bool Enable : 1;
    };
} VRAMCR;

typedef struct
{
    union 
    {
        u16 Raw;
        struct
        {
            bool SendFIFOEmpty : 1;
            bool SendFIFOFull : 1;
            bool SendFIFOEmptyIRQ : 1;
            u16 : 5;
            bool RecvFIFOEmpty : 1;
            bool RecvFIFOFull : 1;
            bool RecvFIFONotEmptyIRQ : 1;
            u16 : 3;
            bool Error : 1;
            bool EnableFIFOs : 1;
        };
    } CR;
    u8 FillPtr;
    u8 DrainPtr;
    u32 FIFO[16];
} IPCFIFO;

typedef enum
{
    Prot7_Inactive = 0,
    Prot7_Partial  = 1 << 0,
    Prot7_Full     = 1 << 1
} Bios7Prot;
// runtime configuration data for the emulation core

typedef enum : u8
{
    NTRAudioOut_10,
    NTRAudioOut_16,

    NTRAudioOut_MAX [[maybe_unused]],
} NTRAudioOut;

typedef enum : u8
{
    NTRPMIC_NTR, // Phat
    NTRPMIC_USG, // Lite
    NTRPMIC_TWL, // DSi

    NTRPMIC_MAX [[maybe_unused]],
} NTRPMIC;

typedef enum NTRFCRAM : u8
{
    NTRFCRAM_4MiB, // NTR/USG Retail
    NTRFCRAM_8MiB, // NTR/USG Debugger
    NTRFCRAM_16MiB, // TWL Retail
    NTRFCRAM_32MiB, // TWL Debugger/3DS Retail

    NTRFCRAM_MAX [[maybe_unused]],
} NTRFCRAM; // TODO: replace with selection of specific chips?

typedef enum : u8
{
    WiFiNVRAM_256KiB, // NTR/USG
    WiFiNVRAM_512KiB, // iQue DS // codename?
    WiFiNVRAM_128KiB, // Early TWL?
    WiFiNVRAM_4KiB, // Late TWL/All 3DS?

    WiFiNVRAM_MAX [[maybe_unused]],
} WiFiNVRAMSize; // TODO: replace with selection of specific chips?

typedef enum : u8
{
    WiFiNVRAMWriteProt_Enabled,
    WiFiNVRAMWriteProt_Disabled,

    WiFiNVRAMWriteProt_MAX [[maybe_unused]],
} WiFiNVRAMWriteProt; // can be disabled on some retail models by shorting a pin iirc?

typedef enum : u8
{
    ConsoleModel_Custom,

    // TODO: dev models?
    ConsoleModel_NTR001, // DS (Phat)
    // TODO: late NTR models using a ds lite soc apparently existed?
    ConsoleModel_USG001, // DS Lite

    ConsoleModel_TWL001, // DSi
    ConsoleModel_UTL001, // DSi XL

    ConsoleModel_CTR001, // (old) 3DS
    ConsoleModel_SPR001, // (old) 3DS XL
    ConsoleModel_FTR001, // (old) 2DS
    ConsoleModel_KTR001, // New 3DS
    ConsoleModel_RED001, // New 3DS XL
    ConsoleModel_JAN001, // New 2DS XL

    ConsoleModel_MAX [[maybe_unused]],
} ConsoleModel;

static const char* ConsoleModelsStr[] =
{
    "Custom",
    "Original (NTR)",
    "Lite (USG)",
    "DSi (TWL)",
    "DSi XL (UTL)",
    "Original 3DS (CTR)",
    "Original 3DS XL (SPR)",
    "Original 2DS (FTR)",
    "New 3DS (KTR)",
    "New 3DS XL (RED)",
    "New 2DS XL (JAN)"
};

// cfg used at runtime to determine what model the core should emulate for each component
typedef struct
{
    NTRAudioOut NTRAudioOut;
    NTRPMIC NTRPMIC;
    NTRFCRAM NTRFCRAM;
    WiFiNVRAMSize WiFiNVRAMSize;
} SysCfg;

constexpr SysCfg SysCfg_Defaults[ConsoleModel_MAX] =
{
    [ConsoleModel_NTR001] = {
        .NTRAudioOut = NTRAudioOut_10,
        .NTRPMIC = NTRPMIC_NTR,
        .NTRFCRAM = NTRFCRAM_4MiB,
        .WiFiNVRAMSize = WiFiNVRAM_256KiB,
    },
    [ConsoleModel_USG001] = {
        .NTRAudioOut = NTRAudioOut_10,
        .NTRPMIC = NTRPMIC_USG,
        .NTRFCRAM = NTRFCRAM_4MiB,
        .WiFiNVRAMSize = WiFiNVRAM_256KiB,
    },
};

typedef enum {
    BatteryMode_Device,
    BatteryMode_Controller,
    BatteryMode_Low,
    BatteryMode_Good,
    BatteryMode_LowCharging,
    BatteryMode_GoodCharging,

    BatteryMode_MAX [[maybe_unused]],
} PMIC_BatteryMode;

// cfg used to initialize the emulator core
typedef struct
{
    union {
        u16 Arr[4];
        struct {
            u16 L;
            u16 R;
            u16 T;
            u16 B;
        };
    } TSC;
    SysCfg SysCfg;
    ConsoleModel Model;
    char* FolderPath;
    struct {
        char* Bios7;
        GamePakCfg GamePak;
    } AGB; // AGB+ (excl. TWL)
    struct {
        char* Bios7;
        char* Bios9;
        GameCardCfg GameCard;
        PMIC_BatteryMode Battery;
    } NTR; // NTR+
    struct {
        char* Bios7;
        char* Bios9;
    } TWL;// TWL+
    struct {
        char* Boot9;
        char* Boot11;
    } CTR; // CTR+

    char* FriendlyName;
} CoreCfg;

typedef struct Console
{
    ARM946ES A946ES;
    ARM7TDMI A7TDMI;

    DMA_Controller DMA9_Controller;
    DMA_Controller DMA7_Controller;
    DMA_Channel DMA9[DMA9_Max];
    DMA_Channel DMA7[DMA7_Max];

    AHBImpl AHB9;
    BusImpl Bus7;
    BusMainRAM BusMR;
    BusGamePak BusGP;
    timestamp AHBBusyTS[Dev_Max];

    Sched Sched;
    Sched SleepSched;

    SysCfg SysCfg; // there was padding here, ok?

    u32 BiosAGBLast; // stale bios value for open bus emulation

    u16 VCount;
    u8 VCountAGB;

    u8 IPCSyncDataTo9; // data sent to arm9
    u8 IPCSyncDataTo7; // data sent to arm7
    bool IPCSyncIRQEnableTo9; // enable for arm9
    bool IPCSyncIRQEnableTo7; // enable irqs for arm7

    bool AGB;
    bool IME9;
    bool IME9_Delay;
    bool IRQ9_Delay;
    bool IME7;
    bool IME7_Delay;
    bool IRQ7_Delay;
    struct {
        bool A7ClkDisable : 1;
        bool AGBClkDisable : 1;
    }; // clock disables

    alignas(u32) VRAMCR VRAMCR[9];
    u8 WRAMCR;
    bool PostFlag;
    bool PostFlagA9Bit;
    u32 IE9;
    u32 IF9;
    u32 IF9Persist;
    u32 IE9_Delay;
    u32 IF9_AckDelay;

    u64 IE7;
    u64 IF7;
    u64 IF7Persist;
    u64 IE7_Delay;
    u64 IF7_AckDelay;

    u32 DMAFill[4];
    union {
        u16 Raw;
        struct {
            u16 : 3;
            bool VBlankIRQ : 1;
            bool HBlankIRQ : 1;
            bool VCountMatchIRQ : 1;
            u16 : 1;
            u16 VCountMSB : 1;
            u16 VCountLSB : 8;
        };
    } DispStatRW9;
    union {
        u16 Raw;
        struct {
            u16 : 3;
            bool VBlankIRQ : 1;
            bool HBlankIRQ : 1;
            bool VCountMatchIRQ : 1;
            u16 : 1;
            u16 VCountMSB : 1;
            u16 VCountLSB : 8;
        };
    } DispStatRW7;
    u16 TargetVCount9;
    u16 TargetVCount7;
    u16 VCountNew9;
    u16 VCountNew7;
    bool VCountUpdate9;
    bool VCountUpdate7;
    union {
        u8 Raw;
        struct {
            bool VBlank : 1;
            bool HBlank : 1;
            bool VCountMatch : 1;
            u8 : 3;
            bool LCDReady : 1;
        };
    } DispStatRO9;
    union {
        u8 Raw;
        struct {
            bool VBlank : 1;
            bool HBlank : 1;
            bool VCountMatch : 1;
            u8 : 3;
            bool LCDReady : 1;
        };
    } DispStatRO7;

    Timer Timers9[4];
    Timer Timers7[4];
    Timer TimersSound[16];

    union {
        u16 Raw;
        struct {
            u8 PakRAMTimings : 2;
            u8 PakROMTimingsNS0 : 2;
            u8 PakROMTimingsS0 : 1;
            u8 PakROMTimingsNS1 : 2;
            u8 PakROMTimingsS1 : 1;
            u8 PakROMTimingsNS2 : 2;
            u8 PakROMTimingsS2 : 1;
            u8 PakPHIClock : 2;
            u8 : 1; // sb0
            bool PakPrefetcher : 1;
            bool PakIsNotAGB : 1; // read only, not used on nds (...probably?)
        };
    } ExtMemCR_AGB;

    union {
        u8 Raw;
        struct {
            u8 GBARAMTimings : 2;
            u8 GBAROMTimingsNS : 2;
            u8 GBAROMTimingsSeq : 1;
            u8 GBAPHIClock : 2;
        };
    } ExtMemCR_7;
    union {
        u8 Raw;
        struct {
            u8 GBARAMTimings : 2;
            u8 GBAROMTimingsNS : 2;
            u8 GBAROMTimingsSeq : 1;
            u8 GBAPHIClock : 2;
        };
    } ExtMemCR_9;
    union {
        u16 Raw;
        struct {
            u16 : 7;
            bool GBAPakA7Access : 1; // enabled = arm7
            u16 : 1;
            bool NDSCard2A7Access: 1; // DSI ONLY
            u16 : 1;
            bool NDSCardA7Access : 1; // enabled = arm7
            u16 : 1;
            bool MRSomething1 : 1; // idk
            bool MRSomething2 : 1; // idk either
            bool MRA7Priority : 1; // enabled = arm7 priority
        };
    } ExtMemCR_Shared;

    union {
        u16 Raw;
        struct {
            bool LCDPower : 1; // might be able to damage lcds?
            bool PPUAPower : 1;
            bool GPURasterizerPower : 1;
            bool GPUGeometryPower : 1;
            u16 : 5;
            bool PPUBPower : 1;
            u16 : 5;
            bool AOnBottom : 1;
        };
    } PowerCR9;

    union {
        u8 Raw;
        struct {
            bool AudioPower : 1;
            bool WifiPower : 1;
        };
    } PowerCR7;

    union {
        u16 Raw;
        struct {
            u16 DivMode : 2;
            u16 : 12;
            bool DivByZero : 1;
            bool Busy : 1;
        };
    } DivCR;

    union {
        s32 b32[2];
        s64 b64;
    } DivNum;

    union {
        s32 b32[2];
        s64 b64;
    } DivDen;

    union {
        s32 b32[2];
        s64 b64;
    } DivQuo;

    union {
        s32 b32[2];
        s64 b64;
    } DivRem;

    union {
        s32 b32[2];
        s64 b64;
    } SqrtParam;

    u32 SqrtRes;

    union {
        u16 Raw;
        struct {
            bool Use64Bits : 1;
            u16 : 14;
            bool Busy : 1;
        };
    } SqrtCR;

    IPCFIFO IPCFIFO7;
    IPCFIFO IPCFIFO9;

    PPU PPU_A;
    PPU PPU_B;

    u16 LCDY[2];

    GX3D GX3D;

    Flash Firmware;

    union {
        u16 Raw;
        struct {
            u16 Baudrate : 2;
            u16 : 5;
            bool Busy : 1;
            u16 DeviceSelect : 2;
            bool TransferSize : 1;
            bool ChipSelect : 1;
            u16 : 2;
            bool IRQ : 1;
            bool Enable : 1;
        };
    } SPICR;
    u8 SPIOut;
    u8 SPIBuf;

    u8 GCSPIBuf;
    u8 GCSPIOut[2]; // [cpu]
    union {
        u16 Raw;
        struct {
            u16 Baudrate : 2;
            u16 : 4;
            bool ChipSelect : 1;
            bool Busy : 1;
            u16 : 5;
            bool CardSPIMode : 1; // set = spi
            bool ROMDataReadyIRQ : 1;
            bool SlotEnable : 1;
        };
    } GCSPICR[2]; // [cpu]

    union {
        u32 Raw;
        struct {
            u32 Key1Gap : 13;
            bool Key2Encryption : 1;
            bool GodKnows : 1;
            bool Key2Apply : 1;
            u32 Key1Gap2 : 6;
            bool Key2Enable : 1;
            bool DataReady : 1;
            u32 NumWords : 3;
            bool ClockDivider : 1; // 0 = 5; 1 = 8
            bool Key1GapDummy : 1;
            bool ReleaseReset : 1;
            bool Write : 1;
            bool Start : 1;
        };
    } GCROMCR[2]; // [cpu]

    u32 GCROMData[2]; // [cpu]

    union {
        u64 Raw;
        struct {
            u32 Lo;
            u32 Hi; 
        };
    } GCCommandPort[2]; // [cpu]

    union {
        u64 Raw : 32+7;
        struct {
            u32 Lo;
            u32 Hi : 7; 
        };
    } GCS2EncrySeeds[2][2][2]; // [internal = 1][cpu][seed]

    GameCard GameCard;
    GamePak GamePak;

    RTC RTC;
    u16 RCR;

    u16 Bios7Prot;
    u16 Bios7ProtCur;

    PMIC PMIC;
    TSC TSC;

    u8 WiFiBBWrBuf;
    u8 WiFiBBRdBuf;

    u8 WiFiBB[256]; // checkme: how many?
    union {
        u8 Raw;
        struct {
            bool PowerOff : 1;
            bool UNK : 1;
        };
    } WiFiPowerUS;

    union {
        u16 Raw;
        struct {
            u16 MasterVol : 7;
            bool : 1;
            u16 LeftSrc : 2;
            u16 RightSrc : 2;
            bool NoMixCh1 : 1;
            bool NoMixCh3 : 1;
            bool : 1;
            bool MasterEn : 1;
        };
    } SoundCR;

    SoundChannel SoundChannels[16];
    SoundCapture SoundCaptures[2];

    CGBSndPulse CGBPulseChannel[2];
    CGBSndWave CGBWaveChannel;
    CGBSndNoise CGBNoiseChannel;

    AGBSndCR AGBSndCR;
    AGBSndEn AGBSndEn;

    union {
        alignas(16)
        u128 Shift;
        u32 Word[128/32];
    } CGBWaveRAM[2];

    u8 SoundRate; // agb
    bool AudioFreqDirty;
    s8 AGBSamples[6];

    union {
        u8 b8[32];
        u32 b32[8];
    } AGBSndFIFO[2];

    u8 AGBSndFIFOFillPtr[2];
    u8 AGBSndFIFODrainPtr[2];

    u16 SoundBias;

    timestamp AudioFrac;
    timestamp MixerFrac;
    s32 MixerOut[2];

    timestamp MixerLastRun;

    timestamp LastPoll; // last cycle time we polled for input
    timestamp LastSync; // cycle time of last sync
    timestamp NewSync; // new cycle time to sync against
    u64 FracPerFrame;
    u64 OldTime;
    u64 OldTimeActual;
    u64 TimeFrac;
    u64 NextPowerPoll;
    volatile double FrameTime;
    volatile double FrameTimeActual;
    bool DirectBoot;

    Bus_Breakpoint Bus9_Watch[32];
    Bus_Breakpoint Bus7_Watch[32];
    int Bus9_NumWatch;
    int Bus7_NumWatch;


    alignas(HOST_CACHEALIGN) // ppu a sync area
    volatile timestamp PPUATimestamp;
    SDL_Thread* PPUAThread;

    //alignas(HOST_CACHEALIGN) // ppu a internal area

    alignas(HOST_CACHEALIGN) // ppu b sync area
    volatile timestamp PPUBTimestamp;
    SDL_Thread* PPUBThread;

    //alignas(HOST_CACHEALIGN) // ppu b internal area

    alignas(HOST_CACHEALIGN) // ppu shared sync area
    volatile timestamp PPUTarget;
    volatile bool KillPPUs; 
    volatile bool PPUStart;

    alignas(HOST_CACHEALIGN) // 3d renderer sync area
    SDL_Thread* SWRenThread;
    volatile timestamp SWRenTimestamp;
    volatile timestamp SWRenTarget;
    volatile bool KillSWRen;
    volatile bool SWRenStart;
    volatile u8 RenderedLines;

    alignas(HOST_CACHEALIGN) u32 Framebuffer[2][2][192][256];

    bool BackBuf;
    void* Aud;
    SDL_Mutex* FrameBufferMutex[2];

    u16 InputMain;
    u16 InputExtra;
    union {
        u16 Raw;
        struct {
            u16 InputBitField : 10;
            u16 : 4;
            bool IRQEnable : 1;
            bool IRQSel : 1; // 0: OR | 1 : AND
        };
    } InputIRQ[2];


    u64 dummy; // for debugging i guess
    FILE* log;
    char* WiFiNVRAMFolder;

    alignas(HOST_CACHEALIGN)
    // WRAM
    union {
        MEMORY(IWRAM,      IWRAM_Size); // gba (checkme: is this mapped to swram or a7wram on nds models? it uses the same mapping as swram on 3ds at least)
        MEMORY(SharedWRAM, SharedWRAM_Size);
        struct {
            MEMORY(SharedWRAMLo, SharedWRAM_Size/2);
            MEMORY(SharedWRAMHi, SharedWRAM_Size/2);
        };
    };
    MEMORY(ARM7WRAM, ARM7WRAM_Size); // nds
    // VRAM
    MEMORY(VRAM_A, VRAM_A_Size);
    MEMORY(VRAM_B, VRAM_B_Size);
    union {
        MEMORY(EWRAM, EWRAM_Size); // gba
        struct {
            MEMORY(VRAM_C, VRAM_C_Size);
            MEMORY(VRAM_D, VRAM_D_Size);
        }; // nds
    };
    MEMORY(VRAM_E, VRAM_E_Size);
    MEMORY(VRAM_F, VRAM_F_Size);
    MEMORY(VRAM_G, VRAM_G_Size);
    MEMORY(VRAM_H, VRAM_H_Size);
    MEMORY(VRAM_I, VRAM_I_Size);
    // Video Misc
    MEMORY(Palette, Palette_Size);
    MEMORY(OAM,     OAM_Size);
    MEMORY(WiFiRAM, WiFiRAM_Size);
    MEMORY(WifiIO, 0x1000); // TEMP
    // FCRAM
    MEMORY(MainRAM, MainRAM_Size);
    // BIOS
    MEMORY(NTRBios9, NTRBios9_Size);
    MEMORY(NTRBios7, NTRBios7_Size);
    MEMORY(AGBBios,  AGBBios_Size);
} Console;

void IPC_FIFOInit(IPCFIFO* fifo); // pretend i put this in a better spot

// initialize a console to a clean state.
// if a nullptr is passed then it will allocate and initialize a console from scratch.
// otherwise it will re-initialize an already allocated struct.
// returns pointer to console struct, or nullptr on fail
Console* Console_Init(Console* sys, CoreCfg* cfg, void* aud);
// cleans up console struct's internal variables; full frees the struct itself
void Console_Cleanup(Console* sys, bool full);
// emulate a hardware reset.
void Console_Reset(Console* sys, timestamp now);
void Console_ResetAGB(Console* sys, timestamp now);
// actually run the emulation.
Core_Ret Console_MainLoop(Console* sys);

void Console_SaveFiles(Console* sys, bool force);

void Console_DirectBoot(Console* sys);

void Console_DebugLog(Console* sys);
void Console_DebugDump(Console* sys);
bool Console_TestIfPollingNeeded(Console* sys, timestamp now);

void IRQ9_Raise(Console* sys, const timestamp now);
void IRQ9_Test(Console* sys, const timestamp now);
void IRQ9_Update(Console* sys, const timestamp now);
void IF9_Clear(Console* sys, u32 wrdata, const timestamp now);
void IF9_Set(Console* sys, const IRQIDs id, const timestamp now);
void LevelIRQ9_Stop(Console* sys, const IRQIDs id);

bool Console_CheckARM7Wake(Console* sys);
void IRQ7_Raise(Console* sys);
void IRQ7_Test(Console* sys, const timestamp now);
void IRQ7_Update(Console* sys, const timestamp now);
void IF7_Clear(Console* sys, u32 wrdata, const timestamp now);
void IF7_Set(Console* sys, const IRQIDs id, const timestamp now);

void Console_StartSleep(Console* sys, timestamp now);
void Console_WakeSleep(Console* sys, timestamp now);

void Console_UpdateInput(Console* sys, const u16 newButtonsAGB, const u16 newButtonsNTR, const u16 tscX, const u16 tscY, const bool tscPress, const timestamp pollTs);
void Console_WriteInputIRQ(Console* sys, const u16 newVal, const u16 mask, const timestamp now, const bool a9);
void PMIC_UpdateBattery(Console* sys, const bool low, const bool charging);
