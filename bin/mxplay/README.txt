------------------------------------------------------------
mxPlay 2.1.2 for use with the MIDI plugin 1.1
------------------------------------------------------------

mxplay.app is built from:
  https://github.com/kodak80/mxplay-raven
  commit "Advance on song end reported by the plugin;
          pass volume to plugins"

It is agranlund's mxPlay (Raven060, also built for plain 68000)
with two additions that midi.mxp / midi_isa.mxp 1.1 use:

- Song end: when the plugin's Feed() reports that the song has
  ended, mxPlay moves on to the next playlist entry straight away.
- Volume: plugins can export a hidden "Volume" parameter; mxPlay
  sets it to the panel volume (0..15, -1.5 dB steps) at play start
  and whenever the slider moves. The MIDI plugin uses it to scale
  each channel's volume (CC7) on the external synth.

The 1.1 MIDI plugins also work with other mxPlay versions:
- the playlist still moves on, by the song length the plugin
  reports (about 1 second after the last note)
- the volume slider has no effect on MIDI (full volume)
- mute, timing, tempo and SysEx fixes work as normal
