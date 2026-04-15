/***************************************************************************
 *   Copyright (C) 2020 by santiago González                               *
 *   santigoro@gmail.com                                                   *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 3 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, see <http://www.gnu.org/licenses/>.  *
 *                                                                         *
 ***************************************************************************/

#include "e_mcu.h"
#include "mcucore.h"
#include "mcupin.h"
#include "mcuwdt.h"
#include "usartmodule.h"
#include "usartrx.h"
#include "mcuvref.h"
#include "mcusleep.h"
#include "simulator.h"

eMcu::eMcu( QString id )
    : McuInterface( id )
    , DataSpace()
    , m_interrupts( this )
    , m_timers( this )
{
    cpu = NULL;
    m_wdt = NULL;
    m_vrefModule = NULL;
    m_sleepModule = NULL;
    m_comparator = NULL;

    m_cPerInst = 1;
    setFreq( 16*1e6 );
}

eMcu::~eMcu()
{
    if( cpu ) delete cpu;
    m_interrupts.remove();
    for( McuModule* module : m_modules ) delete module;
}

void eMcu::stamp()
{
    m_resetState = false;
    m_debugStep = false;
    m_runTobrk = false;
    m_cycle = 0;
    cyclesDone = 0;

    cpu->reset();
    m_interrupts.resetInts();
    DataSpace::initialize();

    for( McuPort*  mcuPort : m_mcuPorts ) mcuPort->readPort( 0 ); // Update Pin Input register

    m_state = mcuRunning;
    //Simulator::self()->cancelEvents( this );
    //if( m_freq > 0 ) Simulator::self()->addEvent( 1, this );
}

void eMcu::runEvent()
{
    if( m_resetState ) return;
    if( m_debugging )
    {
        if( cyclesDone > 1 ) cyclesDone -= 1;
        else                 stepDebug();
        Simulator::self()->addEvent( m_psPerInst, this );
    }
    else if( m_state >= mcuRunning && m_freq > 0 )
    {
        stepCpu();
        Simulator::self()->addEvent( cyclesDone*m_psPerInst, this );
}   }

void eMcu::stepCpu()
{
    if( cpu->PC < m_flashSize )
    {
        if( m_state == mcuRunning ) cpu->runDecoder();
        m_interrupts.runInterrupts();
    }
    else m_state = mcuStopped; /// TODO: Crash

    m_cycle += cyclesDone;
}

void eMcu::cpuReset( bool reset )
{
    if( reset ) stamp();
    else{
        Simulator::self()->cancelEvents( this );
        if( m_freq > 0 ) Simulator::self()->addEvent( m_psPerInst, this );
    }
    m_resetState = reset;
}

void eMcu::sleep( bool s )
{
    if( !m_sleepModule || !m_sleepModule->enabled() ) return;

    int mode = -1;
    if( s )     // Go to Sleep
    {
        mode = m_sleepModule->mode();
    }

    for( McuModule* module : m_modules ) module->sleep( mode );
}

int eMcu::status() { return getRamValue( m_sregAddr ); }

int eMcu::pc() { return cpu->PC; }

void eMcu::setFreq( double freq )
{
    if     ( freq < 0  )  freq = 0;
    else if( freq > 100*1e6 ) freq = 100*1e6;

    if( freq > 0 )
    {
        m_psPerClk = 1e12/freq;
        m_psPerInst = 1e12*(m_cPerInst/freq); // Set picoseconds per Instruction cycle
        if( m_freq == 0 && m_state >= mcuRunning )// Previously stopped by freq = 0
        {
            Simulator::self()->cancelEvents( this );
            Simulator::self()->addEvent( m_psPerInst, this );
        }
    }
    m_freq = freq;
}

uint16_t eMcu::getRegAddress( QString reg )// Get Reg address by name
{
    uint16_t addr = McuInterface::getRegAddress( reg );
    if( addr == 65535 )
    {
        if( m_regInfo.contains( reg ) ) addr = m_regInfo.value( reg ).address;
    }
    return addr;
}

uint8_t eMcu::getRamValue( int address ) { return readReg( getMapperAddr(address) ); }

void eMcu::setRamValue( int address, uint8_t value ) // Setting RAM from external source (McuMonitor)
{ writeReg( getMapperAddr(address), value ); }

bool eMcu::setCfgWord( uint16_t addr, uint16_t data )
{
    if( m_cfgWords.contains( addr ) )
    {
        m_cfgWords[addr] = data;
        qDebug() <<"    Loaded Config Word at:"<<addr<<data;
        return true;
    }
    return false;
}

McuPort* eMcu::getPort( QString name )
{
    McuPort* port = m_mcuPorts.value( name );
    /// if( !port ) qDebug() << "ERROR: NULL Port:"<< name;
    return port;
}

McuPin* eMcu::getPin( QString pinName )
{
    if( pinName.isEmpty() ) return NULL;
    McuPin* pin = NULL;

    for( McuPort* port : m_mcuPorts )
    {
        pin = port->getPin( pinName );
        if( pin ) break;
    }
    if( !pin )
        qDebug() << "ERROR: eMcu::getPin NULL Pin:"<< pinName;
    return pin;
}

uint16_t eMcu::getCfgWord( uint16_t addr )
{
    if( addr ) return m_cfgWords.value( addr );
    return m_cfgWords.values().first();
}

void eMcu::wdr() { if( m_wdt ) m_wdt->reset(); }

void eMcu::enableInterrupts( uint8_t en )
{
    if( en > 1 ) en = 1;
    m_interrupts.enableGlobal( en );
}

McuVref* eMcu::vrefModule() { return m_vrefModule; }
//McuSleep* eMcu::sleepModule() { return m_sleepModule; }

