------------------------------------------------------------
mxPlay 2.1.2r for use with the MIDI plugin 1.1
------------------------------------------------------------

mxplay.app is a release build of:
  https://github.com/kodak80/mxplay-raven
  (up to commit "Volume slider on plain ST/STE (no Soundcmd)")

It is agranlund's mxPlay for the Raven060, built for plain 68000,
so it also runs on an ST/STE/Mega ST. It adds what midi.mxp /
midi_isa.mxp 1.1 use:

- Song end: when the plugin's Feed() reports that the song has
  ended, mxPlay moves on to the next playlist entry straight away.
- Volume: plugins can export a hidden "Volume" parameter; mxPlay
  sets it to the panel volume (0..15, -1.5 dB steps) at play start
  and whenever the slider moves. The MIDI plugin uses it to scale
  each channel's volume (CC7) on the external synth.
- Volume slider on plain ST/STE: without a CODEC or GSXB there is
  no XBIOS Soundcmd(), so mxPlay keeps the volume itself and the
  slider, +/- and mute still control MIDI.

On a plain ST the useful plugin is midi.mxp: mxPlay's own plugins
need a 68020+ CPU, the Falcon DSP or a 16-bit CODEC.

The 1.1 MIDI plugins also work with other mxPlay versions:
- the playlist still moves on, by the song length the plugin
  reports (about 1 second after the last note)
- the volume slider has no effect on MIDI (full volume)
- mute, timing, tempo and SysEx fixes work as normal
