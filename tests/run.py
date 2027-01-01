#!/usr/bin/env python3
"""Boots DarkOS in QEMU and uses it like a person would.

Commands go in over the serial port or as real key presses, and results are
read from the serial port or straight out of screen memory. Every test gets its
own machine, so they run side by side.

    python3 tests/run.py            run everything
    python3 tests/run.py pong disk  only tests with these words in their name
"""

import concurrent.futures
import os
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time
import traceback

ISO = "dist/x86_64/kernel.iso"
TIMEOUT = 20
PROMPT = re.compile(r"(?:^|\n)[^\n:]*:[^\n]*\$ $")
ESCAPE_CODES = re.compile(r"\r\x1b\[\d+C|\x1b\[[0-9;]*[A-Za-z]")
KEY_NAMES = {
    " ": "spc", "\n": "ret", "\t": "tab", ".": "dot", "/": "slash", "-": "minus",
    "|": "shift-backslash", ">": "shift-dot", "&": "shift-7", "_": "shift-minus",
}


class Machine:
    def __init__(self, folder, disk=None, memory="64", options=()):
        self.folder = folder
        self.output = ""
        self.lock = threading.Condition()
        monitor_path = os.path.join(folder, "monitor")
        if os.path.exists(monitor_path):
            os.remove(monitor_path)

        command = [
            "qemu-system-x86_64", "-m", memory, "-display", "none", "-boot", "d", "-cdrom", ISO,
            "-serial", "stdio", "-monitor", f"unix:{monitor_path},server=on,wait=off",
            *options,
        ]
        if disk:
            command += ["-drive", f"file={disk},format=raw,if=ide,index=0"]
        self.process = subprocess.Popen(
            command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        threading.Thread(target=self._collect, daemon=True).start()

        self.monitor = socket.socket(socket.AF_UNIX)
        for _ in range(200):
            try:
                self.monitor.connect(monitor_path)
                break
            except OSError:
                time.sleep(0.05)
        self.monitor.settimeout(TIMEOUT)
        self._monitor_reply()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.kill()
        self.process.wait()
        self.monitor.close()

    def _collect(self):
        while data := os.read(self.process.stdout.fileno(), 4096):
            with self.lock:
                self.output += data.decode("latin-1")
                self.lock.notify_all()

    def text(self, start=0):
        return ESCAPE_CODES.sub("", self.output[start:]).replace("\r\n", "\n")

    def wait_for(self, pattern, start=0, timeout=TIMEOUT):
        pattern = re.compile(pattern) if isinstance(pattern, str) else pattern
        with self.lock:
            if not self.lock.wait_for(lambda: pattern.search(self.text(start)), timeout):
                raise AssertionError(f"never saw {pattern.pattern!r} in:\n{self.text(start)[-1500:]}")
            return self.text(start)

    def boot(self):
        return self.wait_for(PROMPT)

    def send(self, text):
        self.process.stdin.write(text.encode())
        self.process.stdin.flush()

    def run(self, command):
        """Runs a command over the serial port and returns what it printed."""
        start = len(self.output)
        self.send(command + "\r")
        after_echo = re.compile(r"\n(?:[^$]*\n|[\s\S]*\n)?[^\n:]*:[^\n]*\$ $")
        text = self.wait_for(after_echo, start)
        lines = text.split("\n")
        return "\n".join(lines[1:-1])

    def _monitor_reply(self):
        reply = b""
        while not reply.endswith(b"(qemu) "):
            reply += self.monitor.recv(4096)
        return reply

    def command_monitor(self, command):
        self.monitor.sendall(command.encode() + b"\n")
        return self._monitor_reply()

    def press(self, *keys, hold=30):
        """Presses keys on the emulated PS/2 keyboard, one after the other."""
        for key in keys:
            self.command_monitor(f"sendkey {key} {hold}")
            time.sleep(hold / 1000 + 0.03)

    def type(self, text):
        self.press(*(KEY_NAMES.get(c, f"shift-{c.lower()}" if c.isupper() else c) for c in text))

    def screen(self):
        """The 25 rows of text that are on the screen."""
        path = os.path.join(self.folder, "vga")
        self.command_monitor(f'pmemsave 0xb8000 4000 "{path}"')
        with open(path, "rb") as file:
            cells = file.read()[::2]
        return [cells[i * 80:(i + 1) * 80].decode("cp437") for i in range(25)]

    def colors(self):
        """Like screen(), but the text color (0 to 15) of each character."""
        self.screen()
        with open(os.path.join(self.folder, "vga"), "rb") as file:
            cells = file.read()[1::2]
        return [[color & 15 for color in cells[i * 80:(i + 1) * 80]] for i in range(25)]

    def wait_for_screen(self, check, timeout=TIMEOUT):
        end = time.time() + timeout
        while time.time() < end:
            screen = self.screen()
            if check(screen):
                return screen
            time.sleep(0.05)
        raise AssertionError("the screen never looked right:\n" + "\n".join(screen))


def equal(actual, expected):
    assert actual == expected, f"expected {expected!r}, got {actual!r}"


def contains(text, *parts):
    for part in parts:
        assert part in text, f"expected {part!r} in:\n{text}"


def make_disk(folder, signature=b"DARKFS01"):
    path = os.path.join(folder, "disk.img")
    with open(path, "wb") as file:
        file.write(signature.ljust(2 * 1024 * 1024, b"\0"))
    return path


# ---- Tests -------------------------------------------------------------------


def test_boot(folder):
    with Machine(folder) as m:
        text = m.boot()
        contains(text, "Welcome to DarkOS", "Created by Sai-Sys-Cmd", "Hostname: darkos", "Memory:   63 MiB")
        contains(text, "files are lost when you turn it off")
        contains(m.screen()[0], "DarkOS", "memory")


def test_kernel_selftest(folder):
    with Machine(folder) as m:
        m.boot()
        for _ in range(3):  # leaks and damage would show up the second time
            contains(m.run("selftest"), "All tests passed.")


def test_files(folder):
    with Machine(folder) as m:
        m.boot()
        run = m.run
        equal(run("pwd"), "/home")
        equal(run("ls"), "welcome.txt")
        equal(run("ls /"), "bin/\netc/\nhome/\ntmp/")
        run("mkdir a a/b")
        run("echo one > a/x")
        run("echo two >> a/x")
        equal(run("cat a/x"), "one\ntwo")
        run("echo three > a/x")
        equal(run("cat a/x"), "three")
        run("cp a/x a/b")
        run("cp -r a copy")
        equal(run("find copy"), "copy/b\ncopy/b/x\ncopy/x")
        run("mv copy/x copy/renamed")
        run("mv copy/renamed copy/b")
        equal(run("ls copy/b"), "renamed\nx")
        equal(run("find . rena"), "./copy/b/renamed")
        contains(run("du"), "12  a/", "total")
        run("cd copy/b")
        equal(run("pwd"), "/home/copy/b")
        run("cd ../..")
        equal(run("pwd"), "/home")
        run("rm -r copy")
        equal(run("ls"), "a/\nwelcome.txt")
        run("touch empty")
        contains(run("ls -l"), "file        0", "dir")
        run("cd a/b")
        run("rm -r /home/a")
        equal(run("pwd"), "/")  # the directory we were in is gone


def test_mistakes_in_file_commands(folder):
    with Machine(folder) as m:
        m.boot()
        run = m.run
        contains(run("cat nope"), "no such file")
        contains(run("cat /home"), "is a directory")
        contains(run("cd welcome.txt"), "not a directory")
        contains(run("mkdir /home"), "already exists")
        contains(run("mkdir x/y"), "no such file")
        contains(run("rm /home"), "is a directory")
        contains(run("rm -r /"), "not allowed")
        run("mkdir d d/e")
        contains(run("rmdir d"), "not empty")
        contains(run("mv d d/e"), "not allowed")
        contains(run("cp d f"), "use cp -r")
        contains(run("cp -r d d/e"), "itself")
        contains(run("cp -r / d"), "itself")
        contains(run("cp welcome.txt welcome.txt"), "itself")
        contains(run("cp welcome.txt ."), "itself")
        contains(run("echo hi > /home"), "is a directory")
        contains(run("touch " + "n" * 40), "not a valid name")
        contains(run("mv"), "usage: mv")
        contains(run("cat"), "usage: cat")
        contains(run("wc a b c"), "usage: wc")
        contains(run("edit"), "usage: edit")
        contains(run("edit /home"), "is a directory")
        contains(run("cat welcome.txt"), "This is a real file now.")


def test_shell_syntax(folder):
    with Machine(folder) as m:
        m.boot()
        run = m.run
        equal(run("echo  a   b"), "a b")
        equal(run("echo 'a   b' \"c | d > e & f\""), "a   b c | d > e & f")
        equal(run("echo a|cat"), "a")
        equal(run("cat welcome.txt | grep echo | wc"), "1 lines, 4 words, 24 bytes")
        run("ls / | grep o > found")
        equal(run("cat found"), "home/")
        contains(run("nope"), "no such command")
        contains(run("echo a | nope"), "no such command")
        contains(run("| cat"), "expected a command first")
        contains(run("echo a |"), "expected a command after")
        contains(run("echo a >"), "expected a file name")
        contains(run("echo 'a"), "missing closing quote")
        contains(run("echo a > b | cat"), "a file and a pipe")
        contains(run("pong | cat"), "to itself")
        contains(run("echo " + "a " * 40), "too many arguments")
        equal(run(""), "")
        equal(run("   "), "")
        contains(run("help"), "Files", "pong", "snake", "edit", "Ctrl+C")
        contains(run("help cp"), "cp [-r] <from> <to>")


def test_system_commands(folder):
    with Machine(folder) as m:
        m.boot()
        run = m.run
        run("hostname midnight")
        equal(run("hostname"), "midnight")
        contains(m.text()[-40:], "midnight:/home$ ")
        date = run("date")
        assert re.fullmatch(r"\d{4}-\d\d-\d\d \d\d:\d\d:\d\d", date), date
        clock = time.mktime(time.strptime(date, "%Y-%m-%d %H:%M:%S")) - time.mktime(time.gmtime())
        assert abs(clock) < 5, f"the clock is off by {clock} seconds"
        before = time.time()
        run("sleep 2")
        assert 1.5 < time.time() - before < 4, "sleep took the wrong time"
        contains(run("free"), "Total", "Heap")
        contains(run("sysinfo"), "Uptime:")
        contains(run("history"), "hostname midnight", "sleep 2")
        contains(run("df"), "in memory only")
        contains(run("sync"), "there is no disk")


def test_typing_on_the_keyboard(folder):
    with Machine(folder) as m:
        m.boot()

        def typed(text, expected):
            start = len(m.output)
            m.type(text)
            m.press("ret")
            m.wait_for("\n" + re.escape(expected) + "\n", start)

        typed("echo Hello_World", "Hello_World")
        m.type("echo ")
        m.press("caps_lock")
        typed("aB", "Ab")
        m.press("caps_lock")

        # Fix a typo in the middle of the line, then go back through history
        m.type("echo hllo")
        m.press("left", "left", "left")
        start = len(m.output)
        m.type("e")
        m.press("ret")
        m.wait_for("\nhello\n", start)
        start = len(m.output)
        m.press("up", "up", "up", "ret")
        m.wait_for("\nHello_World\n", start)

        # Tab completes commands and paths
        start = len(m.output)
        m.type("whoa\t")
        m.press("ret")
        m.wait_for("\nroot ", start)
        start = len(m.output)
        m.type("cat wel\t")
        m.press("ret")
        m.wait_for("This is a real file now", start)
        start = len(m.output)
        m.type("ls /et\t\t")
        m.press("ret")
        m.wait_for("\n/etc/hostname\n", start)

        # Ctrl+C throws the line away
        start = len(m.output)
        m.type("echo no")
        m.press("ctrl-c")
        m.wait_for(r"\^C\n", start)
        equal(m.run("echo yes"), "yes")


def test_text_stays_in_place_on_the_screen(folder):
    """The 2025 version left bits of old text behind when it scrolled."""
    with Machine(folder) as m:
        m.boot()
        # Fill the whole scrollback with long lines, so old rows get reused
        m.run(f"echo {'x' * 70} > long")
        for _ in range(7):
            m.run("cat long >> long")
        m.run("cat long long long long long")
        for i in range(4):
            m.run(f"echo {i}")
        m.run("history")
        m.run("echo short")
        rows = [row.rstrip() for row in m.screen()]
        equal(rows[23:25], ["short", "darkos:/home$"])
        equal(rows[21:23], ["  8  history", "darkos:/home$ echo short"])

        # Lines of exactly 80 characters don't leave an empty line behind
        run = m.run
        run("clear")
        run(f"echo {'y' * 80}")
        rows = [row.rstrip() for row in m.screen()]
        equal(rows[2:4], ["y" * 80, "darkos:/home$"])

        # Page Up shows what scrolled away, and typing jumps back down
        for i in range(30):
            run(f"echo line{i}")
        assert not any("line5" == row.strip() for row in m.screen())
        m.press("pgup", "pgup")
        m.wait_for_screen(lambda rows: any("line14" == row.strip() for row in rows))
        m.press("a")
        m.wait_for_screen(lambda rows: rows[24].rstrip() == "darkos:/home$ a")


def test_multitasking(folder):
    with Machine(folder) as m:
        m.boot()
        run = m.run
        contains(run("spin &"), "running in the background")
        contains(run("spin &"), "running in the background")
        time.sleep(1)
        listing = run("ps")
        spinners = re.findall(r"(\d+)  \w+ +(\d+\.\d+)s  spin &", listing)
        equal(len(spinners), 2)
        times = [float(t) for _, t in spinners]
        assert min(times) > 0.1 and max(times) < 3 * min(times), f"unfair: {times}"

        clock = m.screen()[0]
        m.wait_for_screen(lambda rows: rows[0] != clock)  # the status bar still ticks

        m.send("top\r")
        m.wait_for_screen(lambda rows: sum("spin &" in row and "%" in row for row in rows) == 2
                          and any(re.search(r"[345]\d%  spin", row) for row in rows))
        m.send("q")
        m.wait_for_screen(lambda rows: rows[24].startswith("darkos:/home$") or any("ps" in r for r in rows[1:]))

        for task_id, _ in spinners:
            run(f"kill {task_id}")
        assert "spin" not in run("ps")
        contains(run("kill 0"), "can't run without it")
        contains(run("kill 999"), "no task 999")
        contains(run("kill abc"), "usage")


def test_background_output_while_typing(folder):
    with Machine(folder) as m:
        m.boot()
        m.send("cat welcome.txt &\r")
        m.wait_for("save them to the disk")
        m.press("e", "c", "h", "o")
        m.wait_for_screen(lambda rows: any(row.rstrip() == "darkos:/home$ echo" for row in rows))


def test_ctrl_c(folder):
    with Machine(folder) as m:
        m.boot()
        for command in ("sleep 1000", "spin"):
            start = len(m.output)
            m.send(command + "\r")
            time.sleep(0.7)
            m.press("ctrl-c")
            m.wait_for(r"\n[^\n]*\$ $", start, timeout=10)
        equal(m.run("echo alive"), "alive")
        assert "spin" not in m.run("ps")


def test_starting_many_tasks(folder):
    with Machine(folder) as m:
        m.boot()
        free = m.run("free")
        for _ in range(40):
            output = m.run("spin &")
        contains(output, "too many tasks are running")
        ids = re.findall(r"(\d+)  \w+ +\S+  spin", m.run("ps"))
        assert len(ids) >= 25, len(ids)
        for task_id in ids:
            m.run(f"kill {task_id}")
        for _ in range(40):
            m.run("echo hi")
        used = [int(re.search(r"Used +(\d+)", text)[1]) for text in (free, m.run("free"))]
        assert used[1] - used[0] < 300, f"memory leaked: {used} KiB"


def test_disk_keeps_files(folder):
    disk = make_disk(folder)
    with Machine(folder, disk) as m:
        contains(m.boot(), "2 MiB, ready")
        m.run("mkdir keep")
        m.run("echo survived > keep/me")
        equal(m.run("sync"), "Saved.")
        m.run("echo lost > keep/not-me")
    with Machine(folder, disk) as m:  # the first one had its plug pulled
        m.boot()
        equal(m.run("cat keep/me"), "survived")
        equal(m.run("ls keep"), "me")
        m.run("rm -r keep")
        m.run("echo rebooted > file")
        start = len(m.output)
        m.send("reboot\r")
        m.wait_for(r"Files saved\.[\s\S]*Welcome to DarkOS[\s\S]*\$ $", start)
        equal(m.run("ls"), "file\nwelcome.txt")
        m.send("shutdown\r")
        m.process.wait(timeout=20)
    with Machine(folder, disk) as m:
        m.boot()
        equal(m.run("cat file"), "rebooted")


def test_disk_survives_losing_power_while_saving(folder):
    disk = make_disk(folder)
    with Machine(folder, disk) as m:
        m.boot()
        m.run("echo first > file")
        equal(m.run("sync"), "Saved.")
        with open(disk, "rb") as file:
            first_header = file.read(512)
        m.run("echo second > file")
        equal(m.run("sync"), "Saved.")

    # Losing power after the files were written but before the header was
    with open(disk, "r+b") as file:
        file.write(first_header)
    with Machine(folder, disk) as m:
        m.boot()
        equal(m.run("cat file"), "first")

    # Damage the save that is in use: noticed, not loaded, and no crash
    with open(disk, "r+b") as file:
        file.seek(512 + 20)
        file.write(b"\xff\xff\xff")
    with Machine(folder, disk) as m:
        contains(m.boot(), "damaged and were not loaded")
        equal(m.run("ls"), "welcome.txt")


def test_disk_with_something_else_is_left_alone(folder):
    disk = make_disk(folder, b"somebody's precious data")
    with open(disk, "rb") as file:
        before = file.read()
    with Machine(folder, disk) as m:
        contains(m.boot(), "not a DarkOS disk, left alone")
        contains(m.run("sync"), "isn't a DarkOS disk")
        contains(m.run("mkfs"), "erases everything")
        with open(disk, "rb") as file:
            assert file.read() == before, "the disk was changed"
        contains(m.run("mkfs --erase-disk"), "Done")
        equal(m.run("sync"), "Saved.")
    with Machine(folder, disk) as m:
        contains(m.boot(), "ready")


def crash(folder, kind, *expected):
    with Machine(folder) as m:
        m.boot()
        start = len(m.output)
        m.send(f"crash {kind}\r")
        text = m.wait_for("Press R to restart", start)
        contains(text, "DarkOS crashed", "run_crash+0x", "run_job+0x", "task_start+0x", *expected)
        start = len(m.output)
        time.sleep(0.3)
        m.press("r")
        m.wait_for(r"Welcome to DarkOS[\s\S]*\$ $", start)


def test_crash_null_pointer(folder):
    crash(folder, "null", "Page fault", "write to address 0x0")


def test_crash_division(folder):
    crash(folder, "divide", "Division by zero")


def test_crash_heap(folder):
    crash(folder, "heap", "freed twice")


def test_crash_stack_overflow(folder):
    with Machine(folder) as m:
        m.boot()
        start = len(m.output)
        m.send("crash stack\r")
        contains(m.wait_for("Press R to restart", start), "Stack overflow", "run_crash+0x")


def used_memory(m):
    return int(re.search(r"Used +(\d+)", m.run("free"))[1])


def test_programs_are_kept_in_their_place(folder):
    with Machine(folder) as m:
        m.boot()
        run = m.run
        for attack, stopped in {
            "read": "tried to read from 0x100000, which isn't its memory",
            "write": "tried to write to 0x100000, which isn't its memory",
            "ask": "It refused.",
            "freeze": "did something only the kernel may do",
            "inject": "tried to run code at",
            "overflow": "tried to write to",
        }.items():
            output = run(f"intruder {attack}")
            contains(output, stopped)
            assert "shouldn't have" not in output, output
        assert "stolen" not in run("ls /tmp")
        contains(run("intruder"), "Other attacks", "isn't its memory")

        before = used_memory(m)
        for attack in ["read", "ask", "overflow"] * 10:
            run(f"intruder {attack}")
        for _ in range(5):  # stopping one while it's running
            m.send("snake\r")
            m.wait_for_screen(lambda rows: any("S N A K E" in row for row in rows))
            m.send("\x03")
            m.wait_for_screen(lambda rows: rows[1].strip() != "" or "S N A K E" not in "".join(rows))
        used = used_memory(m) - before
        assert used < 100, f"programs leaked {used} KiB"

        # Files that aren't programs, and programs that aren't in /bin
        run("cp /bin/intruder mine")
        contains(run("./mine ask"), "It refused.")
        run("cp welcome.txt /bin/text")
        contains(run("text"), "not a program")
        contains(run("./nope"), "no such command")
        contains(run("selftest"), "All tests passed.")


def at_prompt(rows):
    return any(row.rstrip() == "darkos:/home$" for row in rows)


def test_editor(folder):
    disk = make_disk(folder)
    with Machine(folder, disk) as m:
        m.boot()
        m.send("edit note.txt\r")
        m.wait_for_screen(lambda rows: "This is a new file" in rows[24])
        m.type("world\nthird")
        m.press("up", "home")
        m.type("hello\n")
        m.press("ctrl-s")
        rows = m.wait_for_screen(lambda rows: "Saved." in rows[24])
        equal([row.strip() for row in rows[2:6]], ["hello", "world", "third", ""])
        contains(rows[1], "note.txt", "line 2, column 1")
        m.press("ctrl-x")
        m.wait_for_screen(at_prompt)
        equal(m.run("cat note.txt"), "hello\nworld\nthird")

        # Leaving with changes asks first
        m.send("edit note.txt\r")
        m.wait_for_screen(lambda rows: "line 1, column 1" in rows[1])
        m.type("no")
        m.press("ctrl-x")
        m.wait_for_screen(lambda rows: "Save your changes?" in rows[24])
        m.press("n")
        m.wait_for_screen(at_prompt)
        equal(m.run("cat note.txt"), "hello\nworld\nthird")

        # A file that is longer and wider than the screen
        m.run(f"echo {'a' * 100}b > big")
        for _ in range(6):
            m.run("cat big >> big")
        m.send("edit big\r")
        m.wait_for_screen(lambda rows: "line 1, column 1" in rows[1])
        m.press("pgdn", "pgdn", "end")
        rows = m.wait_for_screen(lambda rows: "line 43, column 102" in rows[1])
        assert any(row.endswith("ab ") for row in rows), "it should scroll sideways"
        m.press("backspace", "delete", "y", "ctrl-x", "y")
        m.wait_for_screen(at_prompt)
        contains(m.run("wc big"), "63 lines")


def test_snake(folder):
    GREEN, HEAD, FOOD = 2, 10, 12

    with Machine(folder) as m:
        def find(color):
            return [(x // 2, y) for y, row in enumerate(m.colors()) for x in range(0, 80, 2)
                    if y > 1 and row[x] == color]

        def lined_up(axis):
            """Waits until the head is level with the food."""
            end = time.time() + 5
            while time.time() < end:
                head, food = find(HEAD), find(FOOD)
                if len(head) != 1 or len(food) != 1 or head[0][axis] == food[0][axis]:
                    return

        m.boot()
        m.send("snake\r")
        m.wait_for_screen(lambda rows: any("S N A K E" in row for row in rows))
        m.send("\r")
        for _ in range(10):  # there's some timing in this, so it may take a few games
            m.wait_for_screen(lambda rows: "Score: 0" in rows[1] and "GAME" not in "".join(rows))
            (head_x, head_y), (food_x, food_y) = find(HEAD)[0], find(FOOD)[0]
            if food_x > head_x + 3 and food_y != head_y:
                lined_up(0)
                m.send("s" if food_y > head_y else "w")
            else:
                m.send("s" if food_y >= head_y and head_y < 20 else "w")
                if food_y != head_y:
                    lined_up(1)
                else:
                    time.sleep(0.2)
                m.send("a" if food_x < head_x else "d")
            rows = m.wait_for_screen(lambda rows: any("GAME OVER" in row or "NEW BEST" in row for row in rows))
            if "Score: 0" not in rows[1]:
                break
            m.send("r")
        else:
            raise AssertionError("never managed to eat anything")
        contains("\n".join(rows), "NEW BEST")
        assert len(find(GREEN)) >= 4 and re.search(r"Score: (\d+)   Best: \1 ", rows[1]), rows[1]
        m.send("q")
        m.wait_for_screen(lambda rows: any("darkos:/home$ snake" in row for row in rows))
        equal(m.run("cat /etc/snake-best"), re.search(r"Score: (\d+)", rows[1])[1])


def pong_state(screen):
    def paddle(column):
        return [i for i, row in enumerate(screen) if row[column] == "\u2588"]
    ball = [(i, row.index("O")) for i, row in enumerate(screen) if i > 1 and "O" in row]
    return paddle(2), paddle(77), ball[0] if ball else None


def test_pong_two_players(folder):
    with Machine(folder) as m:
        m.boot()
        m.type("pong\n")
        m.wait_for_screen(lambda rows: any("P O N G" in row for row in rows))
        m.press("2")
        before = m.wait_for_screen(lambda rows: "P1: 0   P2: 0" in rows[1])
        left, right, _ = pong_state(before)
        equal((len(left), len(right)), (5, 5))

        # Both players at the same time, which the 2025 version couldn't do
        m.command_monitor("sendkey w-k 400")
        time.sleep(0.6)
        new_left, new_right, _ = pong_state(m.screen())
        assert new_left[0] < left[0] and new_right[0] > right[0], "both paddles should have moved"
        m.command_monitor("sendkey w 1500")
        time.sleep(1.7)
        equal(pong_state(m.screen())[0], [2, 3, 4, 5, 6])  # stops at the edge

        m.press("p")
        m.wait_for_screen(lambda rows: any("PAUSED" in row for row in rows))
        paused = m.screen()[1:]
        time.sleep(0.5)
        equal(m.screen()[1:], paused)
        m.press("p", "q")
        rows = m.wait_for_screen(lambda rows: any("darkos:/home$ pong" in row for row in rows))
        contains("\n".join(rows), "Welcome to DarkOS")  # what was there before came back


def test_pong_speed(folder):
    """In 2025 it ran as fast as the CPU could, and was over in a blink."""
    with Machine(folder) as m:
        m.boot()
        m.type("pong\n")
        m.wait_for_screen(lambda rows: any("P O N G" in row for row in rows))
        m.press("2")

        # The ball starts in the middle, column 40. It can't reach a paddle in
        # these 28 columns, so this takes 1.1 seconds wherever it's going.
        def when_it_has_moved(columns):
            def check(rows):
                ball = pong_state(rows)[2]
                return "P1: 0   P2: 0" in rows[1] and ball and abs(ball[1] - 40) >= columns
            m.wait_for_screen(check)
            return time.time()

        start = when_it_has_moved(4)
        took = when_it_has_moved(32) - start
        assert 0.8 < took < 3, f"the ball took {took:.2f}s"


def test_pong_whole_game(folder):
    # This machine's clock jumps ahead whenever it has nothing to do, so a game
    # nobody plays, which takes 45 seconds, is over much sooner.
    with Machine(folder, options=["-icount", "shift=2,sleep=off"]) as m:
        m.boot()
        m.send("pong\r")
        m.wait_for_screen(lambda rows: any("P O N G" in row for row in rows))
        m.send("2")
        rows = m.wait_for_screen(lambda rows: any("WINS" in row for row in rows), timeout=60)
        assert re.search(r"P1: 7   P2: [0-6] |P1: [0-6]   P2: 7 ", rows[1]), rows[1]
        m.send("r")
        m.wait_for_screen(lambda rows: not any("WINS" in row for row in rows))
        m.send("\x03")
        m.wait_for_screen(lambda rows: any("darkos:/home$ pong" in row for row in rows))
        equal(m.run("echo back"), "back")


def main():
    words = sys.argv[1:]
    tests = {name[5:]: test for name, test in globals().items()
             if name.startswith("test_") and (not words or any(word in name for word in words))}
    failed = []

    def run(name):
        with tempfile.TemporaryDirectory() as folder:
            start = time.time()
            try:
                tests[name](folder)
                return name, time.time() - start, None
            except Exception:
                return name, time.time() - start, traceback.format_exc()

    workers = min(8, os.cpu_count() or 1)
    with concurrent.futures.ThreadPoolExecutor(workers) as pool:
        for done in concurrent.futures.as_completed([pool.submit(run, name) for name in tests]):
            name, seconds, error = done.result()
            print(f"{'FAILED' if error else 'ok':6}  {seconds:5.1f}s  {name}", flush=True)
            if error:
                failed.append(name)
                print(error)

    print(f"\n{len(tests) - len(failed)} of {len(tests)} tests passed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
