"""Drive tapOS in a headless QEMU.

Keys are typed through the QEMU monitor (sendkey). Output can be read in two ways:
  * screen()  - the 80x25 VGA text buffer, read from guest memory at 0xB8000
  * screendump() - the actual pixels (text or graphics mode) as (width, height, rgb bytes)
  * serial    - everything the kernel prints is mirrored to COM1, which QEMU writes
                to a file; unlike the screen it never scrolls away.

Example:
    h = TapOS("bin/OS2025.iso", "bin/test-storage.bin")
    h.wait_for_prompt()
    out = h.run("ls")          # serial output produced by the command
    print(h.screen())
    h.close()
"""
import atexit
import os
import re
import subprocess
import tempfile
import time

KEYMAP = {
    " ": "spc", "\n": "ret", "\b": "backspace", "\t": "tab", "-": "minus", "=": "equal",
    "/": "slash", ".": "dot", ",": "comma", ";": "semicolon", "'": "apostrophe",
    "[": "bracket_left", "]": "bracket_right", "\\": "backslash", "`": "grave_accent",
    "_": "shift-minus", ":": "shift-semicolon", '"': "shift-apostrophe", "*": "shift-8",
    "!": "shift-1", "@": "shift-2", "#": "shift-3", "$": "shift-4", "%": "shift-5",
    "&": "shift-7", "(": "shift-9", ")": "shift-0", "|": "shift-backslash",
    ">": "shift-dot", "<": "shift-comma", "?": "shift-slash", "+": "shift-equal",
}

PROMPT_RE = re.compile(r"user@tapOS:\S*\$ ?$")


class TapOS:
    def __init__(self, iso, disk, memory_mb=128):
        fd, self.serial_path = tempfile.mkstemp(prefix="tapos-serial-", suffix=".log")
        os.close(fd)
        args = [
            "qemu-system-i386", "-display", "none", "-no-reboot", "-m", str(memory_mb),
            "-audiodev", "none,id=snd0", "-machine", "pcspk-audiodev=snd0",
            "-drive", f"file={disk},format=raw,if=ide,index=0,media=disk",
            "-cdrom", iso, "-monitor", "stdio", "-serial", f"file:{self.serial_path}",
        ]
        self.p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, text=True, bufsize=1)
        # Never leave QEMU running (and holding the disk image lock) if a test crashes
        atexit.register(self.close)
        os.set_blocking(self.p.stdout.fileno(), False)
        self.dump_path = self.serial_path + ".ppm"
        self._read_until_monitor_prompt()

    # ------------------------------------------------------------------ monitor
    def _read_until_monitor_prompt(self, timeout=10):
        buf, end = "", time.time() + timeout
        while time.time() < end:
            try:
                chunk = self.p.stdout.read()
            except (BlockingIOError, TypeError):
                chunk = None
            if chunk:
                buf += chunk
                if buf.rstrip().endswith("(qemu)"):
                    return buf
            elif self.p.poll() is not None:
                return buf
            else:
                time.sleep(0.01)
        return buf

    def monitor(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        return self._read_until_monitor_prompt()

    def alive(self):
        return self.p.poll() is None

    # ------------------------------------------------------------------ output
    def screen(self):
        """Current 80x25 text screen (25 lines, trailing spaces stripped)."""
        out = self.monitor("xp /2000hx 0xb8000")
        body = out.split("\n", 1)[1] if "\n" in out else out
        cells = [int(v, 16) for v in re.findall(r"0x([0-9a-f]{4})\b", body)][:2000]
        chars = [chr(c & 0xFF) if 32 <= (c & 0xFF) < 127 else " " for c in cells]
        chars += [" "] * (2000 - len(chars))
        return "\n".join("".join(chars[r * 80:(r + 1) * 80]).rstrip() for r in range(25))

    def screen_row(self, row):
        return self.screen().splitlines()[row] if row < 25 else ""

    def serial(self):
        """Whole serial log, with CR removed and backspace sequences applied."""
        with open(self.serial_path, "rb") as f:
            raw = f.read().decode("latin-1").replace("\r", "")
        out = []
        i = 0
        while i < len(raw):
            if raw.startswith("\b \b", i):
                if out and out[-1] != "\n":
                    out.pop()
                i += 3
            else:
                out.append(raw[i])
                i += 1
        return "".join(out)

    def mark(self):
        return len(self.serial())

    def since(self, mark):
        return self.serial()[mark:]

    def screendump(self, save_as=None):
        """Screenshot of the emulated display: (width, height, RGB bytes)."""
        if os.path.exists(self.dump_path):
            os.unlink(self.dump_path)
        self.monitor(f"screendump {self.dump_path}")
        with open(self.dump_path, "rb") as f:
            data = f.read()
        magic, size, _depth, pixels = data.split(b"\n", 3)
        assert magic == b"P6", magic
        width, height = map(int, size.split())
        if save_as:
            with open(save_as, "wb") as f:
                f.write(data)
        return width, height, pixels

    # ------------------------------------------------------------------ input
    def hold(self, keys, ms):
        """Hold a key (or 'w-d' for several at once) for ms milliseconds.

        QEMU waits ms after every press and again after every release, and queues later
        keys behind that: wait for all of it, or the next key arrives too late.
        """
        self.monitor(f"sendkey {keys} {ms}")
        time.sleep(2 * len(keys.split("-")) * ms / 1000 + 0.05)

    def key(self, k, delay=0.03):
        self.monitor(f"sendkey {k}")
        time.sleep(delay)

    def type(self, text, delay=0.03):
        for ch in text:
            if ch.isalpha() and ch.isupper():
                k = "shift-" + ch.lower()
            elif ch.isalnum():
                k = ch
            else:
                k = KEYMAP[ch]
            self.key(k, delay)

    # ------------------------------------------------------------------ helpers
    def wait_for(self, text, timeout=60, source="screen"):
        end = time.time() + timeout
        while time.time() < end:
            if not self.alive():
                raise RuntimeError("QEMU exited")
            content = self.screen() if source == "screen" else self.serial()
            if text in content:
                return content
            time.sleep(0.3)
        raise TimeoutError(f"{text!r} not found in {source} after {timeout}s:\n{self.screen()}")

    def wait_for_prompt(self, timeout=180):
        return self.wait_for("user@tapOS:/$", timeout)

    def run(self, command, timeout=30):
        """Type a command, wait until the shell prints its prompt again and
        return everything the command printed (from the serial log)."""
        m = self.mark()
        self.type(command + "\n")
        end = time.time() + timeout
        out = ""
        while time.time() < end:
            out = self.since(m)
            lines = out.rstrip(" ").split("\n")
            # finished when a fresh prompt appears after the echoed command line
            if len(lines) >= 2 and PROMPT_RE.search(lines[-1]):
                break
            time.sleep(0.2)
        # strip the echoed command line and the trailing prompt
        lines = out.split("\n")
        return "\n".join(lines[1:-1])

    def close(self):
        if self.p.poll() is None:
            try:
                self.monitor("quit")
            except Exception:
                pass
            self.p.kill()
        self.p.wait()
        for path in (self.serial_path, self.dump_path):
            try:
                os.unlink(path)
            except OSError:
                pass
