# RenoiseMPC

Runs [Renoise](https://www.renoise.com) full screen on the Akai MPC Live III, as a launcher for MPC 3.11: touch,
on-screen keyboard, pads as notes, transport buttons, and Renoise's layouts on the step buttons.

Renoise is commercial software and is **not** in this repository or its releases: you add your own Linux ARM64 copy
(or the free demo). It is used exactly as downloaded.

- Install and controls: [mpc/README-MPC.md](mpc/README-MPC.md)
- `mpc/launcher/run.sh` unpacks a small Ubuntu system (`ci/build.sh`) and your Renoise into RAM and starts `mpc/rootfs/session`
- `mpc/mpc-touch.c` fingers to mouse, on-screen keyboard; `mpc/mpc-controls.c` pads and buttons, through Renoise's OSC server;
  `mpc/mpc-pcm.c` the sound thread between Renoise and the device; `mpc/rtcap.c` sound device and priority limit; `mpc/rootfs/mpc-config` first settings
- Every push is tested with the Renoise demo on an ARM64 machine (`ci/test.sh`); screenshots and logs: branch `ci-results`

Not made or supported by Renoise or Akai.
