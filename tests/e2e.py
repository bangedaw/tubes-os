"""End-to-end tests: boot tapOS in QEMU, type commands, check the output.

Usage: python3 tests/e2e.py <OS2025.iso> <disk image with tests/programs/crash inserted> [files] [processes]
The two parts do not depend on each other, make test-e2e runs them at the same time.
The disk image is modified by the tests, use a copy (make test-e2e does that).
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu_harness import TapOS  # noqa: E402

ISO, DISK = sys.argv[1], sys.argv[2]
parts = sys.argv[3:] or ["files", "processes"]
results = []


def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name, flush=True)
    if not cond:
        print("----- detail -----\n" + str(detail) + "\n------------------", flush=True)
        try:
            tail = [l for l in h.serial().splitlines() if l.strip()][-40:]
            print("----- serial log (last 40 lines) -----\n" + "\n".join(tail) + "\n------------------", flush=True)
        except Exception as e:  # QEMU may already be gone
            print(f"(serial log unavailable: {e})", flush=True)


def scr():
    """Screen text without the background clock (HH:MM:SS in the bottom right corner)."""
    return re.sub(r"\s+\d\d:\d\d:\d\d$", "", h.screen(), flags=re.M)


def listing(out):
    """Names from 'ls' output."""
    return re.findall(r"^(?:DIR|FILE)\s+\| (.+)$", out, re.M)


def boot():
    h = TapOS(ISO, DISK)
    h.wait_for_prompt()
    return h


if "files" in parts:
    h = boot()
    check("kernel log on serial", "[tapOS] filesystem mounted" in h.serial(), h.serial()[:500])

    # ---------------------------------------------------------------- filesystem & paths
    h.run("mkdir a")
    h.run("mkdir a/b")
    h.run("cd a/b")
    check("cd nested relative path updates prompt", "user@tapOS:/a/b$" in h.screen(), h.screen())
    h.run("cd ../..")
    check("cd ../.. back to root", scr().rstrip().endswith("user@tapOS:/$"), h.screen())
    h.run("cd /folder1")
    out = h.run("cat tpazolite")
    check("cd absolute path + cat", "HELLO FROM KERNEL" in out and "user@tapOS:/folder1$" in h.screen(), out)
    h.run("cd /")
    check("cat with path", "HELLO FROM KERNEL" in h.run("cat folder1/tpazolite"))
    out = h.run("cd intro.txt")
    check("cd into a file is rejected", "cd: not a directory" in out, out)
    out = h.run("grep Honto intro.txt")
    check("grep", "Honto wa chotto" in out, out)

    out = h.run("rm a")
    check("rm non-empty dir refused", "use rm -r" in out, out)
    h.run("rm -r a")
    check("rm -r removes a tree", "a" not in listing(h.run("ls")))

    h.run("cp hello h2")
    out = h.run("h2")
    check("cp binary file, the copy runs", "Hello, World! I am an external process!" in out, out)

    h.run("mkdir m")
    h.run("cp intro.txt m/i.txt")
    h.run("mv m n")
    out = h.run("cat n/i.txt")
    check("mv non-empty directory", "Nandemonai" in out, out)
    names = listing(h.run("ls"))
    check("mv removed the source dir", "m" not in names and "n" in names, names)
    out = h.run("cp n n/inner")
    check("cp dir into itself refused", "cannot copy a directory into itself" in out, out)
    out = h.run("cp intro.txt h2")
    check("cp onto an existing file is not treated as a dir", "destination already exists" in out, out)
    out = h.run("find i.txt")
    check("find", "./n/i.txt" in out, out)

    # many files in one directory (directories used to be limited to one 512 B block)
    h.run("mkdir many")
    for i in range(45):
        h.run(f"cp hello many/f{i:02d}")
    names = listing(h.run("ls many"))
    check("directory with 45 entries (multi-block directory)", len([n for n in names if n.startswith("f")]) == 45, names)
    out = h.run("many/f44")
    check("run program from the last block of a big directory", "Hello, World!" in out, out)
    h.run("rm -r many")
    check("rm -r on a multi-block directory", "many" not in listing(h.run("ls")))

    # ---------------------------------------------------------------- programs, PATH, processes
    h.run("mkdir bin")
    h.run("cp hello bin/hi")
    h.run("export add /bin")
    out = h.run("hi one two")
    check("PATH lookup in a subdirectory + argv", "- one" in out and "- two" in out, out)
    out = h.run("nosuchprog")
    check("unknown command message", "Command not found: nosuchprog" in out, out)
    for _ in range(25):  # the old kernel leaked 2 x 4 MB frames per failed exec attempt
        h.run("exec nope")
    check("no memory leak after 25 failed execs", "Hello, World!" in h.run("hello"))
    for _ in range(15):
        h.run("hello")
    check("15 sequential processes (frames + page directories recycled)", "Hello, World!" in h.run("hello"))

    out = h.run("kill abc")
    check("kill input validation", "Usage: kill" in out, out)
    h.run("clock")
    out = h.run("ps")
    m = re.search(r"^(\d+)\s+\|\s+\S+\s+\|\s+\w+\s+\|\s+clock", out, re.M)
    check("clock runs in the background (ps)", m, out)
    t1 = h.screen_row(24)[71:79]
    time.sleep(2.5)
    t2 = h.screen_row(24)[71:79]
    check("clock keeps ticking while the shell idles", re.match(r"\d\d:\d\d:\d\d", t2) and t1 != t2, f"{t1!r} -> {t2!r}")
    h.type("music\n")
    time.sleep(1)
    a = h.screen_row(24)[71:79]
    time.sleep(2.5)
    b = h.screen_row(24)[71:79]
    check("system not frozen while music plays (clock ticks)", a != b, f"{a!r} -> {b!r}")
    mk = h.mark()
    h.key("q")
    h.wait_for("Music stopped.", 10, source="serial")
    check("music stops with q", "Music stopped." in h.since(mk), h.since(mk))
    if m:
        out = h.run(f"kill {m.group(1)}")
        check("kill clock", "Process killed." in out and "clock" not in h.run("ps"), out)

    # ---------------------------------------------------------------- rename (O(1) mv)
    h.run("mkdir r1")
    h.run("cp intro.txt r1/x.txt")
    h.run("mv r1 n/r2")
    out = h.run("cat n/r2/x.txt")
    check("mv directory into another directory", "Nandemonai" in out and "r1" not in listing(h.run("ls")), out)
    h.run("cd n/r2")
    out = h.run("cat ../i.txt")
    check("'..' of a moved directory points to its new parent", "Nandemonai" in out, out)
    h.run("cd /")
    out = h.run("mv n n/r2/deeper")
    check("mv a directory into itself refused", "into itself" in out, out)
    out = h.run("mv intro.txt h2")
    check("mv onto an existing name refused", "already exists" in out, out)

    # ---------------------------------------------------------------- persistence
    h.run("mkdir persist")
    h.close()
    time.sleep(1)
    h = boot()
    names = listing(h.run("ls"))
    check("files persist across reboot", "persist" in names and "h2" in names, names)
    check("PATH persisted", "/bin" in h.run("export list"))
    h.close()

if "processes" in parts:
    h = boot()
    # ---------------------------------------------------------------- crash isolation
    if "crash" in listing(h.run("ls")):
        for mode, label, expect in [("p", "page fault on kernel memory", "Page Fault"),
                                    ("d", "division by zero", "Division By Zero"),
                                    ("g", "privileged instruction", "General Protection Fault"),
                                    ("s", "kernel pointer passed to a syscall", "invalid pointer"),
                                    ("w", "read() into kernel memory", "invalid pointer"),
                                    ("u", "unmapped request struct", "invalid pointer")]:
            out = h.run(f"crash {mode}")
            check(f"user crash isolated: {label}", expect in out and "killed" in out and "survived" not in out, out)
        check("shell and kernel healthy after 6 crashes", "Hello, World!" in h.run("hello"))
    else:
        check("crash test program present on the test disk", False, "insert tests/programs/crash first")

    # ---------------------------------------------------------------- process model
    h.run("hello")
    check("exit code 0 in $?", h.run("echo $?").strip().endswith("0"))
    h.run("crash e")
    out = h.run("echo $?")
    check("exit code 42 in $?", out.strip().endswith("42"), out)
    h.run("nosuchprog")
    check("command not found sets $? = 127", h.run("echo $?").strip().endswith("127"))

    h.type("crash l\n")  # busy loop
    time.sleep(2)
    h.key("ctrl-c")
    h.wait_for("^C", 10)
    time.sleep(0.5)
    check("Ctrl+C stops a busy-looping program", scr().rstrip().endswith("user@tapOS:/$"), h.screen()[-300:])
    check("Ctrl+C exit code 130", h.run("echo $?").strip().endswith("130"))

    h.type("crash k\n")  # sleeping in a blocking getchar
    time.sleep(1.5)
    h.key("ctrl-c")
    time.sleep(1.5)
    check("Ctrl+C stops a program sleeping in getchar", h.run("echo $?").strip().endswith("130"))
    h.type("crash k\n")
    time.sleep(1.5)
    h.type("A")
    time.sleep(1)
    check("blocking getchar wakes up on a key press (exit code = 'A')", h.run("echo $?").strip().endswith("65"))

    out = h.run("hello &")
    check("background job started with &", re.search(r"\[\d+\] hello running in background", out), out)
    time.sleep(1)
    # hello may already be finished when the prompt comes back: then "Done" is printed right there
    out += h.run("jobs")
    check("finished background job reported as Done once, then no jobs", len(re.findall(r"\[\d+\] Done\s+hello", out)) == 1 and out.rstrip().endswith("No background jobs."), out)
    for _ in range(20):  # 20 > 16 process slots: zombies must be reaped or exec would fail
        h.run("hello &")
    check("20 background jobs reaped (no zombie slot leak)", "Hello, World!" in h.run("hello"))

    h.run("clock")
    out = h.run("ps")
    m2 = re.search(r"^(\d+)\s+\|\s+1\s+\|\s+SLEEPING\s+\|\s+clock", out, re.M)
    check("ps shows PPID and the sleeping clock", m2 and re.search(r"^1\s+\|\s+-\s+\|\s+RUNNING\s+\|\s+shell", out, re.M), out)
    if m2:
        # reported by the reaping before the next prompt (like bash), so right after kill
        out = h.run(f"kill {m2.group(1)}") + h.run("jobs")
        check("killed background job reported as Killed", re.search(r"\[\d+\] Killed\s+clock", out) and "No background jobs." in out, out)

    # ---------------------------------------------------------------- line editing & keys
    h.run("clear")
    h.run("ls")
    h.key("up"); time.sleep(0.5)
    check("history: Up recalls the last command", scr().rstrip().endswith("user@tapOS:/$ ls"), h.screen()[-200:])
    h.key("up"); time.sleep(0.4); h.key("down"); time.sleep(0.4)
    check("history: Down returns to the most recent", scr().rstrip().endswith("user@tapOS:/$ ls"))
    h.key("down"); time.sleep(0.4)
    check("history: Down past the newest gives an empty line", scr().rstrip().endswith("user@tapOS:/$"))
    h.type("cat ntro.txt")
    for _ in range(8):
        h.key("left")
    h.type("i"); time.sleep(0.3)
    check("left arrow + insert in the middle of the line", scr().rstrip().endswith("$ cat intro.txt"), h.screen()[-200:])
    for _ in range(3):
        h.key("right")
    h.key("backspace"); h.type("x"); time.sleep(0.3)
    check("right arrow + backspace in the middle", scr().rstrip().endswith("$ cat intxo.txt"), h.screen()[-200:])
    h.key("ctrl-c"); time.sleep(0.5)
    check("Ctrl+C cancels the line", "^C" in h.screen() and scr().rstrip().endswith("$"), h.screen()[-200:])
    h.key("caps_lock"); h.type("ab"); h.key("caps_lock"); h.type("c"); time.sleep(0.3)
    check("Caps Lock", scr().rstrip().endswith("$ ABc"), h.screen()[-200:])
    h.key("ctrl-c"); time.sleep(0.3)
    h.type("mu\t"); time.sleep(0.4)
    check("tab autocomplete 'music'", scr().rstrip().endswith("$ music"), h.screen()[-200:])
    h.key("ctrl-c"); time.sleep(0.3)

    out = h.run("sh script.sh")
    check("sh script runs every line", "+ mkdir folderA" in out and "+ rm -r folderA" in out and "rm:" not in out, out)
    check("sh script cleaned up after itself", "folderA" not in listing(h.run("ls")))

    # ---------------------------------------------------------------- animations & game
    h.type("badapple\n")
    time.sleep(6)
    s = h.screen()
    check("badapple plays", s.count("@") > 50, s)
    h.key("q")
    check("badapple quits with q", "Bad Apple ended." in h.wait_for("Bad Apple ended.", 15))
    h.type("donut\n")
    time.sleep(4)
    check("donut renders", any(c in h.screen() for c in "$@#*"), h.screen())
    h.key("q")
    h.wait_for("Welcome back", 10)
    h.type("donut\n")
    time.sleep(3)
    h.key("ctrl-c")
    s = h.wait_for("Welcome back", 10)
    check("Ctrl+C stops donut (foreground program)", "user@tapOS:/$" in s, s)
    mk = h.mark()
    h.type("game\n"); time.sleep(1.5); h.type("q\n"); time.sleep(1.5)
    out = h.since(mk)
    check("game starts and quits", "GAME TEBAK ANGKA" in out and "Keluar dari permainan" in out, out)

    # ---------------------------------------------------------------- exit paths
    h.type("kill 1\n")
    check("killing the last process halts cleanly", "No process left to run" in h.wait_for("No process left", 10, source="serial"))
    h.close()

    h = boot()
    h.type("shutdown\n")
    end = time.time() + 30
    while time.time() < end and h.alive():
        time.sleep(0.5)
    check("shutdown powers off QEMU", not h.alive())
    h.close()

passed = sum(ok for _, ok in results)
print(f"\n{passed}/{len(results)} passed")
sys.exit(0 if passed == len(results) else 1)
