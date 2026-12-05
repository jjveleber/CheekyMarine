"""Run tx-test.sh and listen-only.sh against shims on a pseudo-terminal.

The shims never call real sudo, ip, cansend, candump or systemctl."""
import grp
import os
import pty
import pwd
import re
import select
import signal
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

from outinglib.txframes import frames

TOOLS = Path(__file__).resolve().parents[1]
SHIMS = Path(__file__).resolve().parent / "shims"
PROMPT = "Ctrl-C to abort "
HANGUP = object()  # answer: close the pty master (terminal hangup)
LIMIT = 60  # seconds before a hung script fails the test


def late(data, delay=1.5):
    """An answer sent after a pause, so typeahead has been handled."""
    def send():
        time.sleep(delay)
        return data
    return send


class ScriptCase(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.tmp = Path(d.name)
        self.set_state("can", "listen")
        raw = self.tmp / "raw"
        raw.mkdir()
        future = time.time() + 3600
        (raw / "n2k-000001-20261203-100000.log").write_text(
            "".join("(%.6f) can0 19F51200#0102030405060708\n"
                    % (future + i) for i in range(3)))
        self.env = dict(
            os.environ, SHIM_DIR=str(self.tmp),
            PATH="%s:%s" % (SHIMS, os.environ["PATH"]),
            TX_DIR=str(self.tmp), OUTING_RAWLOG=str(raw),
            OUTING_MARKS=str(self.tmp / "marks.jsonl"),
            TX_WAIT_NORMAL="0.1", TX_WAIT_CLAIM="0.1",
            TX_WAIT_REQUEST="0.1")
        self.env.pop("SUDO_USER", None)  # set it per test
        self.addCleanup(self.kill_candump)

    def kill_candump(self):
        pid = self.candump_pid()
        if pid:
            try:
                os.kill(pid, signal.SIGKILL)
            except ProcessLookupError:
                pass

    def set_state(self, kind, mode):
        (self.tmp / "state").write_text("kind=%s\nmode=%s\n" % (kind, mode))

    def log(self, name):
        p = self.tmp / name
        return p.read_text().splitlines() if p.exists() else []

    def sets(self):
        return [x for x in self.log("ip.log") if x.startswith("ip link set")]

    def cansends(self):
        return [x.split()[-1] for x in self.log("cansend.log")]

    def candump_pid(self):
        p = self.tmp / "candump.pid"
        return int(p.read_text()) if p.exists() else None

    def alive(self, pid):
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            return False
        return True

    def run_pty(self, argv, answers=()):
        """Run on a pty. answers[i] is sent at prompt i+1: b"\\n" for
        Enter, b"\\x03" for Ctrl-C. Returns (exit status, output)."""
        pid, fd = pty.fork()
        if pid == 0:
            os.chdir(TOOLS)
            os.execvpe(argv[0], argv, self.env)
        out = b""
        seen = 0
        deadline = time.time() + LIMIT
        status = None
        try:
            while time.time() < deadline:
                r, _, _ = select.select([fd], [], [], 0.2)
                if r:
                    try:
                        chunk = os.read(fd, 4096)
                    except OSError:
                        chunk = b""
                    if not chunk:
                        break
                    out += chunk
                    if out.count(PROMPT.encode()) > seen:
                        seen += 1
                        if seen <= len(answers):
                            ans = answers[seen - 1]
                            if callable(ans):
                                ans = ans()
                            if ans is HANGUP:
                                os.close(fd)
                                fd = None
                                break
                            os.write(fd, ans)
            if fd is None:
                pass
            elif time.time() >= deadline:
                self.fail("script hung; output so far:\n%s"
                          % out.decode(errors="replace"))
            while time.time() < deadline:
                wpid, status = os.waitpid(pid, os.WNOHANG)
                if wpid:
                    pid = None
                    break
                time.sleep(0.05)
            else:
                self.fail("script did not exit")
        finally:
            if pid:
                os.kill(pid, signal.SIGKILL)
                os.waitpid(pid, 0)
            if fd is not None:
                os.close(fd)
        return os.waitstatus_to_exitcode(status), out.decode(
            errors="replace")

    def run_plain(self, argv, stdin=subprocess.DEVNULL):
        r = subprocess.run(argv, cwd=TOOLS, env=self.env, stdin=stdin,
                           capture_output=True, text=True, timeout=LIMIT)
        return r.returncode, r.stdout + r.stderr

    def tx(self, sa, answers):
        return self.run_pty(["bash", str(TOOLS / "tx-test.sh"), str(sa)],
                            answers)


class ListenOnlyTest(ScriptCase):
    def test_shims_present(self):
        for n in ("sudo", "ip", "cansend", "candump", "systemctl", "id",
                  "chown"):
            self.assertTrue(os.access(SHIMS / n, os.X_OK), n)

    def test_listen_only_as_root_skips_sudo(self):
        # restore from tx-test runs as root: no sudo, no password, no tty
        self.set_state("can", "normal")
        rc, out = self.run_plain(["bash", str(TOOLS / "listen-only.sh")])
        self.assertEqual(rc, 0, out)
        self.assertEqual(self.log("sudo.log"), [])
        self.assertIn("ip link set can0 type can bitrate 250000 "
                      "listen-only on", self.sets())

    def test_listen_only_by_hand_uses_sudo(self):
        self.set_state("can", "normal")
        self.env["SHIM_UID"] = "1000"
        rc, out = self.run_plain(["bash", str(TOOLS / "listen-only.sh")])
        self.assertEqual(rc, 0, out)
        self.assertIn("can0: LISTEN-ONLY", out)
        self.assertIn("sudo ip link set can0 type can bitrate 250000 "
                      "listen-only on", self.log("sudo.log"))

    def test_listen_only_can(self):
        self.set_state("can", "normal")
        rc, out = self.run_plain(["bash", str(TOOLS / "listen-only.sh")])
        self.assertEqual(rc, 0, out)
        self.assertIn("can0: LISTEN-ONLY", out)
        self.assertIn("ip link set can0 type can bitrate 250000 "
                      "listen-only on", self.sets())

    def test_listen_only_vcan(self):
        self.set_state("vcan", "listen")
        rc, out = self.run_plain(["bash", str(TOOLS / "listen-only.sh")])
        self.assertEqual(rc, 0, out)
        self.assertIn("vcan: mode switch skipped", out)
        self.assertEqual(self.sets(), [])

    def test_listen_only_fails_loudly(self):
        self.set_state("can", "normal")
        self.env["SHIM_STUCK"] = "1"
        rc, out = self.run_plain(["bash", str(TOOLS / "listen-only.sh")])
        self.assertEqual(rc, 1)
        self.assertNotIn("can0: LISTEN-ONLY", out)


class TxTestTest(ScriptCase):
    def assert_restored(self):
        # The brief says the last `ip link set` holds "listen-only on",
        # but listen-only.sh must end with `up` (the mode can only be
        # set while the interface is down). So: the last mode setting
        # is "on", and only the closing `up` follows it.
        sets = self.sets()
        modes = [i for i, s in enumerate(sets) if "listen-only" in s]
        self.assertIn("listen-only on", sets[modes[-1]])
        self.assertEqual(sets[modes[-1] + 1:], ["ip link set can0 up"])
        pid = self.candump_pid()
        if pid:
            self.assertFalse(self.alive(pid), "candump still running")

    def test_full_run(self):
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertEqual(rc, 0, out)
        self.assertEqual(self.cansends(), [f for _, f in frames(240)])
        self.assert_restored()
        self.assertEqual(len(self.log("cansend.log")), 4)
        self.assertIn("listen-only off", " ".join(self.sets()))
        self.assertIn("tx-test done", out)
        marks = (self.tmp / "marks.jsonl").read_text()
        self.assertIn("tx-test start", marks)
        self.assertIn("tx-test end", marks)

    def test_full_run_as_root_never_uses_sudo_for_ip(self):
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertEqual(rc, 0, out)
        self.assertFalse([x for x in self.log("sudo.log") if " ip " in
                          " %s " % x], self.log("sudo.log"))

    def test_restore_before_final_census(self):
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertEqual(rc, 0, out)
        self.assertIn("suggested free address", out)
        self.assertLess(out.index("Restoring listen-only"),
                        out.index("suggested free address"))
        self.assert_restored()

    def test_steps_run_as_invoking_user(self):
        # sudo ./tx-test.sh: outing.py runs as SUDO_USER, so marks.jsonl
        # stays theirs; the files root creates are given back to them.
        user = pwd.getpwuid(os.getuid()).pw_name
        self.env["SUDO_USER"] = user
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertEqual(rc, 0, out)
        sudo = self.log("sudo.log")
        steps = [x for x in sudo if "outing.py" in x]
        for cmd in ("status", "mark", "txcheck", "frames", "census"):
            self.assertTrue(
                [x for x in steps if " %s" % cmd in x], (cmd, sudo))
        self.assertTrue(all(x.startswith("sudo -u %s -- " % user)
                            for x in steps), steps)
        chowns = " ".join(self.log("chown.log"))
        group = grp.getgrgid(pwd.getpwnam(user).pw_gid).gr_name
        self.assertIn("chown %s:%s " % (user, group), chowns)
        self.assertIn("tx-test-", chowns)
        self.assertIn("-baseline.json", chowns)
        self.assertIn(".log", chowns)
        self.assertTrue(os.access(self.tmp / "marks.jsonl", os.W_OK))
        self.assertIn("tx-test end",
                      (self.tmp / "marks.jsonl").read_text())

    def test_no_sudo_user_runs_steps_directly(self):
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertEqual(rc, 0, out)
        self.assertEqual(self.log("sudo.log"), [])
        self.assertEqual(self.log("chown.log"), [])

    def test_refuses_without_root(self):
        self.env["SHIM_UID"] = "1000"
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertNotEqual(rc, 0)
        self.assertIn("refused", out)
        self.assertIn("sudo ./tx-test.sh", out)
        self.assertEqual(self.sets(), [])
        self.assertEqual(self.cansends(), [])
        self.assertFalse((self.tmp / "marks.jsonl").exists())

    def test_full_run_vcan(self):
        self.set_state("vcan", "listen")
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertEqual(rc, 0, out)
        self.assertEqual(len(self.cansends()), 4)
        self.assertEqual(self.sets(), [])

    def test_prompt_shows_exact_cansend_line(self):
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertIn("cansend can0 18EEFFF0#EEC4C0FF0082F1C0", out)

    def test_ctrl_c_at_second_prompt_sends_nothing(self):
        rc, out = self.tx(240, [b"\n", b"\x03"])
        self.assertEqual(rc, 130, out)
        self.assertEqual(self.cansends(), [])
        self.assert_restored()
        on = [s for s in self.sets() if "listen-only on" in s]
        self.assertEqual(len(on), 1, "restore must run once")

    def test_ctrl_c_writes_abort_mark(self):
        rc, out = self.tx(240, [b"\n", b"\x03"])
        self.assertEqual(rc, 130, out)
        marks = (self.tmp / "marks.jsonl").read_text()
        self.assertIn("tx-test start", marks)
        self.assertIn("tx-test abort", marks)
        self.assertNotIn("tx-test end", marks)
        self.assert_restored()

    def test_full_run_writes_no_abort_mark(self):
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertEqual(rc, 0, out)
        self.assertNotIn("tx-test abort",
                         (self.tmp / "marks.jsonl").read_text())

    def test_abort_mark_contains_no_other_mark(self):
        # --since-mark matches the newest mark CONTAINING the text
        texts = {"tx-test start", "tx-test end"}
        for f in [TOOLS / "README.md", TOOLS / "ANALYST.md",
                  *sorted((TOOLS / "checklists").glob("*.md"))]:
            texts.update(re.findall(r'mark "([^"]+)"', f.read_text()))
        self.assertIn("breaker on", texts)
        for t in texts:
            self.assertNotIn(t.lower(), "tx-test abort", t)
            self.assertNotIn("tx-test abort", t.lower(), t)

    def test_ctrl_c_after_claim(self):
        rc, out = self.tx(240, [b"\n", b"\n", b"\x03"])
        self.assertEqual(rc, 130, out)
        self.assertEqual(self.cansends(), [frames(240)[0][1]])
        self.assert_restored()

    def test_ctrl_c_at_first_prompt(self):
        rc, out = self.tx(240, [b"\x03"])
        self.assertEqual(rc, 130, out)
        self.assertEqual(self.cansends(), [])
        self.assert_restored()

    def test_sigterm_restores(self):
        pid, fd = pty.fork()
        if pid == 0:
            os.chdir(TOOLS)
            os.execvpe("bash", ["bash", str(TOOLS / "tx-test.sh"), "240"],
                       self.env)
        try:
            out = b""
            deadline = time.time() + LIMIT
            while PROMPT.encode() not in out:
                self.assertLess(time.time(), deadline, "no prompt")
                if select.select([fd], [], [], 0.2)[0]:
                    out += os.read(fd, 4096)
            os.kill(pid, signal.SIGTERM)
            while True:
                try:
                    if not os.read(fd, 4096):
                        break
                except OSError:
                    break
            _, status = os.waitpid(pid, 0)
            pid = None
        finally:
            if pid:
                os.kill(pid, signal.SIGKILL)
                os.waitpid(pid, 0)
            os.close(fd)
        self.assertEqual(os.waitstatus_to_exitcode(status), 143)
        self.assert_restored()

    def test_hangup_restores(self):
        rc, out = self.tx(240, [b"\n", HANGUP])
        self.assertEqual(rc, 129)
        self.assertEqual(self.cansends(), [])
        self.assert_restored()

    def test_eof_with_hup_ignored_restores(self):
        # nohup case: HUP cannot be trapped; stdin dies during a wait
        # while output still works (redirected). The drain must not
        # spin on EOF: the prompt read sees it and restore runs.
        out_file = self.tmp / "out.txt"
        pid, fd = pty.fork()
        if pid == 0:
            signal.signal(signal.SIGHUP, signal.SIG_IGN)
            os.chdir(TOOLS)
            os.execvpe("bash", ["bash", "-c", 'exec bash "$0" 240 >"$1" '
                                '2>&1', str(TOOLS / "tx-test.sh"),
                                str(out_file)], self.env)
        status = None
        try:
            deadline = time.time() + LIMIT
            while PROMPT not in (out_file.read_text()
                                 if out_file.exists() else ""):
                self.assertLess(time.time(), deadline, "no prompt")
                time.sleep(0.05)
            os.write(fd, b"\n")
            os.close(fd)
            fd = None
            while time.time() < deadline:
                wpid, status = os.waitpid(pid, os.WNOHANG)
                if wpid:
                    pid = None
                    break
                time.sleep(0.05)
            else:
                self.fail("script spins after the terminal died")
        finally:
            if pid:
                os.kill(pid, signal.SIGKILL)
                os.waitpid(pid, 0)
            if fd is not None:
                os.close(fd)
        self.assertNotEqual(os.waitstatus_to_exitcode(status), 0)
        self.assertEqual(self.cansends(), [])
        self.assert_restored()

    def test_hangup_after_claim_restores(self):
        rc, out = self.tx(240, [b"\n", b"\n", HANGUP])
        self.assertEqual(rc, 129)
        self.assertEqual(self.cansends(), [frames(240)[0][1]])
        self.assert_restored()

    def test_typeahead_does_not_confirm_next_prompt(self):
        rc, out = self.tx(240, [b"\n\n", late(b"\x03")])
        self.assertEqual(rc, 130, out)
        self.assertEqual(self.cansends(), [])
        self.assert_restored()

    def test_typeahead_during_wait_is_dropped(self):
        rc, out = self.tx(240, [b"\n", b"\n\n", late(b"\x03")])
        self.assertEqual(rc, 130, out)
        self.assertEqual(self.cansends(), [frames(240)[0][1]])

    def inject_foreign_claim(self):
        (self.tmp / "inject").write_text("x")
        time.sleep(0.5)
        return b"\n"

    def test_foreign_claim_between_checks_is_caught(self):
        rc, out = self.tx(240, [b"\n", b"\n", self.inject_foreign_claim])
        self.assertEqual(rc, 1, out)
        self.assertIn("address 240 claimed by another device", out)
        self.assertEqual(self.cansends(), [frames(240)[0][1],
                                           frames(240)[1][1]])
        self.assert_restored()

    def test_txcheck_failure_restores(self):
        self.env["SHIM_ERRORS"] = "1"
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertEqual(rc, 1, out)
        self.assertIn("txcheck found problems", out)
        self.assertEqual(self.cansends(), [])
        self.assert_restored()

    def test_restore_failure_is_loud(self):
        self.env["SHIM_STUCK"] = "1"
        rc, out = self.tx(240, [b"\n", b"\x03"])
        self.assertNotEqual(rc, 0)
        self.assertIn("PULL THE ADAPTER USB CABLE", out)

    def test_restore_failure_is_last_word(self):
        self.env["SHIM_STUCK"] = "1"
        rc, out = self.tx(240, [b"\n"] * 5)
        self.assertEqual(rc, 1, out)
        self.assertEqual(len(self.cansends()), 4)
        self.assertNotIn("tx-test done", out)
        lines = [x for x in out.splitlines() if x.strip()]
        self.assertIn("PULL THE ADAPTER USB CABLE", lines[-1])
        self.assertNotIn("tx-test end",
                         (self.tmp / "marks.jsonl").read_text())

    def test_refuses_bad_sa(self):
        for sa in ("10", "127", "252", "abc"):
            rc, out = self.tx(sa, [])
            self.assertNotEqual(rc, 0, sa)
            self.assertEqual(self.sets(), [], sa)
            self.assertEqual(self.cansends(), [], sa)

    def test_refuses_without_args(self):
        rc, out = self.run_pty(["bash", str(TOOLS / "tx-test.sh")])
        self.assertNotEqual(rc, 0)
        self.assertEqual(self.sets(), [])

    def test_refuses_without_tty(self):
        rc, out = self.run_plain(["bash", str(TOOLS / "tx-test.sh"),
                                  "240"])
        self.assertNotEqual(rc, 0)
        self.assertEqual(self.sets(), [])
        self.assertEqual(self.cansends(), [])

    def test_refuses_when_not_listen_only(self):
        self.set_state("can", "normal")
        rc, out = self.tx(240, [])
        self.assertNotEqual(rc, 0)
        self.assertIn("not listen-only", out)
        self.assertEqual(self.sets(), [])


class AutoTest(ScriptCase):
    """tx-test.sh --auto: no terminal, no prompts, paced by the bus."""
    assert_restored = TxTestTest.assert_restored

    def setUp(self):
        super().setUp()
        self.env.update(TX_BASELINE_S="1", TX_PRESEND_S="0",
                        SHIM_BEAT="100000")

    def auto(self, sa=240, on_line=None, close_on=None):
        """Run with stdin from /dev/null and output on a pipe. on_line is
        called with each output line; when a line contains close_on, the
        pipe is closed (the reader died). Returns (status, output)."""
        p = subprocess.Popen(
            ["bash", str(TOOLS / "tx-test.sh"), "--auto", str(sa)],
            cwd=TOOLS, env=self.env, stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.proc = p
        out = b""
        done = 0
        deadline = time.time() + LIMIT
        try:
            while p.stdout is not None:
                self.assertLess(time.time(), deadline, "script hung:\n%s"
                                % out.decode(errors="replace"))
                if not select.select([p.stdout], [], [], 0.2)[0]:
                    continue
                chunk = os.read(p.stdout.fileno(), 4096)
                if not chunk:
                    break
                out += chunk
                lines = out.decode(errors="replace").split("\n")[:-1]
                for line in lines[done:]:
                    if on_line:
                        on_line(line)
                    if close_on and close_on in line:
                        p.stdout.close()
                        p.stdout = None
                        break
                done = len(lines)
            p.wait(timeout=max(1, deadline - time.time()))
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
            if p.stdout is not None:
                p.stdout.close()
        return p.returncode, out.decode(errors="replace")

    def marks(self):
        p = self.tmp / "marks.jsonl"
        return p.read_text() if p.exists() else ""

    def when(self, text, action):
        def on_line(line):
            if text in line:
                action()
        return on_line

    def assert_aborted(self):
        self.assert_restored()
        self.assertIn("tx-test abort", self.marks())
        self.assertNotIn("tx-test end", self.marks())

    def test_auto_full_run(self):
        self.env["TX_PRESEND_S"] = "2"
        rc, out = self.auto()
        self.assertEqual(rc, 0, out)
        self.assertEqual(self.cansends(), [f for _, f in frames(240)])
        self.assert_restored()
        self.assertIn("listen-only off", " ".join(self.sets()))
        # each exact cansend line, then a countdown of one line a second
        lines = out.splitlines()
        for _, f in frames(240):
            i = lines.index("  cansend can0 " + f)
            self.assertEqual(lines[i + 1:i + 3],
                             ["sending in 2 s", "sending in 1 s"], out)
        self.assertEqual(out.count("sending in"), 8, out)
        self.assertNotIn(PROMPT, out)
        self.assertIn("source 35 (0x23)", out)
        # after normal mode, then before and after each of the 4 sends
        self.assertEqual(out.count("live: all 1 baseline sources heard"),
                         9, out)
        self.assertIn("stop file: %s" % (self.tmp / "tx-stop"), out)
        self.assertIn("warning: countdown 2 s", out)
        self.assertLess(out.index("Restoring listen-only"),
                        out.index("suggested free address"))
        self.assertIn("tx-test done", out)
        self.assertIn("tx-test start", self.marks())
        self.assertIn("tx-test end", self.marks())
        self.assertNotIn("tx-test abort", self.marks())
        self.assertTrue(all(len(x) <= 72 for x in out.splitlines()), out)

    def test_auto_as_root_never_uses_sudo_for_ip(self):
        self.env["SUDO_USER"] = pwd.getpwuid(os.getuid()).pw_name
        rc, out = self.auto()
        self.assertEqual(rc, 0, out)
        self.assertFalse([x for x in self.log("sudo.log") if " ip " in
                          " %s " % x], self.log("sudo.log"))

    def test_auto_refuses_without_root(self):
        self.env["SHIM_UID"] = "1000"
        rc, out = self.auto()
        self.assertNotEqual(rc, 0)
        self.assertIn("sudo -n ./tx-test.sh --auto 240", out)
        self.assertEqual(self.sets(), [])
        self.assertEqual(self.marks(), "")

    def test_auto_refuses_bad_sa(self):
        rc, out = self.auto(sa=252)
        self.assertNotEqual(rc, 0)
        self.assertEqual(self.sets(), [])

    def test_auto_refuses_when_not_listen_only(self):
        self.set_state("can", "normal")
        rc, out = self.auto()
        self.assertNotEqual(rc, 0)
        self.assertIn("not listen-only", out)
        self.assertEqual(self.sets(), [])

    def test_auto_refuses_silent_bus(self):
        self.env["SHIM_BEAT"] = "0"
        rc, out = self.auto()
        self.assertNotEqual(rc, 0, out)
        self.assertIn("bus silent, A1 not met", out)
        self.assertNotIn("listen-only off", " ".join(self.sets()))
        self.assertEqual(self.cansends(), [])
        self.assert_aborted()

    def test_auto_aborts_when_source_goes_silent(self):
        # beats for about 1.5 s, then silent; the check after normal
        # mode comes after the 10 s floor
        self.env.update(SHIM_BEAT="25", TX_WAIT_NORMAL="13")
        rc, out = self.auto()
        self.assertEqual(rc, 1, out)
        self.assertIn("source 35 (0x23) dropped", out)
        self.assertIn("txcheck found problems", out)
        self.assertEqual(self.cansends(), [])
        self.assert_aborted()

    def test_auto_stop_file_before_send(self):
        rc, out = self.auto(on_line=self.when(
            "Waiting", lambda: (self.tmp / "tx-stop").write_text("")))
        self.assertNotEqual(rc, 0, out)
        self.assertIn("stop file found", out)
        self.assertEqual(self.cansends(), [])
        self.assert_aborted()

    def test_auto_stop_file_mid_countdown(self):
        # created after the first tick of the request 126996 countdown
        self.env["TX_PRESEND_S"] = "3"
        seen = []

        def on_line(line):
            if "Next: request 126996" in line:
                seen.append(line)
            elif seen and line == "sending in 3 s":
                (self.tmp / "tx-stop").write_text("")
        rc, out = self.auto(on_line=on_line)
        self.assertNotEqual(rc, 0, out)
        self.assertIn("stop file found", out)
        self.assertEqual(self.cansends(), [frames(240)[0][1]])
        tail = out[out.index("Next: request 126996"):]
        self.assertNotIn("sending in 1 s", tail)
        self.assert_aborted()

    def test_auto_removes_stale_stop_file(self):
        (self.tmp / "tx-stop").write_text("")
        rc, out = self.auto()
        self.assertEqual(rc, 0, out)
        self.assertIn("removed stale stop file", out)
        self.assertLess(out.index("removed stale stop file"),
                        out.index("baseline"))
        self.assertEqual(len(self.cansends()), 4)

    def test_auto_foreign_claim_aborts(self):
        self.env["TX_PRESEND_S"] = "1"  # a real countdown to inject in
        rc, out = self.auto(on_line=self.when(
            "Next: request 126996",
            lambda: (self.tmp / "inject").write_text("x")))
        self.assertEqual(rc, 1, out)
        self.assertIn("address 240 claimed by another device", out)
        # injected during the countdown: the check before the send
        # catches it, so request 126996 never goes out
        self.assertEqual(self.cansends(), [frames(240)[0][1]])
        self.assert_aborted()

    def test_auto_counter_rise_aborts(self):
        self.env["SHIM_ERRORS"] = "1"
        rc, out = self.auto()
        self.assertEqual(rc, 1, out)
        self.assertIn("txcheck found problems", out)
        self.assertEqual(self.cansends(), [])
        self.assert_aborted()

    def test_auto_dead_output_restores(self):
        # The reader of the output dies while can0 is in normal mode:
        # a write to the dead pipe must not kill the script unrestored.
        self.env["TX_WAIT_NORMAL"] = "1"
        rc, out = self.auto(close_on="Waiting 1 s")
        self.assertNotEqual(rc, 0)
        self.assertIn("listen-only off", " ".join(self.sets()))
        self.assertEqual(self.cansends(), [])
        self.assert_restored()

    def test_auto_refuses_when_sa_heard_in_baseline(self):
        self.env["SHIM_BEAT_SRC"] = "F0"
        rc, out = self.auto()
        self.assertNotEqual(rc, 0, out)
        self.assertIn("address 240 (0xF0) heard in baseline", out)
        self.assertNotIn("listen-only off", " ".join(self.sets()))
        self.assertEqual(self.cansends(), [])
        self.assert_aborted()

    def test_auto_rechecks_liveness_before_send(self):
        # the source stops during the claim countdown: the check right
        # before the send sees it dropped, so nothing is sent
        self.env.update(SHIM_BEAT="25", TX_PRESEND_S="13")
        rc, out = self.auto()
        self.assertEqual(rc, 1, out)
        self.assertIn("source 35 (0x23) dropped", out)
        self.assertEqual(self.cansends(), [])
        self.assert_aborted()

    def test_auto_stop_file_during_presend_check(self):
        # counters reads: 1 status, 2 script baseline, 3 txcheck after
        # normal mode, 4 the check right before the claim: tx-stop
        # appears while that txcheck runs, after the countdown's last
        # stop check
        self.env["SHIM_STOP_AT_IPJ"] = "4"
        rc, out = self.auto()
        self.assertNotEqual(rc, 0, out)
        self.assertIn("stop file found", out)
        self.assertEqual(self.cansends(), [])
        self.assert_aborted()

    def test_auto_pause_failure_aborts(self):
        # awk fails inside pause: fail closed, never skip the wait
        self.env["SHIM_AWK_FAIL"] = "1"
        rc, out = self.auto()
        self.assertNotEqual(rc, 0, out)
        self.assertIn("pause failed", out)
        self.assertNotIn("listen-only off", " ".join(self.sets()))
        self.assertEqual(self.cansends(), [])
        self.assert_aborted()

    def stop_within(self, trigger, **env):
        """Create tx-stop when a line contains trigger; the script must
        exit within about a second. Returns (status, output)."""
        self.env.update(env)
        made = []

        def on_line(line):
            if trigger in line and not made:
                (self.tmp / "tx-stop").write_text("")
                made.append(time.time())
        rc, out = self.auto(on_line=on_line)
        self.assertTrue(made, out)
        self.assertLess(time.time() - made[0], 3.0, out)
        self.assertNotEqual(rc, 0, out)
        self.assertIn("stop file found", out)
        self.assert_aborted()
        return rc, out

    def test_auto_stop_file_during_baseline(self):
        self.stop_within("for the baseline", TX_BASELINE_S="8")
        self.assertNotIn("listen-only off", " ".join(self.sets()))
        self.assertEqual(self.cansends(), [])

    def test_auto_stop_file_during_wait_after_send(self):
        self.stop_within("sent; waiting 8 s", TX_WAIT_CLAIM="8")
        self.assertEqual(self.cansends(), [frames(240)[0][1]])

    def test_auto_sigterm_restores(self):
        self.env["TX_WAIT_NORMAL"] = "8"
        sent = []

        def on_line(line):
            if line.startswith("Waiting 8 s") and not sent:
                sent.append(time.time())
                self.proc.send_signal(signal.SIGTERM)
        rc, out = self.auto(on_line=on_line)
        self.assertEqual(rc, 143, out)
        self.assertLess(time.time() - sent[0], 3.0, out)
        self.assertEqual(self.cansends(), [])
        on = [s for s in self.sets() if "listen-only on" in s]
        self.assertEqual(len(on), 1, "restore must run once")
        self.assert_aborted()

    def test_auto_restore_failure_is_loud(self):
        self.env["SHIM_STUCK"] = "1"
        rc, out = self.auto()
        self.assertEqual(rc, 1, out)
        lines = [x for x in out.splitlines() if x.strip()]
        self.assertIn("PULL THE ADAPTER USB CABLE", lines[-1])
        self.assertNotIn("tx-test end", self.marks())


if __name__ == "__main__":
    unittest.main()
