#include "dma.h"
#include "core/bus/bus.h"
#include "core/utils.h"
#include "sound.h"
#include "core/console.h"
#include "core/scheduler.h"


void DMA_Init(Console* sys)
{
    for (u32 i = DMA7_SoundBase; i < DMA7_SoundMax; i++)
    {
        sys->DMA7[i].CurrentMode = DMAStart_Audio;
        sys->DMA7[i].CR.Width32 = true;
        sys->DMA7[i].Latched_Width32 = true;
        sys->DMA7[i].SrcInc = 4;
        sys->DMA7[i].SrcAddrMask = 0x03FFFFFC; // TODO: controlled by ext snd dma toggle in scfg ext
    }
    for (u32 i = DMA7_SoundCapBase; i < DMA7_SoundCapMax; i++)
    {
        sys->DMA7[i].CurrentMode = DMAStart_AudioCap;
        sys->DMA7[i].CR.Width32 = true;
        sys->DMA7[i].Latched_Width32 = true;
        sys->DMA7[i].DstInc = 4;
        sys->DMA7[i].CR.DestCR = 3;
        sys->DMA7[i].DstAddrMask = 0x03FFFFFC; // TODO: controlled by ext snd dma toggle in scfg ext
        sys->DMA7[i].CR.Enable = true;
        sys->DMA7[i].CR.Repeat = true;
    }

    for (u32 i = DMA7_NormalBase; i < DMA7_NormalMax; i++)
    {
        sys->DMA7[i].SrcAddrMask = (i == 0) ? 0x07FFFFFE : 0x0FFFFFFE;
        sys->DMA7[i].DstAddrMask = (i == 3) ? 0x07FFFFFE : 0x0FFFFFFE;
    }

    for (u32 i = DMA9_NormalBase; i < DMA9_NormalMax; i++)
    {
        sys->DMA9[i].SrcAddrMask = 0x0FFFFFFE;
        sys->DMA9[i].DstAddrMask = 0x0FFFFFFE;
    }
    sys->DMA7_Controller.CurChannel = -1;
    sys->DMA9_Controller.CurChannel = -1;
}

void DMAController_Schedule(Console* sys, timestamp now, bool a9)
{
    DMA_Controller* controller = (a9 ? &sys->DMA9_Controller : &sys->DMA7_Controller);

    if (!controller->Busy)
        Sched_AddEventIfEarlier(sys, now, Evt_DMA7);
}

void StartDMA(Console* sys, timestamp start, DMA_StartModes mode, bool a9)
{
    DMA_Channel* normalChannels = (a9 ? &sys->DMA9[DMA9_NormalBase] : &sys->DMA7[DMA7_NormalBase]);
    DMA_Controller* controller = (a9 ? &sys->DMA9_Controller : &sys->DMA7_Controller);
    for (u64 i = 0; i < (a9 ? DMA9_NumNormal : DMA7_NumNormal); i++)
    {
        DMA_Channel* cur = &normalChannels[i];
        if (!cur->CR.Enable) continue;
        if (cur->CurrentMode != mode) continue;
        // checkme: starting dma while already started?
        if (!a9)
        {
            if (cur->CompleteCur != cur->CompleteMax)
            {
                if (cur->CurrentMode == DMAStart_NTRCard)
                {
                    cur->QueuedRestart = true; // idk exactly how this works im gonna be fr
                }
                else
                    LogPrint(LOG_DMA|LOG_ODD, "DMA%c: channel already going??? errchan:%"PRIu64" chanmode: %s\n", (a9 ? '9' : '7'), i, DMA_StartModes_Names[cur->CurrentMode]);
                continue;
            }
            controller->InitMask |= (1 << (i + (a9 ? DMA9_NormalBase : DMA7_NormalBase)));
            DMAController_Schedule(sys, start, a9);
        }
        else
        {
            if (cur->CompleteCur != cur->CompleteMax)
            {
                if (cur->CurrentMode == DMAStart_NTRCard)
                {
                    cur->QueuedRestart = true; // idk exactly how this works im gonna be fr
                }
                else if (cur->CurrentMode != DMAStart_3DFIFO)
                    LogPrint(LOG_DMA|LOG_ODD, "DMA%c: channel already going??? errchan:%"PRIu64" chanmode: %s\n", (a9 ? '9' : '7'), i, DMA_StartModes_Names[cur->CurrentMode]);
                continue;
            }

            Sched_AddEvent(sys, start, Evt_DMA90Init + i);
        }
    }
}

