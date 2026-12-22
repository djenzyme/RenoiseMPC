Runs [Renoise](https://www.renoise.com) full screen on the MPC Live III, with touch, an on-screen keyboard, pads and buttons.

**Renoise is not included.** You need your own Linux ARM64 download (`rns_355_linux_arm64.tar.gz` or similar, or the free demo).

1. Unzip and copy `Launchers/Renoise` to the MPC's SD card.
2. Copy your Renoise `.tar.gz`, still packed, into that folder.
3. Save your MPC project, then start Renoise from Launchers. Hold STOP for a second to quit.

All controls are in `README.txt`. 

**New in v0.9** (v1.0 if nothing turns up)
- Sliding the view no longer leaves leftovers on the screen while a song is loading.
- Faster pads: sound buffer 256 as standard. `SOUND_BUFFER` in `run.sh` raises it if large songs crackle.
- No log files as standard (`LOGS=1` in `run.sh` turns them on).
- Step buttons 9-15 cannot play notes any more (new in v0.4).

**v0.4**
- Step buttons 9-15 switch the panels directly. In v0.3 they could play notes instead when Renoise was busy.
- The same for previous / next track; Ctrl, Alt and Shift combinations are held longer.
- Standard size 175%.

Sound confirmed clean on an MPC Live III with v0.3.

**v0.3**
- Sound: Renoise asked to be woken only when the sound buffer was already empty, which gave a gap at every buffer on the MPC. A sound thread of our own now sits between Renoise and the device.
- Info windows (Preferences, song comments...) have a title bar again: large, to drag by finger, with a close button.
- A crash avoided: Renoise can crash when a button is pressed while Preferences is open and a song loads. Those buttons do nothing while Preferences is open.
- Pads reach Renoise as ordinary MIDI.

**v0.2**
- Everything 150% larger. The view slides with three fingers, or MAIN jumps left / right. `SCALE` in `run.sh` changes the size; 125 just fits.

Not made or supported by Renoise or Akai.
