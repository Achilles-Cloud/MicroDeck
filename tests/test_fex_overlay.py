import os
import stat
import subprocess
import tempfile
import unittest

import helpers

SCRIPT = helpers.script("usr", "local", "bin", "mdeck-fex-overlay")

# What dbus-monitor prints for one InputPlumber event
EVENT = 'signal time=1 sender=:1.5 -> destination=(null) serial=1 path=/x; interface=org.shadowblip.Input.DBusDevice; member=InputEvent\n' \
        '   string "{name}"\n   double {value}\n'
RESTART = 'signal time=1 sender=org.freedesktop.DBus -> destination=:1.9 serial=2 path=/org/freedesktop/DBus; ' \
          'interface=org.freedesktop.DBus; member=NameOwnerChanged\n   string "org.shadowblip.InputPlumber"\n   string ""\n   string ":1.7"\n'


class FexOverlayTest(unittest.TestCase):
    """mdeck-fex-overlay with a scripted dbus-monitor, a recording busctl, a Steam answering one page and a menu reading the key pipe."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name
        self.bin = os.path.join(self.root, "bin")
        os.makedirs(self.bin)
        self.calls = os.path.join(self.root, "calls")
        self.write("busctl", "#!/bin/sh\necho \"busctl $*\" >>" + self.calls + "\n"
                   "[ \"$1\" = tree ] && echo /org/shadowblip/InputPlumber/CompositeDevice0\nexit 0\n")
        self.write("mdeck-fex-profile", "#!/bin/sh\necho \"profile $*\" >>" + self.calls + "\n"
                   "[ \"$1\" = list ] && printf 'default\\tFEX default\\nstability\\tStability\\nperformance\\tPerformance\\n'\nexit 0\n")
        # the menu: starts at -i, follows the words on the key pipe, answers the highlighted id on "a" and "back" on "b"
        self.write("mdeck-menu", "#!/bin/bash\nitems=$(cat); sel=0\nwhile [ $# -gt 0 ]; do [ \"$1\" = -i ] && sel=$2; shift; done\n"
                   "echo \"menu items=$(printf '%s' \"$items\" | cut -f1 | tr '\\n' ,) first=$sel\" >>" + self.calls + "\n"
                   "while read -r w <\"$MDECK_MENU_KEYPIPE\"; do case $w in down) sel=$((sel + 1)) ;; up) sel=$((sel - 1)) ;;\n"
                   "  a) printf '%s\\n' \"$items\" | sed -n \"$((sel + 1))p\" | cut -f1; break ;; b) echo back; break ;; esac; done\n"
                   "touch " + os.path.join(self.root, "menu-done") + "\n")

    def write(self, name, text):
        path = os.path.join(self.bin, name)
        with open(path, "w") as f:
            f.write(text)
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)

    def run_overlay(self, stream, page="219150|Hotline Miami", menu=True):
        """Runs the listener over a dbus-monitor that prints the stream in steps, half a second apart, then (the listener ends with its
        stream) stays until the menu has answered and the listener has armed again."""
        steps = "".join("cat <<'EOF'\n%sEOF\nsleep 0.5\n" % s for s in stream)
        done = os.path.join(self.root, "menu-done")
        wait = "for i in $(seq 1 150); do [ -e %s ] && break; sleep 0.2; done\n" % done if menu else ""
        self.write("dbus-monitor", "#!/bin/bash\n" + steps + wait + "sleep 3\n")
        self.write("mdeck", "#!/bin/sh\necho '\"%s\"'\n" % page)
        env = dict(os.environ, PATH=self.bin + ":" + os.environ["PATH"], XDG_RUNTIME_DIR=self.root, HOME=self.root,
                   MDECK_FEX_STORE=os.path.join(self.root, "fex"))
        # output to a file, as in the session: a pipe read until its end would also wait for the menu running in the background
        with open(os.path.join(self.root, "log"), "w") as log:
            subprocess.run(["setsid", "-w", "bash", SCRIPT], env=env, stdout=log, stderr=log, timeout=60)
        return open(self.calls).read()

    def press(self, *names):
        return "".join(EVENT.format(name=n, value=v) for n in names for v in (1, 0))

    def test_the_combo_opens_the_menu_and_a_choice_is_saved_for_that_game(self):
        calls = self.run_overlay([self.press("ui_quick2"), self.press("ui_down", "ui_down"), self.press("ui_accept")])
        self.assertIn("menu items=global,default,stability,performance, first=0", calls)
        self.assertIn("profile set 219150 stability", calls)
        lines = calls.splitlines()
        modes = [line.split()[-1] for line in lines if "InterceptMode" in line]
        self.assertEqual(modes[0], "1")    # armed for the combo at the start
        self.assertIn("1", modes[1:-1])    # armed again after the menu closed
        self.assertEqual(modes[-1], "0")   # leaving hands the pad back

    def test_back_saves_nothing(self):
        calls = self.run_overlay([self.press("ui_quick2"), self.press("ui_back")])
        self.assertNotIn("profile set", calls)

    def test_the_menu_starts_on_the_game_preset(self):
        os.makedirs(os.path.join(self.root, "fex"))
        with open(os.path.join(self.root, "fex", "219150.preset"), "w") as f:
            f.write("performance\n")
        calls = self.run_overlay([self.press("ui_quick2"), self.press("ui_back")])
        self.assertIn("first=3", calls)

    def test_without_a_game_on_screen_there_is_a_hint_and_nothing_is_saved(self):
        calls = self.run_overlay([self.press("ui_quick2"), self.press("ui_accept")], page="")
        self.assertIn("menu items=back,", calls)
        self.assertNotIn("profile set", calls)

    def test_stopping_it_with_the_menu_open_closes_the_menu_and_hands_the_pad_back(self):
        import signal
        import time
        self.write("dbus-monitor", "#!/bin/bash\ncat <<'EOF'\n" + self.press("ui_quick2") + "EOF\nsleep 60\n")
        self.write("mdeck", "#!/bin/sh\necho '\"219150|Hotline Miami\"'\n")
        self.write("mdeck-menu", "#!/bin/bash\ncat >/dev/null\necho \"menu open $$\" >>" + self.calls + "\nsleep 60\necho menu-survived >>" + self.calls + "\n")
        env = dict(os.environ, PATH=self.bin + ":" + os.environ["PATH"], XDG_RUNTIME_DIR=self.root, HOME=self.root)
        with open(os.path.join(self.root, "log"), "w") as log:
            proc = subprocess.Popen(["setsid", "-w", "bash", SCRIPT], env=env, stdout=log, stderr=log)
            for _ in range(150):
                if os.path.exists(self.calls) and "menu open" in open(self.calls).read():
                    break
                time.sleep(0.2)
            log.flush()
            self.assertTrue(os.path.exists(self.calls), open(os.path.join(self.root, "log")).read() + " rc=%r" % proc.poll())
            self.assertIn("menu open", open(self.calls).read())
            # the listener itself (the session leader setsid started), not setsid or the listener's own subshells
            listener = int(subprocess.run(["pgrep", "-f", "-o", "^bash " + SCRIPT], capture_output=True, text=True).stdout.split()[0])
            self.assertEqual(os.getsid(listener), listener)
            os.kill(listener, signal.SIGTERM)
            proc.wait(timeout=20)
        calls = open(self.calls).read()
        menu = calls.split("menu open ")[1].split()[0]
        self.assertFalse(self.alive(menu), "the menu was left running")
        self.assertEqual([line.split()[-1] for line in calls.splitlines() if "InterceptMode" in line][-1], "0")

    @staticmethod
    def alive(pid, wait=5.0):
        """Whether the process still runs after up to wait seconds; a zombie (killed, not yet reaped) counts as gone."""
        import select
        for _ in range(int(wait / 0.1)):
            try:
                with open("/proc/%s/stat" % pid) as f:
                    if f.read().rsplit(")", 1)[1].split()[0] == "Z":
                        return False
            except OSError:
                return False
            select.select([], [], [], 0.1)  # not time.sleep, which other tests have replaced before
        return True

    def test_a_restarted_inputplumber_is_armed_again(self):
        calls = self.run_overlay([RESTART], menu=False)
        self.assertGreaterEqual(calls.count("SetInterceptActivation"), 2)


if __name__ == "__main__":
    unittest.main()