void StartDMAImmediate(Console* sys, timestamp start, u8 id, bool a9)
{
    DMA_Channel* channel = (a9 ? &sys->DMA9[DMA9_NormalBase+id] : &sys->DMA7[DMA7_NormalBase+id]);
    DMA_Controller* controller = (a9 ? &sys->DMA9_Controller : &sys->DMA7_Controller);

    if (!channel->CR.Enable) return;
    if (channel->CurrentMode != DMAStart_Immediate) return;
    // checkme: starting dma while already started?
        if (!a9)
        {
            if (channel->CompleteCur != channel->CompleteMax)
            {
                LogPrint(LOG_DMA|LOG_ODD, "DMA%c: channel already going??? errchan:%"PRIu8" chanmode: %s\n", (a9 ? '9' : '7'), id, DMA_StartModes_Names[channel->CurrentMode]);
                return;
            }
            controller->InitMask |= ((typeof(controller->InitMask))1 << (id + (a9 ? DMA9_NormalBase : DMA7_NormalBase)));
            DMAController_Schedule(sys, start, a9);
        }
        else
        {
            if (channel->CompleteCur != channel->CompleteMax)
            {
                LogPrint(LOG_DMA|LOG_ODD, "DMA%c: channel already going??? errchan:%"PRIu8" chanmode: %s\n", (a9 ? '9' : '7'), id, DMA_StartModes_Names[channel->CurrentMode]);
                return;
            }

            Sched_AddEvent(sys, start, Evt_DMA90Init + id);
        }
}

void StartSoundCapDMA(Console* sys, u8 id, timestamp start)
{
    DMA_Channel* cur = &sys->DMA7[id+DMA7_SoundCapBase];
    DMA_Controller* controller = &sys->DMA7_Controller;

    if (!cur->CR.Enable) return;
    if (cur->CompleteCur != cur->CompleteMax) // CHECKME
        return LogPrint(LOG_DMA|LOG_ODD, "DMA SNDCAP: channel already going??? errchan:%"PRIu8" chanmode: %s\n", id, DMA_StartModes_Names[cur->CurrentMode]);

    controller->InitMask |= (1 << (id+DMA7_SoundCapBase));
    DMAController_Schedule(sys, start, false);
}

void StartSoundDMA(Console* sys, u8 id, timestamp start)
{
    DMA_Channel* cur = &sys->DMA7[id+DMA7_SoundBase];
    DMA_Controller* controller = &sys->DMA7_Controller;

    if (!cur->CR.Enable) return;
    if (cur->CompleteCur != cur->CompleteMax) // CHECKME
        return LogPrint(LOG_DMA|LOG_ODD, "DMA SND: channel already going??? errchan:%"PRIu8" chanmode: %s\n", id, DMA_StartModes_Names[cur->CurrentMode]);

    controller->InitMask |= (1 << (id+DMA7_SoundBase));
    DMAController_Schedule(sys, start, false);
}

