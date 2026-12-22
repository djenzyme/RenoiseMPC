"""A touch screen like the MPC's (portrait, 2048 steps each way) made with uinput. Taps where /dev/shm/tap says:
"x y" in landscape coordinates (1280x800), the way the MPC is held."""
import fcntl, os, struct, time
EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
BTN_TOUCH, X, Y, SLOT, MX, MY, TID = 0x14A, 0, 1, 0x2F, 0x35, 0x36, 0x39
fd = os.open("/dev/uinput", os.O_WRONLY)
io = lambda nr, v: fcntl.ioctl(fd, 0x40045500 | nr, v)
io(100, EV_KEY); io(100, EV_ABS); io(101, BTN_TOUCH); io(110, 1)  # evbit, keybit, propbit DIRECT
for a, m in ((X, 2047), (Y, 2047), (MX, 2047), (MY, 2047), (SLOT, 9), (TID, 65535)):
    io(103, a)
    fcntl.ioctl(fd, 0x401C5504, struct.pack("<Hxx6i", a, 0, 0, m, 0, 0, 6 if a in (X, Y, MX, MY) else 0))
fcntl.ioctl(fd, 0x405C5503, struct.pack("<HHHH80sI", 0x18, 1, 1, 1, b"Fake ILI210x Touchscreen", 0))
fcntl.ioctl(fd, 0x5501)
ev = lambda t, c, v: os.write(fd, struct.pack("<qqHHi", 0, 0, t, c, v))
kb = os.open("/dev/uinput", os.O_WRONLY)
fcntl.ioctl(kb, 0x40045564, EV_KEY)
for c in range(1, 120): fcntl.ioctl(kb, 0x40045565, c)
fcntl.ioctl(kb, 0x405C5503, struct.pack("<HHHH80sI", 3, 2, 2, 1, b"Fake USB Keyboard", 0))
fcntl.ioctl(kb, 0x5501)
def press(c, down):
    os.write(kb, struct.pack("<qqHHi", 0, 0, EV_KEY, c, down) + struct.pack("<qqHHi", 0, 0, 0, 0, 0)); time.sleep(0.05)
n = 1
print("ready", flush=True)
while True:
    if not os.path.exists("/dev/shm/tap"):
        time.sleep(0.05); continue
    a = open("/dev/shm/tap").read().split()
    if a[0] == "k":   # "k <key code> <1 = with Shift>"
        print("key", a[1:], flush=True)
        if a[2] == "1": press(42, 1)
        press(int(a[1]), 1); press(int(a[1]), 0)
        if a[2] == "1": press(42, 0)
        os.remove("/dev/shm/tap"); continue
    a = list(map(int, a))
    panel = lambda x, y: (int(y / 800 * 2048), int((1 - x / 1280) * 2048))
    if len(a) == 5:   # "3 x1 y1 x2 y2": three fingers slide from x1,y1 to x2,y2
        print("slide", a[1:], flush=True)
        for step in range(21):
            for f in range(3):
                px, py = panel(a[1] + (a[3] - a[1]) * step / 20 + f * 90, a[2] + (a[4] - a[2]) * step / 20)
                ev(EV_ABS, SLOT, f)
                if step == 0: ev(EV_ABS, TID, n + f)
                ev(EV_ABS, MX, px); ev(EV_ABS, MY, py)
            if step == 0: ev(EV_KEY, BTN_TOUCH, 1)
            ev(EV_SYN, 0, 0); time.sleep(0.02)
        for f in range(3):
            ev(EV_ABS, SLOT, f); ev(EV_ABS, TID, -1)
        ev(EV_KEY, BTN_TOUCH, 0); ev(EV_SYN, 0, 0)
        n += 3; os.remove("/dev/shm/tap"); continue
    x, y = a
    px, py = int(y / 800 * 2048), int((1 - x / 1280) * 2048)
    print("tap", x, y, "-> panel", px, py, flush=True)
    for t, c, v in ((EV_ABS, SLOT, 0), (EV_ABS, TID, n), (EV_ABS, MX, px), (EV_ABS, MY, py), (EV_KEY, BTN_TOUCH, 1),
                    (EV_ABS, X, px), (EV_ABS, Y, py), (EV_SYN, 0, 0)):
        ev(t, c, v)
    time.sleep(0.12)
    for t, c, v in ((EV_ABS, TID, -1), (EV_KEY, BTN_TOUCH, 0), (EV_SYN, 0, 0)):
        ev(t, c, v)
    n += 1
    os.remove("/dev/shm/tap")
