#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_timer.h>

#include "core/utils.h"
#include "core/console.h"
#include "gamepak.h"




bool GamePak_Init(GamePak* pak, GamePakCfg* cfg)
{
    pak->Inserted = cfg->Inserted;
    if (!pak->Inserted) return true;

    // INIT ROM
    size_t romSize = (size_t)1<<cfg->ROMChipSize;
    pak->ROMSize = romSize >> 1;

    if ((pak->ROM = malloc(romSize)) == NULL)
    {
        LogPrint(LOG_ALWAYS, "Malloc failure in pak init\n");
        return false;
    }
    memset(pak->ROM, cfg->ROMPaddingByte, romSize);

    SDL_IOStream* rom;
    if ((rom = SDL_IOFromFile(cfg->ROMPath, "rb")) == NULL)
    {
        LogPrint(LOG_ALWAYS, "Could not open rom: %s\n%s", cfg->ROMPath, SDL_GetError());

        free(pak->ROM);
        return false;
    }

    size_t romBytes = SDL_ReadIO(rom, pak->ROM, romSize);
    if ((romBytes != romSize) && (SDL_GetIOStatus(rom) != SDL_IO_STATUS_EOF))
        LogPrint(LOG_ALWAYS, "ROM File read error: %s\n", SDL_GetError());

    LogPrint(LOG_ALWAYS, "Read %zu bytes of ROM\n", romBytes);

    if (!SDL_CloseIO(rom))
        LogPrint(LOG_ALWAYS, "ROM File close error: %s\n", SDL_GetError());

    // INIT RAM

    switch (cfg->EEPROMMapping)
    {
    case GamePakEepMapping_None:
        pak->EEPROMBegin = u32_max;
        goto skipEEP;
    case GamePakEepMapping_Lo:
        pak->EEPROMBegin = 0x800000; // upper half of addr space
        break;
    case GamePakEepMapping_Hi:
        pak->EEPROMBegin = 0xFFFF80; // upper 256 bytes
        break;
    }

    {
        size_t eepSize = (size_t)1<<cfg->EEPROMChipSize;
        pak->EEPROMSize = eepSize/8;
        if ((pak->EEPROM = malloc(eepSize)) == NULL)
        {
            LogPrint(LOG_ALWAYS, "Could not allocate RAM for Game Card EEPROM\n");
            goto eepFail;
        }
        memset(pak->EEPROM, 0xFF, eepSize); // citation needed?

        SDL_IOStream* eep;
        {
            pak->SavFolder = malloc(strlen(cfg->FolderPath)+sizeof(DSSavFolder));
            strcpy(pak->SavFolder, cfg->FolderPath);
            strcat(pak->SavFolder, DSSavFolder);

            char savPath[strlen(pak->SavFolder)+sizeof(DSEepromFile)];
            strcpy(savPath, pak->SavFolder);
            strcat(savPath, DSEepromFile);

            if ((eep = SDL_IOFromFile(savPath, "rb")) == NULL)
            {
                LogPrint(LOG_ALWAYS, "Could not open EEPROM: %s\n%s", savPath, SDL_GetError());

                free(pak->EEPROM);
                goto eepFail;
            }
        }

        size_t eepBytes = SDL_ReadIO(eep, pak->EEPROM, eepSize);
        if ((eepBytes != eepSize) && (SDL_GetIOStatus(eep) != SDL_IO_STATUS_EOF))
            LogPrint(LOG_ALWAYS, "EEPROM File read error: %s\n", SDL_GetError());

        LogPrint(LOG_ALWAYS, "Read %zu bytes of EEPROM\n", eepBytes);

        if (!SDL_CloseIO(eep))
            LogPrint(LOG_ALWAYS, "EEPROM File close error: %s\n", SDL_GetError());

        if (false)
        {
            eepFail:
            free(pak->ROM);
            return false;
        }
    }
    skipEEP:

    // SRAM BUS
    pak->SRAMType = cfg->SRAMType;

    size_t sramSize = (size_t)1<<cfg->SRAMChipSize;
    pak->SRAMSize = sramSize;
    if (cfg->SRAMType != GamePakSRAM_None)
    {
        if ((pak->SRAM = malloc(sramSize)) == NULL)
        {
            LogPrint(LOG_ALWAYS, "Could not allocate RAM for Game Card SRAM\n");
            goto sramFail;
        }
        memset(pak->SRAM, 0xFF, sramSize);

        SDL_IOStream* sram;
        {
            if (pak->SavFolder == NULL)
            {
                pak->SavFolder = malloc(strlen(cfg->FolderPath)+sizeof(DSSavFolder));
                strcpy(pak->SavFolder, cfg->FolderPath);
                strcat(pak->SavFolder, DSSavFolder);
            }

            char savPath[strlen(pak->SavFolder)+sizeof(DSSavFile)];
            strcpy(savPath, pak->SavFolder);
            strcat(savPath, DSSavFile);

            if ((sram = SDL_IOFromFile(savPath, "rb")) == NULL)
            {
                LogPrint(LOG_ALWAYS, "Could not open SRAM: %s\n%s", savPath, SDL_GetError());

                free(pak->SRAM);
                goto sramFail;
            }
        }

        size_t sramBytes = SDL_ReadIO(sram, pak->SRAM, sramSize);
        if ((sramBytes != sramSize) && (SDL_GetIOStatus(sram) != SDL_IO_STATUS_EOF))
            LogPrint(LOG_ALWAYS, "SRAM File read error: %s\n", SDL_GetError());

        LogPrint(LOG_ALWAYS, "Read %zu bytes of SRAM\n", sramBytes);

        if (!SDL_CloseIO(sram))
            LogPrint(LOG_ALWAYS, "SRAM File close error: %s\n", SDL_GetError());

        if (false)
        {
            sramFail:
            free(pak->ROM);
            return false;
        }
    }

    switch (pak->SRAMType)
    {
    case GamePakSRAM_None: break;
    case GamePakSRAM_SRAM: break;
    case GamePakSRAM_Flash:
    {
        pak->FlashChipID[0] = cfg->FlashChipID & 0xFF;
        pak->FlashChipID[1] = (cfg->FlashChipID >> 8) & 0xFF;
        pak->FlashType = cfg->GamePakFlashType;
        break;
    }
    }
    return true;
}