void DMA7_Enable(Console* sys, DMA_Channel* channel, u8 id, timestamp now)
{
    channel->Latched_SrcAddr = channel->SrcAddr;
    channel->Latched_DstAddr = channel->DstAddr;
    channel->Latched_NumWords = 0;
    channel->QueuedRestart = false;

    if (channel->CR.AGBPakIRQ)
    {
        LogPrint(LOG_UNIMP | LOG_DMA, "UNIMPLEMENTED AGB PAK DMA\n");
    }
    else
    {
        switch(channel->CR.StartMode7)
        {
        case 0: // Immediate
        {
            channel->CurrentMode = DMAStart_Immediate;
            Sched_AddEvent(sys, now, Evt_DRQ7_Immediate0+id);
            break;
        }
        case 1: // VBlank
        {
            channel->CurrentMode = DMAStart_VBlank;
            break;
        }
        // NTR: Game Card
        // AGB: HBlank
        case 2:
        {
            if (sys->AGB)
            {
                channel->CurrentMode = DMAStart_HBlank;
            }
            else
            {
                channel->CurrentMode = DMAStart_NTRCard;
            }
            break;
        }
        // NTR: (DMA 0 & 2) WiFi IRQ / (DMA 1 & 3) AGB Game Pak IRQ
        // AGB: (DMA0) prohibited / (DMA 1 & 2) Sound DMA / (DMA 3) Video
        case 3:
        {
            if (sys->AGB)
            {
                switch (id)
                {
                case 0: break;
                case 1 ... 2:
                {
                    channel->CurrentMode = (id==1) ? DMAStart_AGBAudioA : DMAStart_AGBAudioB;

                    // dest/src inc is overriden by mode
                    switch(channel->CR.SourceCR)
                    {
                    case 0: channel->SrcInc = 4; break;
                    case 1: channel->SrcInc = -4; break;
                    case 2: channel->SrcInc = 0; break;
                    case 3: channel->SrcInc = 4; break;
                    }
                    channel->DstInc = 0;
                    return;
                }
                case 3: channel->CurrentMode = DMAStart_Video; break;
                }
            }
            else
            {
#if 0
                channel->CurrentMode = (id & 0b01) ? DMAStart_AGBPakIRQ : DMAStart_WiFiIRQ;
                // agb pak dma is probably based on the pak slot irq pin?
                // wifi irq might not actually be real?
                break;
#endif
            }
            [[fallthrough]];
        }
        default: LogPrint(LOG_UNIMP | LOG_DMA, "UNIMPLEMENTED DMA7 MODE: %i ChanID: %i\n", channel->CR.StartMode7, id); break;
        }
    }

    switch(channel->CR.DestCR)
    {
    case 0: channel->DstInc = 1; break;
    case 1: channel->DstInc = -1; break;
    case 2: channel->DstInc = 0; break;
    case 3: channel->DstInc = 1; break;
    }

    switch(channel->CR.SourceCR)
    {
    case 0: channel->SrcInc = 1; break;
    case 1: channel->SrcInc = -1; break;
    case 2: channel->SrcInc = 0; break;
    case 3: channel->SrcInc = 1; break;
    }

    if (channel->CR.Width32)
    {
        channel->SrcInc *= 4;
        channel->DstInc *= 4;
    }
    else
    {
        channel->SrcInc *= 2;
        channel->DstInc *= 2;
    }
}

void DMA9_Enable(Console* sys, DMA_Channel* channel, u8 id, timestamp now)
{
    channel->Latched_SrcAddr = channel->SrcAddr;
    channel->Latched_DstAddr = channel->DstAddr;
    channel->Latched_NumWords = 0;
    channel->QueuedRestart = false;

    switch(channel->CR.StartMode9)
    {
    case 0: // Immediate
    {
        channel->CurrentMode = DMAStart_Immediate;
        Sched_AddEvent(sys, now, Evt_DRQ9_Immediate0+id);
        break;
    }
    case 1: // VBlank
    {
        channel->CurrentMode = DMAStart_VBlank;
        break;
    }
    case 2: // HBlank (excl. VBlank)
    {
        channel->CurrentMode = DMAStart_HBlank;
        break;
    }
    case 5: // NTR Game Card
    {
        channel->CurrentMode = DMAStart_NTRCard;
        break;
    }
    case 7: // 3D Command FIFO
    {
        channel->CurrentMode = DMAStart_3DFIFO;

        if (sys->GX3D.Status.FIFOHalfEmpty)
            Sched_AddEvent(sys, now, Evt_DRQ9_3DFIFO); // checkme: delay?
        break;
    }
    #if 0
    case 3: // synchronize to start of display(??)
    {
        channel->CurrentMode = DMAStart_Video;
        // not sure what this means actually...?
        // melonds seems to run it once per vcount for vcounts 2 - 193; and then explicitly tries to stop them on vcount 194?
        break;
    }
    case 4: // Display FIFO
    {
        channel->CurrentMode = DMAStart_DisplayFIFO;
        break;
    }
    case 6: // AGB Game Pak
    {
        channel->CurrentMode = DMAStart_AGBPakIRQ;
        // TODO: how does this work?
        // is it even hooked up?
        break;
    }
    #endif
    default: LogPrint(LOG_UNIMP | LOG_DMA, "UNIMPLEMENTED DMA9 MODE %i\n", channel->CR.StartMode9); break;
    }

    switch(channel->CR.DestCR)
    {
    case 0: channel->DstInc = 1; break;
    case 1: channel->DstInc = -1; break;
    case 2: channel->DstInc = 0; break;
    case 3: channel->DstInc = 1; break;
    }

    switch(channel->CR.SourceCR)
    {
    case 0: channel->SrcInc = 1; break;
    case 1: channel->SrcInc = -1; break;
    case 2: channel->SrcInc = 0; break;
    case 3: channel->SrcInc = 1; break;
    }

    if (channel->CR.Width32)
    {
        channel->SrcInc *= 4;
        channel->DstInc *= 4;
    }
    else
    {
        channel->SrcInc *= 2;
        channel->DstInc *= 2;
    }
}

