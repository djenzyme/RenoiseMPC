Test version. Runs [Renoise](https://www.renoise.com) full screen on the MPC Live III, with touch, an on-screen keyboard, pads and buttons.

**Renoise is not included.** You need your own Linux ARM64 download (`rns_355_linux_arm64.tar.gz` or similar, or the free demo).

1. Unzip and copy `Launchers/Renoise` to the MPC's SD card.
2. Copy your Renoise `.tar.gz`, still packed, into that folder.
3. Save your MPC project, then start Renoise from Launchers. Hold STOP for a second to quit.

All controls are in `README.txt`. 

**New in v0.2**
- Sound: normal priority, larger buffer, fewer threads, fast cores only (v0.1 was choppy on the MPC).
- Everything 150% larger. The view slides with three fingers, or MAIN jumps left / right. `SCALE` in `run.sh` changes the size; 125 just fits.
- Existing settings from v0.1 are kept.

Tested with the Renoise 3.5.5 demo on a virtual screen, not yet on an MPC.
Not made or supported by Renoise or Akai.