void GamePakSRAM_SetDirty(GamePak* pak)
{
    if (!pak->SRAMDirty)
    {
        pak->SRAMDirty = true;
        pak->SRAMDirtyCycle = SDL_GetPerformanceCounter() + (SDL_GetPerformanceFrequency() * 10);
    }
}

bool GamePakSRAM_FlushToDisk(GamePak* pak, u8** outbuf, u64* size, bool force)
{
    if (pak->SRAMDirty && (force || (SDL_GetPerformanceCounter() >= pak->SRAMDirtyCycle)))
    {
        *outbuf = pak->SRAM;
        *size = pak->SRAMSize;
        pak->SRAMDirty = false;
        return true;
    }
    return false;
}

void GamePakEEPROM_SetDirty(GamePak* pak)
{
    if (!pak->EEPROMDirty)
    {
        pak->EEPROMDirty = true;
        pak->EEPROMDirtyCycle = SDL_GetPerformanceCounter() + (SDL_GetPerformanceFrequency() * 10);
    }
}

bool GamePakEEPROM_FlushToDisk(GamePak* pak, u64** outbuf, u64* size, bool force)
{
    if (pak->EEPROMDirty && (force || (SDL_GetPerformanceCounter() >= pak->EEPROMDirtyCycle)))
    {
        *outbuf = pak->EEPROM;
        *size = pak->EEPROMSize*8;
        pak->EEPROMDirty = false;
        return true;
    }
    return false;
}

void GamePak_Cleanup(GamePak* pak)
{
    switch(pak->SRAMType)
    {
    case GamePakSRAM_None: break;
    case GamePakSRAM_Flash: 
    case GamePakSRAM_SRAM:
        free(pak->SRAM);
        break;
    }
    free(pak->SavFolder);
    free(pak->ROM);
}

void GamePak_EEPROMCmdFinalize(GamePak* pak)
{
    const u8 len = pak->EEPROM_CmdInLen;
    alignas(16) const u128 cmdlist = pak->EEPROM_CmdInBuf;

    // reset command buffers
    pak->EEPROM_CmdInLen = 0;
    pak->EEPROM_CmdOutBuf = (u128)1<<127;
    pak->EEPROM_CmdInBuf = 0;

    if (len == 0) return; // no cmd submitted

    if (len > 127 || (len < 2)) goto garbage; // prevent ub

    u8 cmd = cmdlist >> (len-1) & 0x3;

    switch(cmd)
    {
    case 0b00: case 0b01: goto garbage;

    case 0b10: // write command
    {
        u32 addr = (cmdlist & (((u128)1<<(len-1))-1)) >> (2+64);
        u64 data = ((cmdlist & (((u128)1<<(64+2))-1)) >> 2);
        if (addr >= pak->EEPROMSize)
        {
            LogPrint(LOG_PAK, "Garbage eeprom write addr: %08"PRIX32" %08zX\n", addr, pak->EEPROMSize);
            goto garbage;
        }

        pak->EEPROM[addr] = data;
        GamePakEEPROM_SetDirty(pak);
        break;
    }
    case 0b11: // read command
    {
        u32 addr = (cmdlist & (((u128)1<<(len-1))-1)) >> 2;
        if (addr >= pak->EEPROMSize)
        {
            LogPrint(LOG_PAK, "Garbage eeprom read addr: %08"PRIX32" %08zX\n", addr, pak->EEPROMSize);
            goto garbage;
        }

        pak->EEPROM_CmdOutBuf = (u128)pak->EEPROM[addr] << 60;
        break;
    }
    }

    return;
    garbage:
    return LogPrint(LOG_PAK, "Garbage eeprom cmd submission: len: %"PRIu8" buffer: %08"PRIX64"%08"PRIX64"\n", len, (u64)(cmdlist >> 64), (u64)cmdlist);
}

u16 GamePak_EEPROMRead(GamePak* pak)
{
    u16 out = (pak->EEPROM_CmdOutBuf >> 127) & 1;
    pak->EEPROM_CmdOutBuf <<= 1;
    return out;
}

