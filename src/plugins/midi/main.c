//------------------------------------------------------------------------------
// MIDI pluging for mxPlay / Jam
// 2024, anders.granlund
//------------------------------------------------------------------------------
//  This library is free software; you can redistribute it and/or
//  modify it under the terms of the GNU Lesser General Public
//  License as published by the Free Software Foundation; either
//  version 2.1 of the License, or (at your option) any later version.
//
//  This library is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
//  Lesser General Public License for more details.
//
//  You should have received a copy of the GNU Lesser General Public
//  License along with this library; if not, write to the Free Software
//  Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
//------------------------------------------------------------------------------
#include "stdio.h"
#include "unistd.h"
#include "string.h"
#include "time.h"
#include "mint/osbind.h"
#include "mint/cookie.h"
#include "md_midi.h"
#include "plugin.h"


// -----------------------------------------------------------------------

// Timer frequency
// 1024 Hz is exact on the MFP (2457600 / 16 / 150) and the song clock
// needs no multiply/divide per interrupt, so plain 68000s get ~1 ms timing too.
#define TIMERA_HZ          1024

// Send 0x8n note-off with default release velocity (0x40) or 0 as 0x9n vel 0,
// so note-on/off on a channel share running status. Real release velocities pass through.
#ifndef MIDI_NOTEOFF_AS_NOTEON
#define MIDI_NOTEOFF_AS_NOTEON  1
#endif

// Midi drivers
#ifndef ENABLE_MIDI_ACIA
#define ENABLE_MIDI_ACIA    1
#endif
#ifndef ENABLE_MIDI_BIOS
#define ENABLE_MIDI_BIOS    1
#endif
#ifndef ENABLE_MIDI_ISA
#define ENABLE_MIDI_ISA     0
#endif


// -----------------------------------------------------------------------
static MD_MIDIFile* midi = 0;
static void (*midiWrite)(uint8* buf, uint16 size) = 0;
static uint32 midiTimerTargetHz;
static uint32 midiTimerRealHz;
static uint32 midiLastTicks;
static uint8  midiRunningStatus;
static uint32 midiLengthMs;

// Volume: MIDI goes to an external synth, so the player's volume is applied
// by scaling each channel's volume controller (CC7) by midiMasterVol/128.
// mxPlay sends 0..15 in -1.5 dB steps; on the GM CC7 curve (40*log10) that is:
static const uint8 midiVolTable[16] = { 0, 38, 42, 45, 50, 54, 59, 64, 70, 76, 83, 91, 99, 108, 117, 128 };
static volatile uint8  midiMasterVol;       // 0..128
static volatile bool   midiMuted;
static volatile bool   midiVolPending;      // re-send CC7 on the next timer tick
static uint8  midiChanVol[16];              // CC7 as the song set it (GM default 100)
static uint16 midiChanSent;                 // channels whose scaled CC7 the synth has
static uint16 savBuf[23*2*12];

// -----------------------------------------------------------------------

static void midiWrite_null(uint8* buf, uint16 size) {
}

#if ENABLE_MIDI_ACIA
static void midiWrite_acia(uint8* buf, uint16 size) {
    for (short i=0; i<size; i++) {
        while(1) {
            volatile uint8 status = *((volatile uint8*)(0xfffffc04UL));
            if (status & 2) {
                *((volatile uint8*)(0xfffffc06UL)) = *buf++;
                break;
            }
        }
    }
}
#endif

// bios
#if ENABLE_MIDI_BIOS
static int32 (*biosMidiOut)(uint32 d) = 0;
static void midiWrite_bios(uint8* buf, uint16 size) {
    uint8* end = &buf[size];
    while (buf != end) {
        int16 c = (int8)*buf++;
        biosMidiOut((3<<16) | c);
    }
}
#endif

