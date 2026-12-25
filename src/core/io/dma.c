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
            controller->InitList |= (1 << (i + DMA7_NormalBase));
            Sched_AddEvent(sys, start, Evt_DMA70Init + i);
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
            controller->InitList |= (1 << (id + DMA7_NormalBase));
            Sched_AddEvent(sys, start, Evt_DMA70Init + id);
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

    controller->InitList |= (1 << (id+DMA7_SoundCapBase));
    Sched_AddEvent(sys, start, Evt_DMA7CAP0Init + id);
}

void StartSoundDMA(Console* sys, u8 id, timestamp start)
{
    DMA_Channel* cur = &sys->DMA7[id+DMA7_SoundBase];
    DMA_Controller* controller = &sys->DMA7_Controller;

    if (!cur->CR.Enable) return;
    if (cur->CompleteCur != cur->CompleteMax) // CHECKME
        return LogPrint(LOG_DMA|LOG_ODD, "DMA SND: channel already going??? errchan:%"PRIu8" chanmode: %s\n", id, DMA_StartModes_Names[cur->CurrentMode]);

    controller->InitList |= (1 << (id+DMA7_SoundBase));
    Sched_AddEvent(sys, start, Evt_DMA7SND0Init + id);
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

void DMA7_Step(Console* sys, const BusReq* req, u32 rdata, timestamp now)
{
    DMA_Controller* controller = &sys->DMA7_Controller;

    if (controller->CurChannel >= 0)
    {
        DMA_Channel* channel = &sys->DMA7[controller->CurChannel];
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
                    Sched_AddEventIfEarlier(sys, now, Evt_IRQ7_DMA0 + (controller->CurChannel-DMA7_NormalBase)); // checkme: delay
            }

            if ((channel->CurrentMode == DMAStart_Audio) && (sys->SoundChannels[controller->CurChannel-DMA7_SoundBase].FIFO_Bytes <= 16) && channel->CR.Enable)
                channel->QueuedRestart = true;

            if (channel->QueuedRestart && channel->CR.Enable)
            {
                channel->QueuedRestart = false;
                controller->InitList |= ((typeof(controller->InitList))1 << controller->CurChannel);
                Sched_AddEvent(sys, now, Evt_DMA7CAP0Init + controller->CurChannel);
            }
            else channel->QueuedRestart = false;
        }

        if ((channel->CurrentMode == DMAStart_Audio) && req->Write)
            SoundFIFO_Fill(sys, channel->RData, controller->CurChannel-DMA7_SoundBase); // spaghetti...


        if ((channel->CurrentMode == DMAStart_AudioCap) && !req->Write)
        {
            u8* fifoptr = &sys->SoundCaptures[controller->CurChannel-DMA7_SoundCapBase].FIFOPtr;
            u32* fifo = &sys->SoundCaptures[controller->CurChannel-DMA7_SoundCapBase].FIFO[0].Raw;

            channel->RData = fifo[*fifoptr];
            *fifoptr += 1;
            *fifoptr %= countof(sys->SoundCaptures[controller->CurChannel-DMA7_SoundCapBase].FIFO);
        }
    }

    BusReq newReq = {.Man7 = MAN7_DMA, .CB = CB7_DMA};

    s8 prevChan = controller->CurChannel;

    // if no channel is selected, or we are going to submit a read cycle, then we try to find the highest priority channel
    if ((controller->CurChannel < 0) || !sys->DMA7[controller->CurChannel].Write)
    {
        controller->CurChannel = stdc_trailing_zeros(controller->ActiveList); // lowest id wins
        if (controller->CurChannel == 32) controller->CurChannel = -1;
    }

    // step active dma channel

    bool wasActive = controller->ActiveList;
    // if no channel active submit an idle cycle
    if (controller->CurChannel < 0)
    {
        // TODO: i can't quite tell if this should split bursts or not
        // i'm missing some detail here...
        newReq.Type = HTRANS_IDLE;
    }
    else
    {
        DMA_Channel* channel = &sys->DMA7[controller->CurChannel];

        if ((prevChan != controller->CurChannel) || ((channel->SubmitCur == 0) && !channel->Write)) controller->NonSequential = true;

        if (channel->Write)
        {
            if (channel->CurrentMode == DMAStart_Audio)
            {
                newReq.Type = HTRANS_BUSY;
            }
            else
            {
                newReq.WrData = channel->RData;
                newReq.Type = (controller->NonSequential ? HTRANS_NONSEQ : HTRANS_SEQ);
                controller->NonSequential = false;
                newReq.Addr = channel->Latched_DstAddr;
                channel->Latched_DstAddr = (channel->Latched_DstAddr + channel->DstInc) & channel->DstAddrMask;
            }
            newReq.Write = true;
            channel->SubmitCur++;
            channel->Latched_NumWords--;
        }
        else
        {
            if (channel->CurrentMode == DMAStart_AudioCap)
            {
                newReq.Type = HTRANS_BUSY;
            }
            else
            {
                if (sys->AGB && (channel->Latched_SrcAddr < 0x02000000))
                    newReq.Type = HTRANS_BUSY; // gba has weird open bus handling idk
                else
                {
                    newReq.Type = (controller->NonSequential ? HTRANS_NONSEQ : HTRANS_SEQ);
                    controller->NonSequential = false;
                }
                newReq.Addr = channel->Latched_SrcAddr;
                channel->Latched_SrcAddr = (channel->Latched_SrcAddr + channel->SrcInc) & channel->SrcAddrMask;
            }
        }

        newReq.Prot = (AHB_HPROT){.Data = true};
        newReq.Size = (channel->Latched_Width32 ? HSIZE_32 : HSIZE_16);

        channel->Write ^= 1;

        if (channel->SubmitCur >= channel->SubmitMax)
        {
            controller->ActiveList &= ~((typeof(controller->ActiveList))1 << controller->CurChannel);
        }
    }

    // submit another request if the controller is still active
    if (wasActive || controller->InitList)
    {
        Bus7_SchedReq(sys, &newReq, now);
    }
    controller->Active = wasActive || controller->InitList;
}