void GamePak_EEPROMWrite(GamePak* pak, u16 val)
{
    pak->EEPROM_CmdInBuf |= val & 1;
    pak->EEPROM_CmdInBuf <<= 1;

    pak->EEPROM_CmdInLen++;
}

u16 GamePak_ROMRead(GamePak* pak, u32 addr)
{
    // check if access is to GPIO ports
    if (((addr <= 0x64) && (addr >= 0x62)) // address range check
        && (pak->GPIO.Present && pak->GPIO.ReadEnable))
    {
        LogPrint(LOG_PAK|LOG_UNIMP, "UNIMP: Game Pak GPIO Read. %06"PRIX32"\n", addr);
        return 0;// TODO: GPIO
    }

    // TODO: ROM banking?
    if (addr >= pak->ROMSize)
    {
        if (pak->ROMSize == 0) // rom absent
        {
            return addr & 0xFFFF; // TODO: improve open bus
        }
        else // rom present
        {
            LogPrint(LOG_PAK|LOG_UNIMP, "Reading past end of Game Pak ROM? Addr: %06"PRIX32" Size: %06zX\n", addr, pak->ROMSize);
            return addr & 0xFFFF; // seems to return garbage? TODO: improve
        }
    }

    return pak->ROM[addr];
}

void GamePak_ROMWrite(GamePak* pak, u32 addr, u16 val)
{
    // speculation:
    // byte writes are either rejected by the interface, or mirrored? (or only update part of the halfword?)
    // game pak does not have a byte enable signal, so it likely can't support actual byte accesses.
    // word writes are either split into two halfword writes or one of them is ignored?

    // check if access is to GPIO ports
    if (((addr <= 0x64) && (addr >= 0x62)) // address range check
        && (pak->GPIO.Present))
    {
        LogPrint(LOG_PAK|LOG_UNIMP, "UNIMP: Game Pak GPIO Write. Addr:%06"PRIX32", Val:%04"PRIX16"\n", addr, val);
        return; // TODO: GPIO
    }

    // its *read only* memory, dingus
    LogPrint(LOG_PAK|LOG_ODD, "Writing to Game Pak ROM? Addr:%06"PRIX32" Size:%08zX, Val:%04"PRIX16"\n", addr, pak->ROMSize, val);
    return;
}

u8 GamePak_SRAMRead(GamePak* pak, const u16 addr)
{
    if (pak->SRAMType == GamePakSRAM_None) return 0xFF;
    if (pak->FlashChipIDMode)
    {
        if (addr > 1)
        {
            LogPrint(LOG_PAK|LOG_UNIMP, "What happens when you read an addr > 1 in Game Pak flash chip id mode? Addr:%05"PRIX16"\n", addr);
        }
        return pak->FlashChipID[addr & 1];
    }
    size_t actualaddr = addr | pak->SRAMBankOffs;
    if (actualaddr >= pak->SRAMSize)
    {
        if (pak->SRAMSize == 0) // sram absent
        {
            return 0xFF;
        }
        else // sram present
        {
            LogPrint(LOG_PAK|LOG_UNIMP, "Reading past end of Game Pak SRAM? Addr:%05zX Size:%05zX\n", actualaddr, pak->SRAMSize);
            return 0xFF;
        }
    }
    return pak->SRAM[actualaddr];
}

