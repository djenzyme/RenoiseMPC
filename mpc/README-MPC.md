Renoise on the MPC Live III
===========================

Renoise is not included. You need your own Linux ARM64 download from https://backstage.renoise.com
(for example rns_355_linux_arm64.tar.gz; not the x86_64 one). The free demo works too.

Install
1. Copy the folder Launchers/Renoise to the MPC's SD card (exFAT), so you have Launchers/Renoise/run.sh.
2. Copy your Renoise download into Launchers/Renoise as it is. Don't unpack it.
3. On the MPC: Preferences > Enhancements on. Save your project, then start Renoise from Launchers.
   The MPC software stops while Renoise runs and comes back when it closes. Starting takes a little while.

Touch
  tap / drag          mouse click / drag          hold still        right click (menus)
  two fingers         scroll                      two-finger tap    on-screen keyboard
  three fingers       slide: move the view; hold still 2 s: quit

  Info windows: drag them by the title bar, close them with the X. While Preferences is open, most
  MPC buttons do nothing (Renoise can crash otherwise); holding STOP still quits.

MPC controls
  pads                notes, with velocity        - / +             octave down / up (pads too)
  PLAY                play / stop                 PLAY START        play from the top
  STOP                stop; hold 1 s to quit      REC               edit mode on / off
  LOOP                loop the pattern            UNDO              undo
  SAVE / LOAD         save / load song            wheel             move up / down
  step < >            left / right                bar << >>         previous / next track
  MAIN                jump between the left and right side
  step buttons 1-8    Renoise's layouts 1-8 (the buttons at the top right of its window)
  step buttons 9-16   9 top, 10 bottom, 11 right side, 12 disk browser, 13 pattern matrix (show / hide),
                      14 instrument editor, 15 pattern editor, 16 on-screen keyboard
  Hold STOP 5 s longer to force-quit without saving.

Size: SCALE at the top of run.sh. At 175 (standard) Renoise is larger than the screen: slide with three fingers
or press MAIN. 125 just fits. The scopes at the top are hidden; step button 9 shows them.
Sound: if it crackles (large songs), set SOUND_BUFFER=512 or 1024 in run.sh.
Songs: folder Renoise on the card.
MIDI keyboards plugged into the MPC play the selected instrument.
A USB computer keyboard works, with all of Renoise's shortcuts. KEYBOARD at the top of run.sh sets its layout:
gb (UK, standard), us, or another two-letter code.

Problems: LOGS=1 at the top of run.sh writes logs to Launchers/Renoise/logs.

Renoise's OSC server is switched on (port 8000) for the pads and buttons; other devices on the same network
could reach it. Not made or supported by Renoise or Akai.