void DMA_CompPost(Console* sys, timestamp now, const u8 id, const DMA_CBType cb, const bool a9)
{
    DMA_Controller* controller = (a9 ? &sys->DMA9_Controller : &sys->DMA7_Controller);
    DMA_Channel* channel = (a9 ? &sys->DMA9[id] : &sys->DMA7[id]);

    channel->CompleteCur++;
    if (channel->CompleteCur == channel->CompleteMax) // burst complete
    {
        if (channel->Latched_NumWords <= 0)
        {
            if (!channel->CR.Repeat || (channel->CurrentMode == DMAStart_Immediate /*checkme?*/))
                channel->CR.Enable = false;

            if (channel->CR.IRQ)
                Sched_AddEventIfEarlier(sys, now, (a9 ? (Evt_IRQ9_DMA0 + id) : (Evt_IRQ7_DMA0 + (id-DMA7_NormalBase)))); // checkme: delay
        }
        else if (channel->CurrentMode == DMAStart_3DFIFO)
        {
            if (sys->GX3D.Status.FIFOHalfEmpty)
                channel->QueuedRestart = true;
        }

        if ((channel->CurrentMode == DMAStart_Audio) && (sys->SoundChannels[id-DMA7_SoundBase].FIFO_Bytes <= 16) && channel->CR.Enable)
            channel->QueuedRestart = true;

        if (channel->QueuedRestart && channel->CR.Enable)
        {
            channel->QueuedRestart = false;
            controller->InitMask |= (1<<id);
            DMAController_Schedule(sys, now+DSClkSys(3 /*checkme*/, sys->AGB), a9);
        }
        else channel->QueuedRestart = false;
    }

    if (cb == DMACB_Write)
    {
        if (channel->CurrentMode == DMAStart_Audio) SoundFIFO_Fill(sys, channel->RData, id-DMA7_SoundBase); // spaghetti...
    }

    if (cb == DMACB_Read && channel->CurrentMode == DMAStart_AudioCap)
    {
        u8* fifoptr = &sys->SoundCaptures[id-DMA7_SoundCapBase].FIFOPtr;
        u32* fifo = &sys->SoundCaptures[id-DMA7_SoundCapBase].FIFO[0].Raw;

        channel->RData = fifo[*fifoptr];
        *fifoptr += 1;
        *fifoptr %= countof(sys->SoundCaptures[id-DMA7_SoundCapBase].FIFO);
    }
}

void DMA_RDataHack(Console* sys, const u8 id, const bool a9, const u32 rdata, const timestamp len)
{
    DMA_Channel* channel = (a9 ? &sys->DMA9[id] : &sys->DMA7[id]);

    if (a9 && (len > DSClkSys(1, sys->AGB))) sys->DMA9_Controller.AnyReadHadWaitstates = true;

    channel->RData = rdata;
    if (!channel->Latched_Width32)
    {
        channel->RData = ROR32(channel->RData , (((channel->Latched_SrcAddr - channel->SrcInc) & 2) * 8));
        channel->RData &= 0xFFFF;
        channel->RData |= channel->RData << 16;
    }
}

void DMA_Step(Console* sys, timestamp now, const bool a9)
{
    DMA_Controller* controller = (a9 ? &sys->DMA9_Controller : &sys->DMA7_Controller);
    DMA_Channel* channels = (a9 ? sys->DMA9 : sys->DMA7);

    auto oldid = controller->CurChannel;

    if ((controller->CurChannel >= 0) && (channels[controller->CurChannel].SubmitCur == channels[controller->CurChannel].SubmitMax))
    {
        controller->ActiveMask &= ~(1 << controller->CurChannel);
        controller->CurChannel = -1;
    }

    // select a channel if no selected, or we aren't doing a write.
    if (!a9 && ((controller->CurChannel < 0) || !channels[controller->CurChannel].Write))
    {
        controller->CurChannel = stdc_trailing_zeros(controller->ActiveMask); // lowest id wins
        if (controller->CurChannel == 32) controller->CurChannel = -1;
        if ((controller->CurChannel < 0) && !controller->InitMask)
        {
            controller->Busy = false;
            return;
        }
    }
    controller->Busy = true;

    // init channels
    while (controller->InitMask)
    {
        s8 id = stdc_trailing_zeros(controller->InitMask);
        controller->InitMask &= ~(1 << id);
        controller->ActiveMask |= (1 << id);
        DMA_Channel* cur = &channels[id];

        if (cur->Latched_NumWords <= 0)
        {
            // CHECKME: idk, where and when things are latched needs testing.
            if (cur->CR.SourceCR == 3) cur->Latched_SrcAddr = cur->SrcAddr;

            if ((cur->CurrentMode == DMAStart_AGBAudioA)
             || (cur->CurrentMode == DMAStart_AGBAudioB))
            {
                // mode overrides settings
                cur->Latched_SrcAddr &= ~3;
                cur->Latched_DstAddr &= ~3;

                cur->Latched_NumWords = 4;
                cur->Latched_Width32 = true;
            }
            else
            {
                if (cur->CR.DestCR == 3) cur->Latched_DstAddr = cur->DstAddr;
                if (cur->CR.Width32)
                {
                    cur->Latched_SrcAddr &= ~3;
                    cur->Latched_DstAddr &= ~3;
                }

                cur->Latched_NumWords = cur->NumWords;
                cur->Latched_Width32 = cur->CR.Width32; // idk
            }
        }

        if (cur->SubmitCur == cur->SubmitMax) // burst complete
        {
            cur->SubmitMax = cur->Latched_NumWords;
            if (cur->CurrentMode == DMAStart_3DFIFO)
                DS_CLAMP(cur->SubmitMax, >, 112)
            if (cur->CurrentMode == DMAStart_Audio)
                DS_CLAMP(cur->SubmitMax, >, 4)
            if (cur->CurrentMode == DMAStart_AudioCap)
                DS_CLAMP(cur->SubmitMax, >, 4)

            cur->SubmitCur = 0;
            cur->CompleteCur = 0;
            cur->CompleteMax = cur->SubmitMax*2;
            cur->Write = false;
        }
    }

    // select a channel if no selected, or we aren't doing a write.
    if (a9 && ((controller->CurChannel < 0) || !channels[controller->CurChannel].Write))
    {
        if (controller->CurChannel < 0) controller->AnyReadHadWaitstates = false; // idk if this should be done for all consecutive dma or only the last dma
        controller->CurChannel = stdc_trailing_zeros(controller->ActiveMask); // lowest id wins
        if (controller->CurChannel == 32) controller->CurChannel = -1;
        if ((controller->CurChannel < 0) && !controller->InitMask)
        {
            controller->Busy = false;
            return;
        }
    }

    if (oldid != controller->CurChannel) controller->NonSequential = true;

    AHB_HTRANS trans = controller->NonSequential ? HTRANS_NONSEQ : HTRANS_SEQ;
    DMA_Channel* cur = &channels[controller->CurChannel];
    BusReq req;
    if (controller->CurChannel < 0)
    {
        req = (BusReq){
            .Addr = 0, // guess
            .WrData = 0,
            .Write = false,
            .Lock = false,
            .Man = (a9 ? MAN9_DMA : MAN7_DMA),
            .Prot = {
                .Data = true,
                .Privileged = false,
                .Bufferable = false,
                .Cacheable = false,
            },
            .Size = HSIZE_8, // idk
            .Type = HTRANS_IDLE,
            .CB = (a9 ? CB9_DMA : CB7_DMAControllerBusy),
        };
    }
    else if (!cur->Write) // read
    {
        if (cur->CurrentMode == DMAStart_AudioCap)
        {
            req = (BusReq){
                .Addr = cur->Latched_DstAddr, // idk
                .WrData = 0,
                .Write = false,
                .Lock = false,
                .Man = MAN7_DMA,
                .Prot = {
                    .Data = true,
                    .Privileged = false,
                    .Bufferable = false,
                    .Cacheable = false,
                },
                .Size = (cur->Latched_Width32 ? HSIZE_32 : HSIZE_16),
                .Type = HTRANS_BUSY, // checkme: complete guess
                .CB = CB7_DMARead + controller->CurChannel,
            };
        }
        else
        {
            req = (BusReq){
                .Addr = cur->Latched_SrcAddr,
                .WrData = 0,
                .Write = false,
                .Lock = false,
                .Man = (a9 ? MAN9_DMA : MAN7_DMA),
                .Prot = {
                    .Data = true,
                    .Privileged = false,
                    .Bufferable = false,
                    .Cacheable = false,
                },
                .Size = (cur->Latched_Width32 ? HSIZE_32 : HSIZE_16),
                // NOTE: really stupid theory i have on dma burst logic: they always signal sequential after the first load. (which is being handled by the bus logic currently)
                .Type = ((sys->AGB && (cur->Latched_SrcAddr < 0x02000000)) ? HTRANS_BUSY : trans),
                .CB = ((sys->AGB && (cur->Latched_SrcAddr < 0x02000000)) ? CB7_DMABusy : (a9 ? CB9_DMA : CB7_DMARead)) + controller->CurChannel,
            };
            cur->Latched_SrcAddr = (cur->Latched_SrcAddr + cur->SrcInc) & cur->SrcAddrMask;
        }
    }
    else
    {
        if (cur->CurrentMode == DMAStart_Audio)
        {
            req = (BusReq){
                .Addr = cur->Latched_SrcAddr, // idk
                .WrData = 0,
                .Write = true,
                .Lock = false,
                .Man = MAN7_DMA,
                .Prot = {
                    .Data = true,
                    .Privileged = false,
                    .Bufferable = false,
                    .Cacheable = false,
                },
                .Size = (cur->Latched_Width32 ? HSIZE_32 : HSIZE_16),
                .Type = HTRANS_BUSY, // checkme: complete guess
                .CB = CB7_DMAWrite + controller->CurChannel,
            };
        }
        else
        {
            req = (BusReq){
                .Addr = cur->Latched_DstAddr,
                .WrData = (cur->CurrentMode == DMAStart_AudioCap) ? cur->RData : 0, // this is gonna get hacky as fuck
                .Write = true,
                .Lock = false,
                .Man = (a9 ? MAN9_DMA : MAN7_DMA),
                .Prot = {
                    .Data = true,
                    .Privileged = false,
                    .Bufferable = false,
                    .Cacheable = false,
                },
                .Size = (cur->Latched_Width32 ? HSIZE_32 : HSIZE_16),
                // NOTE: really stupid theory i have on dma burst logic: they always signal sequential after the first load. (which is being handled by the bus logic currently)
                .Type = trans,
                .CB = (a9 ? CB9_DMA : CB7_DMAWrite) + controller->CurChannel,
            };
            cur->Latched_DstAddr = (cur->Latched_DstAddr + cur->DstInc) & cur->DstAddrMask;
        }
        cur->SubmitCur++;
        cur->Latched_NumWords--;
    }
    cur->Write ^= 1;

    if (req.Type == trans)
        controller->NonSequential = false;

    if (a9) AHB_SchedReq(sys, &req, now);
    else Bus7_Req(sys, &req, now);
}

void DMA9_DataCB(Console* sys, BusReq* req, u32 rdata, timestamp now)
{
    DMA_Controller* controller = &sys->DMA9_Controller;
    if (controller->CurChannel < 0) return; // nothing to do here

    DMA_Channel* channel = &sys->DMA9[controller->CurChannel];
    if (!req->Write && (req->Type == HTRANS_NONSEQ || req->Type == HTRANS_SEQ))
    {
        if (req->Size == HSIZE_16)
        {
            rdata = ROR32(rdata, ((req->Addr & 2) * 8));
            rdata &= 0xFFFF;
            rdata |= (rdata << 16);
        }
        channel->RData = rdata;
    }

    channel->CompleteCur++;
    if (channel->CompleteCur >= channel->CompleteMax) // burst complete
    {
        if (channel->Latched_NumWords <= 0)
        {
            if (!channel->CR.Repeat || (channel->CurrentMode == DMAStart_Immediate /*checkme?*/))
                channel->CR.Enable = false;

            if (channel->CR.IRQ)
                Sched_AddEventIfEarlier(sys, now, Evt_IRQ9_DMA0 + (controller->CurChannel-DMA9_NormalBase)); // checkme: delay
        }
        else if (channel->CurrentMode == DMAStart_3DFIFO)
        {
            if (sys->GX3D.Status.FIFOHalfEmpty)
                channel->QueuedRestart = true;
        }

        if (channel->QueuedRestart && channel->CR.Enable)
        {
            channel->QueuedRestart = false;
            Sched_AddEvent(sys, now, Evt_DMA90Init + controller->CurChannel);
        }
        else channel->QueuedRestart = false;
    }
}