void GamePak_FlashCmdSubmit(GamePak* pak, const u16 addr, const u8 val)
{
    size_t actualaddr = addr | pak->SRAMBankOffs;
    switch(pak->FlashCmdProg)
    {
    case GPFCmdProg_Begin:
    {
        if (addr == 0x5555)
        {
            if (val == 0xAA)
            {
                pak->FlashCmdProg = GPFCmdProg_Begin2;
                return;
            }
            else if (val == GPFCmd_TerminateCmd)
            {
                LogPrint(LOG_PAK|LOG_UNIMP, "Game Pak Macronix Flash: Terminate Command? Software thinks cmd failed?\n");
                pak->FlashCmdProg = GPFCmdProg_Begin;
                return;
            }
        }
        break;
    }
    case GPFCmdProg_Begin2:
    {
        if ((addr == 0x2AAA) && (val == 0x55))
        {
            pak->FlashCmdProg = (pak->FlashErasePrefixed ? GPFCmdProg_EraseCmdEntry : GPFCmdProg_CmdEntry); // checkme: idk how this actually works??
            pak->FlashErasePrefixed = false;
            return;
        }
        break;
    }
    case GPFCmdProg_CmdEntry:
    {
        if (addr == 0x5555)
        {
            switch((GamePakFlashCmds)val)
            {
            case GPFCmd_ErasePrefix:
            {
                pak->FlashErasePrefixed = true;
                pak->FlashCmdProg = GPFCmdProg_Begin;
                return;
            }
            case GPFCmd_ChipIDEnable:
            {
                pak->FlashChipIDMode = true;
                pak->FlashCmdProg = GPFCmdProg_Begin;
                return;
            }
            case GPFCmd_TerminateCmd:
            {
                pak->FlashChipIDMode = false;
                pak->FlashCmdProg = GPFCmdProg_Begin;
                return;
            }
            case GPFCmd_Write:
            {
                pak->FlashCmdProg = GPFCmdProg_WriteDataBase;
                return;
            }
            case GPFCmd_SwitchBank:
            {
                pak->FlashCmdProg = GPFCmdProg_BankEntry;
                return;
            }
            default: break;
            }
        }
        break;
    }
    case GPFCmdProg_EraseCmdEntry: // erase queued?
    {
        switch((GamePakFlashCmds)val)
        {
        case GPFCmd_EraseAll:
        {
            if (addr == 0x5555)
            {
                pak->FlashCmdProg = GPFCmdProg_Begin;
                // TODO: timings
                memset(pak->SRAM, 0xFF, pak->SRAMSize);

                GamePakSRAM_SetDirty(pak);
                return;
            }
            break;
        }
        case GPFCmd_EraseSector:
        {
            if ((actualaddr < pak->SRAMSize) && (pak->FlashType != GamePakFlash_Atmel))
            {
                pak->FlashCmdProg = GPFCmdProg_Begin;
                // TODO: timings
                memset(&pak->SRAM[actualaddr & ~(KiB(4)-1)], 0xFF, KiB(4));

                GamePakSRAM_SetDirty(pak);
                return;
            }
            break;
        }
        default: break;
        }
        break;
    }
    case GPFCmdProg_BankEntry: // bank switch
    {
        if (val * KiB(64) < pak->SRAMSize)
        {
            pak->SRAMBankOffs = val * KiB(64);
            pak->FlashCmdProg = GPFCmdProg_Begin;
            return;
        }
        break;
    }
    case GPFCmdProg_WriteDataBase ... (GPFCmdProg_WriteDataBase + 127): // expecting data for a write
    {
        if (actualaddr < pak->SRAMSize)
        {
            if (pak->FlashType == GamePakFlash_Atmel) // erase and write 128 bytes
            {
                // misalignment handling is a guess
                pak->SRAM[(actualaddr & ~(128-1)) + (pak->FlashCmdProg-GPFCmdProg_WriteDataBase)] = val;

                if (pak->FlashCmdProg == (GPFCmdProg_WriteDataBase+127))
                {
                    pak->FlashCmdProg = GPFCmdProg_Begin;
                }
                else pak->FlashCmdProg++;

                GamePakSRAM_SetDirty(pak);
                return;
            }
            else
            {
                pak->SRAM[actualaddr] &= val; // functions as a bitwise AND...?
                pak->FlashCmdProg = GPFCmdProg_Begin;

                GamePakSRAM_SetDirty(pak);
                return;
            }
        }
        break;
    }
    }
    LogPrint(LOG_PAK|LOG_UNIMP, "Nonsense Game Pak Flash Cmd Submission: Addr:%05zX Val:%02"PRIX8" Prog:%"PRIi8" Type:%"PRIi8"\n", actualaddr, val, pak->FlashCmdProg, pak->FlashType);
    pak->FlashCmdProg = GPFCmdProg_Begin;
    pak->FlashErasePrefixed = false;
}

void GamePak_SRAMWrite(GamePak* pak, const u16 addr, const u8 val)
{
    switch(pak->SRAMType)
    {
    case GamePakSRAM_None:
    {
        break;
    }
    case GamePakSRAM_SRAM:
    {
        if (addr >= pak->SRAMSize)
        {
            LogPrint(LOG_PAK|LOG_UNIMP, "Writing past end of Game Pak SRAM? Addr: %05"PRIX16" Val:%02"PRIX8" Size: %05zX\n", addr, val, pak->SRAMSize);
        }
        else
        {
            pak->SRAM[addr] = val;

            GamePakSRAM_SetDirty(pak);
        }
        break;
    }
    case GamePakSRAM_Flash:
    {
        GamePak_FlashCmdSubmit(pak, addr, val);
        break;
    }
    }
}

