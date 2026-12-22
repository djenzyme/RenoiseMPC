Runs [Renoise](https://www.renoise.com) full screen on the Akai MPC Live III (MPC 3.11), with touch, an on-screen keyboard, pads, buttons and USB keyboards.

**Renoise is not included.** You need your own Linux ARM64 download (`rns_355_linux_arm64.tar.gz` or similar, or the free demo).

1. Unzip and copy `Launchers/Renoise` to the MPC's SD card.
2. Copy your Renoise `.tar.gz`, still packed, into that folder.
3. Save your MPC project, then start Renoise from Launchers. Hold STOP for a second to quit.

All controls are in `README.txt`; settings are at the top of `run.sh`.

**New in v1.0**
- Keyboard layout setting: `KEYBOARD=gb` (UK) as standard, `us` and others possible. The on-screen keyboard types what its keys show in every layout.

**Since the first version:** clean sound (a sound thread of our own between Renoise and the MPC), larger interface that slides with three fingers, title bars on info windows, step buttons for layouts and panels.

Tested on an MPC Live III with Renoise 3.5.5 up to v0.9. Not made or supported by Renoise or Akai.