// isa
#if ENABLE_MIDI_ISA
static unsigned short mpu401_port = 0x330;
static inline bool mpu401_wait_stat(uint8 mask) {
    int32 timeout = 100000;
    while(timeout) {
        if ((inp(mpu401_port+1) & mask) == 0) {
            return true;
        }
        mxDelay(5);
        timeout--;
    }
    return false;
}
static inline bool mpu401_wait_ack() {
    while(1) {
        if (!mpu401_wait_stat(0x80)) {
            return false;
        }
        if (inp(mpu401_port+0) == 0xFE) {
            return true;
        }
    }
}
static inline bool mpu401_out(unsigned short p, unsigned char v) {
    if (mpu401_wait_stat(0x40)) {
        outp(p, v);
        return true;
    }
    return false;
}

static bool midiOpen_isa() {
    mxCalibrateDelay();
    if (mxIsaInit()) {
        mpu401_port = mxIsaPort("PNPB006", 0, 0, 0x330);
        mpu401_out(mpu401_port+1, 0xff);    // reset
        mpu401_wait_ack();                  // ack
        mpu401_out(mpu401_port+1, 0x3f);    // uart mode
        return true;
    }
    return false;
}

static void midiWrite_isa(uint8* buf, uint16 size) {
    for (uint16 i=0; i<size; i++) {
        if (!mpu401_out(mpu401_port, buf[i])) {
            break;
        }
    }
}
#endif


// Channel messages use MIDI running status: the status byte is only sent
// when it differs from the last one. Every byte saved is 320us less spent
// waiting for the ACIA inside the timer interrupt.
static void midiSend(uint8* msg, uint8 size) {
    if (msg[0] == midiRunningStatus) {
        midiWrite(&msg[1], size - 1);
    } else {
        midiWrite(msg, size);
        midiRunningStatus = (msg[0] < 0xf0) ? msg[0] : 0;
    }
}

static inline uint8 midiScaleVol(uint8 v) {
    uint8 m = midiMuted ? 0 : midiMasterVol;
    return (uint8)(((uint16)v * m) >> 7);
}

static void midiSendChanVol(uint8 ch) {
    uint8 msg[3];
    msg[0] = 0xb0 | ch;
    msg[1] = 7;
    msg[2] = midiScaleVol(midiChanVol[ch]);
    midiSend(msg, 3);
    midiChanSent |= (1 << ch);
}

static void midiResetChanVol() {
    for (uint16 i = 0; i < 16; i++)
        midiChanVol[i] = 100;
    midiChanSent = 0;
}

void midiEventHandler(MD_midi_event *pev) {
    uint8 msg[3];
    uint8 size = pev->size;
    msg[0] = pev->data[0];
    msg[1] = pev->data[1];
    msg[2] = pev->data[2];
    if (msg[0] < 0xf0) {
        uint8 ch = msg[0] & 0x0f;
        if ((msg[0] & 0xf0) == 0xb0 && msg[1] == 7) {
            // the song's own channel volume: remember it, send it scaled
            midiChanVol[ch] = msg[2];
            msg[2] = midiScaleVol(msg[2]);
            midiChanSent |= (1 << ch);
        } else if (!(midiChanSent & (1 << ch))) {
            // first use of a channel in this song: always set its CC7 first,
            // also at full volume - the synth keeps whatever it was sent last,
            // e.g. a lowered volume from an earlier mxPlay session
            midiSendChanVol(ch);
        }
    }
#if MIDI_NOTEOFF_AS_NOTEON
    if ((msg[0] & 0xf0) == 0x80 && size == 3 && (msg[2] == 0x40 || msg[2] == 0)) {
        msg[0] |= 0x10;     // 0x8n -> 0x9n
        msg[2] = 0;
    }
#endif
    midiSend(msg, size);
}
void midiSysexHandler(MD_sysex_event *pev) {
    midiWrite(pev->data, pev->size);
    midiRunningStatus = 0;  // SysEx cancels running status
    // GM / GS / XG reset: the synth is back to CC7 = 100 on every channel
    uint8* d = pev->data;
    if (pev->size >= 6 && d[0] == 0xf0 &&
        ((d[1] == 0x7e && d[3] == 0x09) ||
         (pev->size >= 11 && d[1] == 0x41 && d[4] == 0x12 && d[5] == 0x40 && d[6] == 0x00 && d[7] == 0x7f) ||
         (pev->size >= 9 && d[1] == 0x43 && d[3] == 0x4c && d[6] == 0x7e))) {
        midiResetChanVol();
    }
}