#define romsel (pak->ROM_CSel)
#define eepsel (pak->EEPROM_CSel)
#define ramsel (pak->RAM_CSel)
#define readsel (pak->Read_Sel)
#define writesel (pak->Write_Sel)
void GamePak_Step(BusGamePak* bus, GamePak* pak)
{
    if (!pak->Inserted) return;

    // toggle rom chip select
    if (pak->ROM_CSel != bus->ROM_CSel)
    {
        pak->ROM_CSel = bus->ROM_CSel;

        if (romsel) // TODO: what the hell happens to the high address lanes, since those aren't reused for data out?
            pak->LatchedAddr_Full = bus->Addr_Full;
    }

    // toggle eeprom chip select
    if (pak->EEPROM_CSel != (romsel && (pak->LatchedAddr_Full >= pak->EEPROMBegin)))
    {
        pak->EEPROM_CSel = (romsel && (pak->LatchedAddr_Full >= pak->EEPROMBegin));

        if (!eepsel) GamePak_EEPROMCmdFinalize(pak); // cmd complete
    }

    // toggle ram chip select
    if (pak->RAM_CSel != bus->RAM_CSel)
    {
        pak->RAM_CSel = bus->RAM_CSel;
    }

    if (ramsel && romsel)
        LogPrint(LOG_PAK|LOG_UNIMP, "GAMEPAK: RAM AND ROM CHIPSEL BOTH ACTIVE; EXPLODE???\n");

    bool stepaddr = false;
    if (pak->Read_Sel != bus->Read_Sel)
    {
        pak->Read_Sel = bus->Read_Sel;

        if (readsel)
        {
            if (romsel)
            {
                if (eepsel)  bus->ROM_Data = GamePak_EEPROMRead(pak);
                else         bus->ROM_Data = GamePak_ROMRead(pak, pak->LatchedAddr_Full);
            }
            else if (ramsel) bus->RAM_Data = GamePak_SRAMRead(pak, bus->Addr_Lo);
            else             LogPrint(LOG_PAK|LOG_UNIMP, "GAMEPAK: READ SIGNALED BUT NO CHIP SELECT HELD.\n");
        }
        else if (romsel) stepaddr = true;
    }

    if (pak->Write_Sel != bus->Write_Sel)
    {
        pak->Write_Sel = bus->Write_Sel;

        if (writesel)
        {
            if (romsel)
            {
                if (eepsel)  GamePak_EEPROMWrite(pak, bus->ROM_Data);
                else         GamePak_ROMWrite(pak, pak->LatchedAddr_Full, bus->ROM_Data);
            }
            else if (ramsel) GamePak_SRAMWrite(pak, bus->Addr_Lo, bus->RAM_Data);
            else             LogPrint(LOG_PAK|LOG_UNIMP, "GAMEPAK: WRITE SIGNALED BUT NO CHIP SELECT HELD.\n");
        }
        else if (romsel) stepaddr = true;
    }

    if ((readsel || writesel) && !(romsel || ramsel))
        LogPrint(LOG_PAK|LOG_UNIMP, "GAMEPAK: A DATA REQ ACTIVE BUT NO CHIP SELECT HELD; EXPLODE???\n");
    if (readsel && writesel)
        LogPrint(LOG_PAK|LOG_UNIMP, "GAMEPAK: READ AND WRITE SEL BOTH ACTIVE; EXPLODE???\n");

    // this does not step the upper address
    if (stepaddr) pak->LatchedAddr_Lo = (pak->LatchedAddr_Lo + 1) & 0xFFFF;
}


void GamePakBus_Reset(Console* sys)
{
    memset(&sys->BusGP, 0, sizeof(sys->BusGP));
    GamePak_Step(&sys->BusGP, &sys->GamePak);
    sys->BusGP.PBuf_AddrExpect = u32_max;
}

void GamePakBus_KillBurst(Console* sys, timestamp now [[maybe_unused]], bool a9)
{
    BusGamePak* bus = &sys->BusGP;
    if (!sys->AGB && (a9 == sys->ExtMemCR_Shared.GBAPakA7Access)) return;
    if (sys->AGB && (bus->PBuf_AddrExpect != u32_max)) return; // dont kill prefetcher

    bus->PBuf_FIFOFill = 0;
    bus->PBuf_FIFODrain = 0;
    bus->PBuf_NumCur = 0;
    bus->BurstActive = false;
    bus->ROM_CSel = false;
}

void GamePakROMPrefetcher_Kill(Console* sys)
{
    BusGamePak* bus = &sys->BusGP;

    if (bus->PBuf_AddrExpect != u32_max)
    {
        bus->PBuf_FIFOFill = 0;
        bus->PBuf_FIFODrain = 0;
        bus->PBuf_NumCur = 0;
        bus->PBuf_AddrExpect = u32_max;
        bus->BurstActive = false;
        bus->ROM_CSel = false;
        Sched_RemoveEvent(&sys->Sched, Evt_PakPrefetch);
    }
}

bool GamePakROMPrefetcher_Drain(Console* sys, timestamp now)
{
    BusGamePak* bus = &sys->BusGP;

    if (bus->PBuf_NumCur >= bus->PBuf_NumReq)
    {
#ifdef SANITYCHECK
        if (bus->PBuf_ADDRS[bus->PBuf_FIFODrain] != (((sys->Bus7.PipeFIFO[sys->Bus7.ReqActivePtr].Addr & ((sys->Bus7.PipeFIFO[sys->Bus7.ReqActivePtr].Size == HSIZE_32) ? ~3 : ~1))>>1) & 0xFFFFFF))
        {
            LogPrint(LOG_EMUBUG, "PREFETCHER ADDR MISMATCH: %08X %08X\n", bus->PBuf_ADDRS[bus->PBuf_FIFODrain], ((sys->Bus7.PipeFIFO[sys->Bus7.ReqActivePtr].Addr & ((sys->Bus7.PipeFIFO[sys->Bus7.ReqActivePtr].Size == HSIZE_32) ? ~3 : ~1))>>1) & 0xFFFFFF);
            Sched_AddEvent(sys, now, Evt_DebugBreak);
        }
#endif
        u32 rdata = bus->PBuf_FIFO[bus->PBuf_FIFODrain];
        bus->PBuf_FIFODrain += 1;
        bus->PBuf_FIFODrain %= countof(bus->PBuf_FIFO);


        if (bus->PBuf_NumReq == 2)
        {
            bus->PBuf_NumCur -= 2;
            bus->PBuf_AddrExpect += 2;
            rdata |= bus->PBuf_FIFO[bus->PBuf_FIFODrain] << 16;
            bus->PBuf_FIFODrain += 1;
            bus->PBuf_FIFODrain %= countof(bus->PBuf_FIFO);
        }
        else
        {
            bus->PBuf_NumCur -= 1;
            bus->PBuf_AddrExpect += 1;
            rdata |= rdata << 16;
        }
#ifdef SANITYCHECK
        if (!bus->waiting) CrashSpectacularly("FLOURP\n");
        bus->waiting = false;
#endif
        bus->PBuf_NumReq = 0xFF;
        Bus7_FinishTransfer(sys, rdata, true, now, false);
        return true;
    }
    return false;
}

