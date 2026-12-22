"""End-to-end tests of the graphics stack and the game RING 0, inside tapOS in QEMU.

Usage: python3 tests/e2e_game.py <OS2025.iso> <disk image with bin/gfxtest inserted>
The disk image is modified by the tests, use a copy (make test-e2e-game does that).
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu_harness import TapOS  # noqa: E402

GRAPHICS, TEXT = (640, 400), (720, 400)  # QEMU doubles 320x200
results = []


def check(name, cond, detail=""):
    results.append(bool(cond))
    print(("PASS " if cond else "FAIL ") + name, flush=True)
    if not cond:
        print(f"----- detail -----\n{detail}\n----- screen -----\n{h.screen()}\n------------------", flush=True)


def size():
    return h.screendump()[:2]


def wait_size(wanted, timeout=15):
    end = time.time() + timeout
    while time.time() < end:
        if size() == wanted:
            return True
        time.sleep(0.1)
    return False


def exit_code():
    return h.run("echo $?").strip().splitlines()[-1]


def difference(a, b):
    """Share of pixels that differ between two screenshots."""
    if a[:2] != b[:2]:
        return 1.0
    pixels = len(a[2]) // 3
    return sum(a[2][i:i + 3] != b[2][i:i + 3] for i in range(0, len(a[2]), 3)) / pixels


def console():
    """Pixels of the freshly cleared console: changes if font or palette were not restored."""
    h.run("clear")
    return h.screendump()


def start_game(arguments=""):
    h.type(f"ring0{arguments}\n")
    assert wait_size(GRAPHICS), "ring0 did not switch to graphics mode"
    time.sleep(0.5)


def press(key):
    h.key(key, 0.3)


h = TapOS(sys.argv[1], sys.argv[2])
h.wait_for_prompt()
clean = console()
CURSOR = 0.001  # the blinking cursor is the only thing allowed to differ

# ---------------------------------------------------------------- graphics mode
for mode, stop, code, label in (("g", "x", "0", "normal exit"), ("l", "ctrl-c", "130", "Ctrl+C"),
                                ("c", None, "139", "crash")):
    h.run("echo before")
    h.type(f"gfxtest {mode}\n")
    if stop:
        check(f"graphics mode on ({label})", wait_size(GRAPHICS))
        time.sleep(0.3)
        pixels = h.screendump()[2]
        check("256 different colours on screen", len({pixels[i:i + 3] for i in range(0, len(pixels), 3)}) == 256)
        h.key(stop)
    else:
        h.wait_for("killed: Page Fault", 10, source="serial")
    check(f"text mode is back after {label}", wait_size(TEXT))
    time.sleep(0.4)
    s = h.screen()
    check(f"console text survived ({label})", "before" in s and s.rstrip().endswith("$"), s)
    if mode == "c":
        check("crash message printed during graphics mode is visible afterwards", "killed: Page Fault" in s, s)
    check(f"exit code after {label}", exit_code() == code)
    check(f"font and palette restored after {label}", difference(clean, console()) < CURSOR)

h.run("gfxtest n")
check("drawing without owning the screen is ignored", exit_code() == "7" and size() == TEXT)

# ---------------------------------------------------------------- input, sound, memory
h.type("gfxtest k\n")
time.sleep(0.6)
h.hold("w-right", 300)
h.hold("a-w-spc", 300)
h.key("esc")
time.sleep(0.5)
check("raw keyboard: three keys held together, every release seen", exit_code() == "3")
check("raw keys do not leak into the shell", re.search(r"\$ gfxtest k\s*\n.*\$ echo", h.screen()), h.screen())

h.type("gfxtest k\n")
time.sleep(0.6)
for _ in range(3):
    h.monitor("mouse_move 40 0")
h.monitor("mouse_button 1")
h.monitor("mouse_button 0")
h.key("esc")
time.sleep(0.5)
check("mouse bytes are not mistaken for keys", exit_code() == "0")

h.run("gfxtest t")
port = h.monitor("i /1bx 0x61")
check("a tone stops when its process exits", int(re.search(r"= 0x(\w+)", port).group(1), 16) & 3 == 0, port)
codes = []
for _ in range(8):  # 6 pages x 4 MiB x 8 runs would not fit without freeing them
    h.run("gfxtest m")
    codes.append(exit_code())
check("extra memory is zeroed, limited and freed", codes == ["6"] * 8, codes)

# ---------------------------------------------------------------- the game
h.run("clock")
clean = console()
start_game()
title = h.screendump()
press("ret")
time.sleep(0.8)
play = h.screendump()
check("a new game starts from the menu", difference(title, play) > 0.3)
colours = len({play[2][i:i + 3] for i in range(0, len(play[2]), 3)})
check("the 3D view is drawn", colours > 25, colours)
time.sleep(2.2)  # level name fades out
view = h.screendump()
h.hold("d", 500)
moved = h.screendump()
check("holding a key moves the player", difference(view, moved) > 0.1, difference(view, moved))
h.hold("w-left", 500)
turned = h.screendump()
check("two keys together: walk and turn", difference(moved, turned) > 0.2)
time.sleep(0.5)
turned = h.screendump()
time.sleep(0.5)
still = difference(turned, h.screendump())
h.monitor("mouse_move 60 0")
time.sleep(0.5)
right = h.screendump()
h.monitor("mouse_move -60 0")
time.sleep(0.5)
check("the mouse turns the view, and only the mouse", still < 0.02 and difference(turned, right) > 0.05
      and difference(turned, h.screendump()) < 0.02, (still, difference(turned, right)))

frames, last, end = 0, None, time.time() + 3
h.monitor("sendkey right 3000")
while time.time() < end:
    dump = h.screendump()[2]
    frames += dump != last
    last = dump
check(f"frame rate is playable (at least {frames / 3:.0f} per second seen)", frames / 3 > 10)
time.sleep(3.5)  # QEMU delays the next key by the hold time once more, see hold()

press("esc")
paused = h.screendump()
time.sleep(0.5)
check("pause freezes the game", difference(paused, h.screendump()) < 0.02)
for key in ("down", "down", "ret"):  # to the main menu
    press(key)
for key in ("up", "ret"):  # wraps around to "quit"
    press(key)
check("quit from the menu returns to the console", wait_size(TEXT))
check("exit code 0 after quitting", exit_code() == "0")
s = h.run("ls")
check("progress is saved to disk", "ring0.sav" in s, s)
time.sleep(2)  # ls scrolled the clock away, it is drawn again every second
check("clock kept running behind the game", re.search(r"\d\d:\d\d:\d\d", h.screen_row(24)), h.screen_row(24))
pid = re.search(r"^(\d+)\s+\|.*clock", h.run("ps"), re.M).group(1)
h.run(f"kill {pid}")

for level in "123":
    start_game(" " + level)
    check(f"level {level} starts", size() == GRAPHICS)
    h.key("ctrl-c")
    check(f"Ctrl+C leaves level {level}", wait_size(TEXT) and exit_code() == "130")
port = h.monitor("i /1bx 0x61")
check("no sound left on after Ctrl+C", int(re.search(r"= 0x(\w+)", port).group(1), 16) & 3 == 0, port)

h.run("ring0 &")
time.sleep(1.2)
check("refused in the background, the console stays usable", size() == TEXT and "Hello, World!" in h.run("hello"))
for _ in range(20):
    start_game()
    h.key("ctrl-c")
    assert wait_size(TEXT)
    time.sleep(0.2)
check("20 runs in a row leak no memory", "Hello, World!" in h.run("hello"))

h.run("mkdir hidden")
h.run("mv ring0.dat hidden/ring0.dat")
out = h.run("ring0")
check("a missing asset pack is reported in text mode", "cannot read /ring0.dat" in out and size() == TEXT, out)
h.run("cp intro.txt ring0.dat")
out = h.run("ring0")
check("a wrong asset pack is reported in text mode", "not an asset pack" in out and size() == TEXT, out)

h.close()
print(f"\n{sum(results)}/{len(results)} passed")
sys.exit(0 if all(results) else 1)