void DMA9_SubmitControl(Console* sys, BusReq* req, timestamp now)
{
    DMA_Controller* controller = &sys->DMA9_Controller;

    s8 prevChan = controller->CurChannel;

    if (!controller->Active) controller->TrueActive = false;

    // if no channel is selected, or we are going to submit a read cycle, then we try to find the highest priority channel
    if ((controller->CurChannel < 0) || !sys->DMA9[controller->CurChannel].Write)
    {
        controller->CurChannel = stdc_trailing_zeros(controller->ActiveMask); // lowest id wins
        if (controller->CurChannel == 32) controller->CurChannel = -1;
    }

    // if no channel active submit an idle cycle
    if (controller->CurChannel < 0)
    {
        // TODO: i can't quite tell if this should split bursts or not
        // i'm missing some detail here...
        req->Type = HTRANS_IDLE;
        return;
    }

    DMA_Channel* channel = &sys->DMA9[controller->CurChannel];

    if ((prevChan != controller->CurChannel) || ((channel->SubmitCur == 0) && !channel->Write)) controller->NonSequential = true;

    if (channel->Write)
    {
        req->Addr = channel->Latched_DstAddr;
        req->WrData = channel->RData;
        req->Write = true;
        channel->Latched_DstAddr = (channel->Latched_DstAddr + channel->DstInc) & channel->DstAddrMask;
        channel->SubmitCur++;
        channel->Latched_NumWords--;
    }
    else
    {
        req->Addr = channel->Latched_SrcAddr;
        channel->Latched_SrcAddr = (channel->Latched_SrcAddr + channel->SrcInc) & channel->SrcAddrMask;

        controller->LastReadStart = now;
    }

    req->Prot = (AHB_HPROT){.Data = true};
    req->Size = (channel->Latched_Width32 ? HSIZE_32 : HSIZE_16);
    req->Type = (controller->NonSequential ? HTRANS_NONSEQ : HTRANS_SEQ);

    controller->NonSequential = false;

    channel->Write ^= 1;

    if (channel->SubmitCur >= channel->SubmitMax)
    {
        controller->ActiveMask &= ~((typeof(controller->ActiveMask))1 << controller->CurChannel);
    }
}

bool DMA9_GrantCB(Console* sys, timestamp now)
{
    DMA_Controller* controller = &sys->DMA9_Controller;

    // submit another request if the controller is still active
    if (controller->Active)
    {
        sys->DMA9_Controller.Active = true;
        BusReq req = {
            .Man9 = MAN9_DMA,
            .CB = CB9_DMA,
        };

        AHB_SchedReq(sys, &req, now);

        // dma controller seems to hold hreq for one extra cycle
        if (sys->DMA9_Controller.RequestQueue == 0)
        {
            controller->Active = false;
        }
        else sys->DMA9_Controller.RequestQueue--;
        return false;
    }
    // dma jank: this is an attempt to model the fact that hreq is seemingly held for one cycle too long?
    // if the last read only takes 1 cycle, then the request is commited to
    // if the last read had waitstates then the request is dropped before it is sampled by the arbiter
    // TODO: this is still kinda hackily implemented
    return ((now - controller->LastReadStart) > DSClk33(1));
}

void DMA9_InitChannel(Console* sys, u8 id, timestamp now)
{
    DMA_Channel* cur = &sys->DMA9[id];

    if (cur->Latched_NumWords <= 0)
    {
        // CHECKME: idk, where and when things are latched needs testing.
        if (cur->CR.SourceCR == 3) cur->Latched_SrcAddr = cur->SrcAddr;

        if (cur->CR.DestCR == 3) cur->Latched_DstAddr = cur->DstAddr;
        if (cur->CR.Width32)
        {
            cur->Latched_SrcAddr &= ~3;
            cur->Latched_DstAddr &= ~3;
        }

        cur->Latched_NumWords = cur->NumWords;
        cur->Latched_Width32 = cur->CR.Width32; // idk
    }

    cur->SubmitCur = 0;
    cur->SubmitMax = cur->Latched_NumWords;
    if (cur->CurrentMode == DMAStart_3DFIFO)
        DS_CLAMP(cur->SubmitMax, >, 112)

    cur->CompleteCur = 0;
    cur->CompleteMax = cur->SubmitMax*2;

    sys->DMA9_Controller.RequestQueue += cur->SubmitMax*2;

    cur->Write = false;

    // activate channel with 1 cycle delay
    Sched_AddEvent(sys, now+DSClkSys(1, false), Evt_DMA90Activate+id);

    // start dma controller up
    if (!sys->DMA9_Controller.TrueActive)
    {
        sys->DMA9_Controller.TrueActive = true;
        BusReq req = {
            .Man9 = MAN9_DMA,
            .CB = CB9_DMA,
        };
        AHB_SchedReq(sys, &req, now);
        sys->DMA9_Controller.RequestQueue--;
    }
    sys->DMA9_Controller.Active = true;
}