void GamePakROMPrefetcher_Run(Console* sys, timestamp now)
{
    BusGamePak* bus = &sys->BusGP;
    GamePak* pak = &sys->GamePak;
    u8 ns [[maybe_unused]];
    u8 seq;
    switch(bus->PBuf_WaitStateCur)
    {
    case 0:
        ns  = GamePak_WaitStates[2][sys->ExtMemCR_AGB.PakROMTimingsNS0];
        seq = GamePak_WaitStates[3][sys->ExtMemCR_AGB.PakROMTimingsS0];
        break;
    case 1:
        ns  = GamePak_WaitStates[2][sys->ExtMemCR_AGB.PakROMTimingsNS1];
        seq = GamePak_WaitStates[4][sys->ExtMemCR_AGB.PakROMTimingsS1];
        break;
    case 2:
        ns  = GamePak_WaitStates[2][sys->ExtMemCR_AGB.PakROMTimingsNS2];
        seq = GamePak_WaitStates[5][sys->ExtMemCR_AGB.PakROMTimingsS2];
        break;
    }

    if (!bus->BurstActive) // nseq
    {
        // pull cs hi (in case it was low before?)
        // note: im not sure if anything on the arm7 bus can realistically trigger two ns cycles back to back
        // speculation: the lack of time to pull cs high could be why dma does weird shit to game pak?
        // ie. fixed/decrementing bursts / rom -> rom transfers
        // ...probably not that sounds like a really stupid problem to have and not fix
        // unless they just didn't give a shit, which is possible...
        bus->ROM_CSel = false;
        GamePak_Step(bus, pak);
        // pull cs lo (latch addr?)
        bus->Addr_Full = bus->PBuf_Addr;
        bus->ROM_CSel = true;
        GamePak_Step(bus, pak);
        // pull rd low (start read?)
        bus->Read_Sel = true;
        GamePak_Step(bus, pak);

        bus->PBuf_ADDRS[bus->PBuf_FIFOFill] = pak->LatchedAddr_Full;
        // pull rd high (incr addr?)
        bus->Read_Sel = false;
        GamePak_Step(bus, pak);
        // read data off bus
        bus->PBuf_FIFO[bus->PBuf_FIFOFill] = bus->ROM_Data;
        bus->PBuf_Addr+=1;

        bus->BurstActive = true;
    }
    else
    {
        // pull rd low (start read?)
        bus->Read_Sel = true;
        GamePak_Step(bus, pak);

        bus->PBuf_ADDRS[bus->PBuf_FIFOFill] = pak->LatchedAddr_Full;
        // pull rd high (incr addr?)
        bus->Read_Sel = false;
        GamePak_Step(bus, pak);
        // read data off bus
        bus->PBuf_FIFO[bus->PBuf_FIFOFill] = bus->ROM_Data;
        bus->PBuf_Addr+=1;
    }
    bus->PBuf_BusyTime = now + DSClk16(1);

    bus->PBuf_FIFOFill += 1;
    bus->PBuf_FIFOFill %= countof(bus->PBuf_FIFO);
    bus->PBuf_NumCur++;

    GamePakROMPrefetcher_Drain(sys, now);

    if (bus->PBuf_NumCur != countof(bus->PBuf_FIFO))
        Sched_AddEvent(sys, now+DSClk16(seq+1), Evt_PakPrefetch);
    else
        bus->PBuf_Running = false;
}