static void midiUpdate_timerA() {
    // mxTimerATicks also counts interrupts that were skipped while this
    // handler was still busy, so catch up on those instead of losing time
    uint32 ticks = mxTimerATicks;
    uint16 n = (uint16)(ticks - midiLastTicks);
    midiLastTicks = ticks;
    if (midi) {
        if (midiVolPending) {
            // volume changed: re-send CC7 on the channels the song is using
            // (from here, so it can't interleave with an event being sent)
            midiVolPending = false;
            uint16 used = midiChanSent;
            for (uint8 ch = 0; ch < 16; ch++)
                if (used & (1 << ch))
                    midiSendChanVol(ch);
        }
        MD_Tick(midi, n);
    }
}

static void midiStart() {
    midiRunningStatus = 0;  // the receiver may have missed our last status
    midiResetChanVol();
    midiVolPending = false;
    midiLastTicks = mxTimerATicks;
    midiTimerRealHz = mxHookTimerA(midiUpdate_timerA, midiTimerTargetHz);
    MD_SetClock(midi, midiTimerRealHz);
    MD_Restart(midi);
}

static void midiUnload() {
    if (midi) {
        mxUnhookTimerA();
        MD_Close(midi);
        midi = null;
    }
}

static bool midiLoad(uint8* buf) {
    midiUnload();
    midi = MD_OpenBuffer(buf);
    if (midi) {
        midi->_midiHandler = midiEventHandler;
        midi->_sysexHandler = midiSysexHandler;
        midiLengthMs = MD_GetLengthMs(midi);
    }
    return midi ? true : false;
}


static bool pluginInit() {
    midi = 0;
    midiWrite = 0;

    midiTimerTargetHz = TIMERA_HZ;
    midiRunningStatus = 0;
    midiMasterVol = 128;
    midiMuted = false;
    midiResetChanVol();

    // pick machine dependent output routine
    uint32 c_mch = 0;
    Getcookie(C__MCH, (long int*)&c_mch);
    bool is_t40 = ((c_mch & 0xffff) == 0x4d34);
    bool is_clone = (c_mch >= 0x00040000) || is_t40;

#if ENABLE_MIDI_ISA
    if ((midiWrite == 0) && midiOpen_isa()) {
        midiWrite = midiWrite_isa;
        return true;
    }
#endif

#if ENABLE_MIDI_ACIA
    if ((midiWrite == 0) && !is_clone) {
        midiWrite = midiWrite_acia;
        return true;
    }
#endif

#if ENABLE_MIDI_BIOS
    if (midiWrite == 0) {
        biosMidiOut = (int32(*)(uint32)) *(volatile uint32*)(0x57e + (3 * 4));
        midiWrite = midiWrite_bios;
        return true;
    }
#endif

    midiWrite = midiWrite_null;
    return true;
}


// -----------------------------------------------------------------------
//
// mxPlay
//
// -----------------------------------------------------------------------
#ifdef PLUGIN_MXP

extern struct SAudioPlugin mx_plugin;

const struct SInfo mx_info =
{
	"Anders Granlund",
	"1.1",
	"MD_MIDIFile",
	"Marco Colli",
	"1.0",
    MXP_FLG_XBIOS
};

const struct SExtension mx_extensions[] = {
	{ "MID", "Midi" },
	{ "SMF", "Midi" },
	{ NULL, NULL }
};

// "Volume" is called by mxPlay with the panel volume (0..15, 15 = full).
// No MXP_FLG_PLG_PARAM/MOD_PARAM flags, so it doesn't show up in the dialogs.
int paramSetVolume() {
    long v = mx_plugin.inBuffer.value;
    if (v < 0) v = 0;
    if (v > 15) v = 15;
    if (midiVolTable[v] != midiMasterVol) {
        midiMasterVol = midiVolTable[v];
        midiVolPending = true;
    }
    return MXP_OK;
}
int paramGetVolume() {
    for (long v = 0; v < 16; v++) {
        if (midiVolTable[v] >= midiMasterVol) {
            mx_plugin.inBuffer.value = v;
            break;
        }
    }
    return MXP_OK;
}