void DMA9_ActivateChannel(Console* sys, u8 id)
{
    sys->DMA9_Controller.ActiveMask |= (1 << id);
}

u32 DMA_IOReadHandler(DMA_Channel* channels, u32 addr)
{
    addr &= 0xFC;
    addr -= 0xB0;
    int channel = (addr / 4) / 3;
    int reg = (addr / 4) % 3;

    DMA_Channel* cur = &channels[channel];

    switch(reg)
    {
    case 0: // source address
    {
        return cur->SrcAddr;
    }
    case 1: // destination address
    {
        return cur->DstAddr;
    }
    case 2: // control register
    {
        return cur->CR.Raw;
    }
    default:
        return 0;
    }
}

void DMA9_IOWriteHandler(Console* sys, timestamp now, DMA_Channel* channels, u32 addr, u32 val, u32 mask)
{
    addr &= 0xFC;
    addr -= 0xB0;
    u8 id = (addr / 4) / 3;
    u8 reg = (addr / 4) % 3;

    DMA_Channel* cur = &channels[id];

    switch(reg)
    {
    case 0: // source address
    {
        mask &= 0x0FFFFFFE;

        MaskedWrite(cur->SrcAddr, val, mask);
        break;
    }
    case 1: // destination address
    {
        mask &= 0x0FFFFFFE;

        MaskedWrite(cur->DstAddr, val, mask);
        break;
    }
    case 2: // control register
    {
        union DMA_CR oldcr = cur->CR;
        MaskedWrite(cur->CR.Raw, val, mask);
        cur->NumWords = (cur->CR.NumWords ? cur->CR.NumWords : 0x200000);

        if (oldcr.Enable ^ cur->CR.Enable)
        {
            if (cur->CR.Enable == true)
            {
                // starting dma channel
                DMA9_Enable(sys, cur, id, now+DSClkSys(3, sys->AGB));
            }
            else
            {
                cur->SubmitCur = 0;
                cur->SubmitMax = 0;
                //LogPrint(LOG_UNIMP | LOG_DMA, "UNIMP: Stopping DMA9\n");
                // stopping dma channel
                // TODO: allegedly under specific circumstances this can lock up the bus?
            }
        }
        break;
    }
    }
}

void DMA7_IOWriteHandler(Console* sys, timestamp now, DMA_Channel* channels, u32 addr, u32 val, const u32 mask)
{
    addr &= 0xFC;
    addr -= 0xB0;
    u8 id = (addr / 4) / 3;
    u8 reg = (addr / 4) % 3;

    DMA_Channel* cur = &channels[id];

    switch(reg)
    {
    case 0: // source address
    {
        val &= ((id == 0) ? 0x07FFFFFE : 0x0FFFFFFE);

        MaskedWrite(cur->SrcAddr, val, mask);
        break;
    }
    case 1: // destination address
    {
        val &= ((id == 3) ? 0x0FFFFFFE : 0x07FFFFFE);

        MaskedWrite(cur->DstAddr, val, mask);
        break;
    }
    case 2: // control register
    {
        if (sys->AGB) val &= ((id == 3) ? 0xFFE0FFFF : 0xF7E03FFF);
        else          val &= ((id == 3) ? 0xF7E0FFFF : 0xF7E03FFF);

        union DMA_CR oldcr = cur->CR;
        MaskedWrite(cur->CR.Raw, val, mask);
        cur->NumWords = (cur->CR.NumWords ? cur->CR.NumWords : ((id == 3) ? 0x10000 : 0x4000));

        if (oldcr.Enable ^ cur->CR.Enable)
        {
            if (cur->CR.Enable == true)
            {
                // starting dma channel
                DMA7_Enable(sys, cur, id, now+DSClkSys(3, sys->AGB));
            }
            else
            {
                cur->SubmitCur = 0;
                cur->SubmitMax = 0;
                //LogPrint(LOG_UNIMP | LOG_DMA, "UNIMP: Stopping DMA7\n");
                // stopping dma channel
                // TODO: allegedly under specific circumstances this can lock up the bus?
            }
        }
        break;
    }
    }
}