void GamePakBus_ROMHandler(Console* sys, timestamp now, u8 waitstate, bool agb, bool a9)
{
    u8 ns;
    u8 seq;
    if (agb)
    {
        switch(waitstate)
        {
        case 0:
            ns  = GamePak_WaitStates[2][sys->ExtMemCR_AGB.PakROMTimingsNS0];
            seq = GamePak_WaitStates[3][sys->ExtMemCR_AGB.PakROMTimingsS0];
            break;
        case 1:
            ns  = GamePak_WaitStates[2][sys->ExtMemCR_AGB.PakROMTimingsNS1];
            seq = GamePak_WaitStates[4][sys->ExtMemCR_AGB.PakROMTimingsS1];
            break;
        case 2:
            ns  = GamePak_WaitStates[2][sys->ExtMemCR_AGB.PakROMTimingsNS2];
            seq = GamePak_WaitStates[5][sys->ExtMemCR_AGB.PakROMTimingsS2];
            break;
        }
    }
    else
    {
        ns  = GamePak_WaitStates[0][a9 ? sys->ExtMemCR_9.GBAROMTimingsNS  : sys->ExtMemCR_7.GBAROMTimingsNS];
        seq = GamePak_WaitStates[1][a9 ? sys->ExtMemCR_9.GBAROMTimingsSeq : sys->ExtMemCR_7.GBAROMTimingsSeq];
    }
    BusReq* req = (a9 ? &sys->AHB9.Data : &sys->Bus7.PipeFIFO[sys->Bus7.ReqActivePtr]);
    BusGamePak* bus = &sys->BusGP;
    GamePak* pak = &sys->GamePak;

    u32 rdata = 0;
    if (!agb && (a9 == sys->ExtMemCR_Shared.GBAPakA7Access)) // unmapped
    {
        failure:
    }
    else
    {
        // checkme: does the gamepak interface support 32 bit writes?
        // i would assume so because of the ram cart addons, but that's not a guarantee.
        u32 addr = (req->Addr & (~req->Size /* dumb way to align addr for words */)) >> 1; // 16 bit addressable

        bool restart = !(addr & 0xFFFF); // 128 KiB boundaries are enforced by the gamepak interface

        if (req->Write)
        {
            if ((req->Size == HSIZE_8) && !agb) // byte writes are not permitted (nds only?)
                goto failure;

            if (sys->AGB && sys->ExtMemCR_AGB.PakPrefetcher)
                GamePakROMPrefetcher_Kill(sys);

            if (restart)
            {
                bus->BurstActive = false;
                bus->ROM_CSel = false;
            }

            for (int i = 0; i < req->Size; i++) // 32 bit is 2, 16 bit is 1; it just works:tm:
            {
                u16 wrdata = ROR32(req->WrData, (addr&2)*8) & 0xFFFF;

                if (!bus->BurstActive) // nseq
                {
                    // pull cs hi (in case it was low before?)
                    // note: im not sure if anything on the arm7 bus can realistically trigger two ns cycles back to back
                    // speculation: the lack of time to pull cs high could be why dma does weird shit to game pak?
                    // ie. fixed/decrementing bursts / rom -> rom transfers
                    // ...probably not that sounds like a really stupid problem to have and not fix
                    // unless they just didn't give a shit, which is possible...
                    bus->ROM_CSel = false;
                    GamePak_Step(bus, pak);
                    // pull cs lo (latch addr?)
                    bus->Addr_Full = addr & 0xFFFFFF;
                    bus->ROM_CSel = true;
                    GamePak_Step(bus, pak);
                    // pull wr low (start write?)
                    bus->ROM_Data = wrdata;
                    bus->Write_Sel = true;
                    GamePak_Step(bus, pak);
                    // pull wr high (incr addr?)
                    bus->Write_Sel = false;
                    GamePak_Step(bus, pak);

                    DS_CLAMP(now, <, bus->PBuf_BusyTime);
                    now += DSClkSys(ns, agb);
                    bus->BurstActive = true;
                }
                else
                {
                    // pull wr low (start write?)
                    bus->ROM_Data = wrdata;
                    bus->Write_Sel = true;
                    GamePak_Step(bus, pak);
                    // pull wr high (incr addr?)
                    bus->Write_Sel = false;
                    GamePak_Step(bus, pak);

                    now += DSClkSys(seq + (i==1), agb);
                }
            }
        }
        else
        {
            if (sys->AGB && sys->ExtMemCR_AGB.PakPrefetcher)
            {
                // prefetch buffer active; use alt path
                if (req->Prot.Data)
                {
                    // kill prefetcher; do not run
                    GamePakROMPrefetcher_Kill(sys);
                }
                else
                {
#ifdef SANITYCHECK
                    bus->waiting = true;
#endif
                    bus->PBuf_NumReq = ((req->Size == HSIZE_32) ? 2 : 1);
                    if (addr == bus->PBuf_AddrExpect && !restart) // checkme: uses halfword addr?
                    {
                        // addr matches expected
                        if (GamePakROMPrefetcher_Drain(sys, now) && !bus->PBuf_Running)
                        {
                            // buffer was idle, give it a kick
                            bus->PBuf_Running = true;
                            Sched_AddEvent(sys, now+DSClk16(seq), Evt_PakPrefetch);
                        }
                        return;
                    }
                    // addr did not match, restart buffer
                    bus->PBuf_AddrExpect = addr;
                    bus->PBuf_Addr = bus->PBuf_AddrExpect & 0xFFFFFF;
                    bus->PBuf_Running = true;
                    bus->BurstActive = false;
                    bus->ROM_CSel = false;
                    bus->PBuf_WaitStateCur = waitstate;
                    bus->PBuf_FIFOFill = 0;
                    bus->PBuf_FIFODrain = 0;
                    bus->PBuf_NumCur = 0;
                    Sched_AddEvent(sys, DS_MAX(now, bus->PBuf_BusyTime)+DSClk16(ns), Evt_PakPrefetch); // NOTE: needs rescheduling support

                    return;
                }
            }

            if (restart)
            {
                bus->BurstActive = false;
                bus->ROM_CSel = false;
            }

            for (int i = 0; i < ((req->Size == HSIZE_32) ? 2 : 1); i++)
            {
                if (!bus->BurstActive) // nseq
                {
                    // pull cs hi (in case it was low before?)
                    // note: im not sure if anything on the arm7 bus can realistically trigger two ns cycles back to back
                    // speculation: the lack of time to pull cs high could be why dma does weird shit to game pak?
                    // ie. fixed/decrementing bursts / rom -> rom transfers
                    // ...probably not that sounds like a really stupid problem to have and not fix
                    // unless they just didn't give a shit, which is possible...
                    bus->ROM_CSel = false;
                    GamePak_Step(bus, pak);
                    // pull cs lo (latch addr?)
                    bus->Addr_Full = addr & 0xFFFFFF;
                    bus->ROM_CSel = true;
                    GamePak_Step(bus, pak);
                    // pull rd low (start read?)
                    bus->Read_Sel = true;
                    GamePak_Step(bus, pak);
                    // pull rd high (incr addr?)
                    bus->Read_Sel = false;
                    GamePak_Step(bus, pak);
                    // read data off bus
                    rdata |= bus->ROM_Data;
                    rdata = ROR32(rdata, 16); // this results in data being in the right lanes for 32 bit loads

                    DS_CLAMP(now, <, bus->PBuf_BusyTime);
                    now += DSClkSys(ns, agb);

                    bus->BurstActive = true;
                }
                else
                {
                    // pull rd low (start read?)
                    bus->Read_Sel = true;
                    GamePak_Step(bus, pak);
                    // pull rd high (incr addr?)
                    bus->Read_Sel = false;
                    GamePak_Step(bus, pak);
                    // read data off bus
                    rdata |= bus->ROM_Data;
                    rdata = ROR32(rdata, 16); // this results in data being in the right lanes for 32 bit loads

                    now += DSClkSys(seq + (i==1), agb);
                }
            }
            if (req->Size != HSIZE_32)
                rdata |= rdata >> 16; // rdata is in the high portion after earlier rotate
        }
    }
    if (a9) AHB_FinishTransfer(sys, rdata, !req->Write, now);
    else Bus7_FinishTransfer(sys, rdata, !req->Write, now, false);
}