const struct SParameter mx_settings[] = {
    { "Volume", MXP_PAR_TYPE_INT, paramSetVolume, paramGetVolume },
    { NULL, 0, NULL, NULL }
};


int mx_init() {
    return pluginInit() ? MXP_OK : MXP_ERROR;
}

int mx_register_module() {
    uint8* data = (uint8*) mx_plugin.inBuffer.pModule->p;
    size_t size = mx_plugin.inBuffer.pModule->size;
    return midiLoad(data) ? MXP_OK : MXP_ERROR;
}

int mx_unregister_module() {
    midiUnload();
    return MXP_OK;
}

int mx_get_songs() {
    mx_plugin.inBuffer.value = 1;
    return MXP_OK;
}

int mx_set() {
    if (midi) {
        midiStart();
        return MXP_OK;
    }
    return MXP_ERROR;
}

int mx_unset() {
    if (midi) {
        MD_Pause(midi, true);
        mxUnhookTimerA();
        return MXP_OK;
    }
    return MXP_ERROR;
}

int mx_feed() {
    // stop song when reaching end of file
    if (midi && MD_isEOF(midi)) {
        if (!midi->_paused)
            MD_Pause(midi, 1);      // once: each pause sends all-notes-off on 16 channels
        return MXP_ERROR;           // tells mxPlay the song has ended
    }
    return MXP_OK;
}

int mx_pause() {
    if (midi) {
        MD_Pause(midi, mx_plugin.inBuffer.value ? true : false);
        return MXP_OK;
    }
    return MXP_ERROR;
}

int mx_mute() {
    // mute = all channel volumes to 0, unmute = back to the panel volume
    midiMuted = mx_plugin.inBuffer.value ? true : false;
    midiVolPending = true;
    return MXP_OK;
}

int mx_get_playtime() {
    // length was scanned at load; mx_feed() also reports the end, the extra
    // second just makes sure that happens before mxPlay's own timer runs out
    if (midi && midiLengthMs) {
        mx_plugin.inBuffer.value = midiLengthMs + 1000;
    } else {
        mx_plugin.inBuffer.value = 60 * 60 * 1000;
    }
    return MXP_OK;
}

#endif //PLUGIN_MXP




// -----------------------------------------------------------------------
//
// Jam
//
// -----------------------------------------------------------------------
#ifdef PLUGIN_JAM


jamPluginInfo info = {
    JAM_INTERFACE_VERSION,      // interfaceVersion
    0x0004,                     // pluginVersion
    "2024.05.09",               // date
    ".MID",                     // ext0
    ".SMF",                     // ext1
    " ",                        // ext2
    " ",                        // ext3
    " ",                        // ext4
    " ",                        // ext5
    " ",                        // ext6
    " ",                        // ext7
    "MD_MIDIFile",              // pluginName
    "Anders Granlund",          // authorName
    "granlund23@yahoo.se",      // authorEmail
    "www.happydaze.se",         // authorUrl
    "",                         // authorComment
    0,                          // isDsp
    0x1F,                       // support
    0,                          // datastart
    1,                          // supportsNextSongHook
    0,                          // supportsName
    0,                          // supportsComposer
    1,                          // supportsSongCount
    1,                          // supportsPreselect
    0,                          // supportsComment
    1,                          // supportsFastram
};

jamPluginInfo* jamOnPluginInfo() {
    return &info;
}

bool jamOnPluginStart() {
    return pluginInit();
}

void jamOnPluginStop() {
    midiUnload();
}

void jamOnLoad(uint8* songData) {
    midiLoad(songData);
}

void jamOnInfo(jamSongInfo* songInfo) {
    songInfo->isYMsong = 1;
    songInfo->songCount = 0;
    if (midi) {
        songInfo->songCount = 1;
    }
}

void jamOnPlay() {
    if (midi) {
        midiStart();
    }
}

void jamOnStop() {
    if (midi) {
        MD_Pause(midi, true);
        mxUnhookTimerA();
    }
}

void jamOnUpdate() {
    if (midi) {
        if (MD_isEOF(midi)) {
#if 0
            midiUnload();
            jamSongFinished();
#else
            MD_Restart(midi);
#endif
        }
    }
}




#endif