void DMA7_InitChannel(Console* sys, u8 id, timestamp now)
{
    DMA_Channel* cur = &sys->DMA7[id];

    if (cur->Latched_NumWords <= 0)
    {
        // CHECKME: idk, where and when things are latched needs testing.
        if (cur->CR.SourceCR == 3) cur->Latched_SrcAddr = cur->SrcAddr;

        if ((cur->CurrentMode == DMAStart_AGBAudioA)
         || (cur->CurrentMode == DMAStart_AGBAudioB))
        {
            // gba sound mode overrides these settings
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

            // checkme: only tested on arm9, and at least there game card dma is really weird,
            // and sometimes doesn't seem to do any read/writes when misused?
            // (eg. when the dma doesn't read from the card output fifo)
            if (cur->CurrentMode == DMAStart_NTRCard)
                cur->Latched_NumWords = 1;
            else
                cur->Latched_NumWords = cur->NumWords;
            cur->Latched_Width32 = cur->CR.Width32; // idk
        }
    }

    cur->SubmitCur = 0;
    cur->SubmitMax = cur->Latched_NumWords;

    // nds sound dma modes have a max of 4
    // (TODO: are they actually just forced to always do bursts with lengths of 4)
    if (cur->CurrentMode == DMAStart_Audio)
        DS_CLAMP(cur->SubmitMax, >, 4)
    if (cur->CurrentMode == DMAStart_AudioCap)
        DS_CLAMP(cur->SubmitMax, >, 4)

    cur->CompleteCur = 0;
    cur->CompleteMax = cur->SubmitMax*2;

    cur->Write = false;

    sys->DMA7_Controller.InitList &= ~(1 << id);

    // activate channel with 1 cycle delay
    Sched_AddEvent(sys, now+DSClkSys(1, sys->AGB), Evt_DMA7CAP0Activate+id);

    // start dma controller up
    if (!sys->DMA7_Controller.Active)
    {
        BusReq req = {
            .Man7 = MAN7_DMA,
            .CB7 = CB7_DMA,
            .Type = HTRANS_IDLE,
        };
        Bus7_SchedReq(sys, &req, now);
    }
    sys->DMA7_Controller.Active = true;
}

void DMA7_ActivateChannel(Console* sys, u8 id)
{
    sys->DMA7_Controller.ActiveList |= (1 << id);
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
        controller->CurChannel = stdc_trailing_zeros(controller->ActiveList); // lowest id wins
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
        controller->ActiveList &= ~((typeof(controller->ActiveList))1 << controller->CurChannel);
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
        // checkme: game card dma is really weird, and sometimes doesn't seem to do any read/writes when misused?
        // (eg. when the dma doesn't read from the card output fifo)
        if (cur->CurrentMode == DMAStart_NTRCard)
            cur->Latched_NumWords = 1;
        else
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
    sys->DMA9_Controller.ActiveList |= (1 << id);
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