void GamePakBus_RAMHandler(Console* sys, timestamp now, bool agb, bool a9)
{
    u8 ns;
    if (agb) ns = GamePak_WaitStates[2][sys->ExtMemCR_AGB.PakRAMTimings];
    else     ns = GamePak_WaitStates[0][a9 ? sys->ExtMemCR_9.GBARAMTimings : sys->ExtMemCR_7.GBARAMTimings];

    BusReq* req = (a9 ? &sys->AHB9.Data : &sys->Bus7.PipeFIFO[sys->Bus7.ReqActivePtr]);
    BusGamePak* bus = &sys->BusGP;
    GamePak* pak = &sys->GamePak;

    u32 rdata = 0;

    // note: 8 bit bus, only supports byte r/w, does not ignore low bits of address for larger accesses.
    if (!agb && (a9 == sys->ExtMemCR_Shared.GBAPakA7Access))
    {
        failure:
    }
    else
    {
        GamePakROMPrefetcher_Kill(sys);
        u32 addr = req->Addr & 0xFFFF; // byte addressable

        if (req->Write)
        {
            if ((req->Size != HSIZE_8) && !agb) // only byte writes are permitted (nds only)
                goto failure;

            u8 wrdata = ROR32(req->WrData, (addr&3)*8) & 0xFF;

            // pull cs lo (sample addr?)
            bus->Addr_Lo = addr;
            bus->RAM_Data = wrdata;
            bus->RAM_CSel = true;
            GamePak_Step(bus, pak);
            // pull wr low (sample data?)
            bus->Write_Sel = true;
            GamePak_Step(bus, pak);
            // pull wr high (???)
            bus->Write_Sel = false;
            GamePak_Step(bus, pak);
            // pull cs hi (complete access ???)
            bus->RAM_CSel = false;
            GamePak_Step(bus, pak);
        }
        else
        {
            // pull cs lo (sample addr?)
            bus->Addr_Lo = addr;
            bus->RAM_CSel = true;
            GamePak_Step(bus, pak);
            // pull rd low (sample data?)
            bus->Read_Sel = true;
            GamePak_Step(bus, pak);
            // pull rd high (???)
            bus->Read_Sel = false;
            GamePak_Step(bus, pak);
            // pull cs hi (complete access ???)
            bus->RAM_CSel = false;
            GamePak_Step(bus, pak);
            // read data off bus
            rdata = bus->RAM_Data;
            rdata |= (rdata << 8) | (rdata << 16) | (rdata << 24); // mirror across all lanes
        }
        now += DSClkSys(ns, agb);
    }
    if (a9) AHB_FinishTransfer(sys, rdata, !req->Write, now);
    else Bus7_FinishTransfer(sys, rdata, !req->Write, now, false);
}
