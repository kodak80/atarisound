# midi / midi_isa : MIDI plugin for mxPlay and Jam

For any MIDI enabled Atari or clone.

midi.mxp / midi.jam plays through Atari Bios routines and should
work on any Atari as long as it implements midi bios.

midi_isa.mxp / midi_isa.jam plays through an MPU401 compatible ISA device assumed to be located on 0x330 unless otherwise detected in ISA_BIOS

ISA_BIOS is recommended but it can work without on some recognised computer types
https://github.com/agranlund/raven/tree/main/sw/isa/isa_bios

## mxPlay version

Version 1.1 of the MXP plugins reports the real song length, supports
mute, and has two features that need the updated mxPlay 2.1.2r in
`bin/mxplay/mxplay.app` (built from https://github.com/kodak80/mxplay-raven):

- moving on to the next playlist entry as soon as the song ends
- the panel volume slider controlling MIDI volume (each channel's CC7 is scaled),
  on a plain ST/STE as well as with a CODEC or GSXB

With other mxPlay versions the plugins still work: the playlist moves on
about 1 second after the song ends (from the reported length), and the
volume slider has no effect on MIDI. See `bin/mxplay/README.txt`.

---

MXP plugin is for use with mxPlay (c) Miro Kropacek.
 https://mxplay.sourceforge.net

JAM plugin is for use with Jam (c) Cream.
 https://www.creamhq.de/jam

Plugin is based on MD_MIDIFile (c) Marco Colli.
 https://github.com/MajicDesigns/MD_MIDIFile

---

## MD_MIDIFile

  This library is free software; you can redistribute it and/or
  modify it under the terms of the GNU Lesser General Public
  License as published by the Free Software Foundation; either
  version 2.1 of the License, or (at your option) any later version.

  This library is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
  Lesser General Public License for more details.

  You should have received a copy of the GNU Lesser General Public
  License along with this library; if not, write to the Free Software
  Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA

