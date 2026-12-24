#pragma once
#include "core/utils.h"



#define ENUM_NAMES \
ENUMPH(Null) \
ENUMPH(Immediate) \
ENUMPH(VBlank) \
ENUMPH(HBlank) \
ENUMPH(Video) \
ENUMPH(DisplayFIFO) \
ENUMPH(NTRCard) \
ENUMPH(AGBPakIRQ) \
ENUMPH(3DFIFO) \
ENUMPH(WiFiIRQ) \
ENUMPH(Audio) \
ENUMPH(AudioCap) \
ENUMPH(AGBAudioA) \
ENUMPH(AGBAudioB) \
ENUMPH(MAX [[maybe_unused]])

#define ENUMPH(name) DMAStart_##name ,

typedef enum : u8 { ENUM_NAMES } DMA_StartModes;

#undef ENUMPH
#define ENUMPH(name) #name ,

static const char* DMA_StartModes_Names[] = { ENUM_NAMES };

#undef ENUMPH
#undef ENUM_NAMES

union DMA_CR
{
    u32 Raw;
    struct
    {
        u32 NumWords : 21;
        u32 DestCR : 2;
        u32 SourceCR: 2;
        bool Repeat : 1;
        bool Width32 : 1;
        u32 StartMode9 : 3;
        bool IRQ : 1;
        bool Enable : 1;
    };
    struct
    {
        u32 : 27;
        bool AGBPakIRQ : 1; // agb mode only (how does this actually work...?)
        u32 StartMode7 : 2;
    };
};

constexpr u64 DMA7_NumSound = 16;
constexpr u64 DMA7_NumSoundCap = 2;
constexpr u64 DMA7_NumNormal = 4;
constexpr u64 DMA7_NumNew = 4;

constexpr u64 DMA7_Base = 0;

constexpr u64 DMA7_SoundCapBase = DMA7_Base;
constexpr u64 DMA7_SoundCapMax = DMA7_SoundCapBase + DMA7_NumSoundCap;

constexpr u64 DMA7_SoundBase = DMA7_SoundCapMax;
constexpr u64 DMA7_SoundMax = DMA7_SoundBase + DMA7_NumSound;

constexpr u64 DMA7_NormalBase = DMA7_SoundMax;
constexpr u64 DMA7_NormalMax = DMA7_NormalBase + DMA7_NumNormal;

constexpr u64 DMA7_NewBase = DMA7_NormalMax;
constexpr u64 DMA7_NewMax = DMA7_NewBase + DMA7_NumNew;

constexpr u64 DMA7_Max = DMA7_NewMax;


constexpr u64 DMA9_NumSound = 0;
constexpr u64 DMA9_NumSoundCap = 0;
constexpr u64 DMA9_NumNormal = 4;
constexpr u64 DMA9_NumNew = 4;

constexpr u64 DMA9_Base = 0;

constexpr u64 DMA9_SoundCapBase = DMA9_Base;
constexpr u64 DMA9_SoundCapMax = DMA9_SoundCapBase + DMA9_NumSoundCap;

constexpr u64 DMA9_SoundBase = DMA9_SoundCapMax;
constexpr u64 DMA9_SoundMax = DMA9_SoundBase + DMA9_NumSound;

constexpr u64 DMA9_NormalBase = DMA9_SoundMax;
constexpr u64 DMA9_NormalMax = DMA9_NormalBase + DMA9_NumNormal;

constexpr u64 DMA9_NewBase = DMA9_NormalMax;
constexpr u64 DMA9_NewMax = DMA9_NewBase + DMA9_NumNew;

constexpr u64 DMA9_Max = DMA9_NewMax;


typedef enum : u8
{
    DMACB_Read,
    DMACB_Write,
    DMACB_Busy,
} DMA_CBType;

typedef struct
{
    u32 SrcAddr;
    u32 DstAddr;
    union DMA_CR CR;
    s32 NumWords;
    s8 SrcInc;
    s8 DstInc;
    DMA_StartModes CurrentMode;

    u32 RData; // Latched Word

    u32 SrcAddrMask;
    u32 DstAddrMask;

    u32 Latched_SrcAddr;
    u32 Latched_DstAddr;
    s32 Latched_NumWords;
    s32 SubmitCur;
    s32 SubmitMax;
    bool Write;
    bool Latched_Width32;

    bool QueuedRestart;

    // arm 9 specific
    s32 CompleteCur;
    s32 CompleteMax;
} DMA_Channel;

typedef struct
{
    bool Busy;
    u32 InitMask;
    u32 ActiveMask;
    s8 CurChannel;
    bool AnyReadHadWaitstates;
    bool ReadBusyDone;
    bool NonSequential;

    timestamp LastReadStart;
    s64 RequestQueue;
    bool Active;
    bool TrueActive;
} DMA_Controller;

typedef struct Console Console;

void DMA_Init(Console* sys);
void DMA7_IOWriteHandler(Console* sys, timestamp now, DMA_Channel* channels, u32 addr, u32 val, const u32 mask);
void DMA9_IOWriteHandler(Console* sys, timestamp now, DMA_Channel* channels, u32 addr, u32 val, u32 mask);
u32 DMA_IOReadHandler(DMA_Channel* channels, u32 addr);
void StartDMA(Console* sys, timestamp start, u8 mode, bool a9);
void StartDMAImmediate(Console* sys, timestamp start, u8 id, bool a9);
void StartSoundCapDMA(Console* sys, u8 id, timestamp start);
void StartSoundDMA(Console* sys, u8 id, timestamp start);
timestamp DMA_GetNext(Console* sys, const timestamp now, const bool sync, const bool a9);

void DMA_RDataHack(Console* sys, const u8 id, const bool a9, const u32 rdata, const timestamp len);
void DMA_CompPost(Console* sys, timestamp now, const u8 id, const DMA_CBType cb, const bool a9);
void DMA_Step(Console* sys, timestamp now, const bool a9);

typedef struct BusReq BusReq;

void DMA9_DataCB(Console* sys, BusReq* req, u32 rdata, timestamp now);
void DMA9_SubmitControl(Console* sys, BusReq* req, timestamp now);
[[nodiscard]] bool DMA9_GrantCB(Console* sys, timestamp now);
void DMA9_InitChannel(Console* sys, u8 id, timestamp now);
void DMA9_ActivateChannel(Console* sys, u8 id);
