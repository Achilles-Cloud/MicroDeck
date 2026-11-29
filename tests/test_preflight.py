import os
import stat
import subprocess
import tempfile
import unittest

import helpers

SCRIPT = helpers.script("usr", "local", "bin", "mdeck-preflight")


class PreflightTest(unittest.TestCase):
    """mdeck-preflight with a scripted mdeck-menu, a sudo that runs the command as is, and a recording systemctl."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name
        self.bin = os.path.join(self.root, "bin")
        os.makedirs(self.bin)
        self.home = os.path.join(self.root, "home")
        os.makedirs(self.home)
        self.flag = os.path.join(self.root, "done")
        self.conf = os.path.join(self.root, "steam-session.conf")
        with open(self.conf, "w") as f:
            f.write("STEAMOS=1\nGPU_D3D=1\n")
        self.script_file = os.path.join(self.root, "choices")
        self.calls = os.path.join(self.root, "calls")
        self.write("mdeck-menu", "#!/bin/sh\ncat >/dev/null\nread c <" + self.script_file + "\nsed -i 1d " + self.script_file + "\nprintf '%s\\n' \"$*\" >>" + self.calls + ".menu\necho \"$c\"\n")
        self.write("sudo", "#!/bin/sh\n[ \"$1\" = -n ] && shift\nexec \"$@\"\n")
        self.write("systemctl", "#!/bin/sh\necho \"systemctl $*\" >>" + self.calls + "\n[ \"$1\" = is-active ] && exit 1\nexit 0\n")
        self.write("mdeck-sleep", "#!/bin/sh\necho \"mdeck-sleep $*\" >>" + self.calls + "\n")

    def write(self, name, text):
        path = os.path.join(self.bin, name)
        with open(path, "w") as f:
            f.write(text)
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)

    def run_preflight(self, choices, conf_extra="", **env):
        with open(self.script_file, "w") as f:
            f.write("\n".join(choices) + "\n")
        with open(self.conf, "a") as f:
            f.write(conf_extra)
        environ = dict(os.environ, HOME=self.home, PATH=self.bin + ":" + os.environ["PATH"], MDECK_PREFLIGHT_FLAG=self.flag, MDECK_CONF=self.conf)
        environ.update(env)
        # the script sources /etc/steam-session.conf for PREFLIGHT*: point it at the test conf through a sed on a copy
        script = open(SCRIPT).read().replace(". /etc/steam-session.conf", ". " + self.conf).replace("/usr/local/sbin/mdeck-sleep", "mdeck-sleep")
        copy = os.path.join(self.root, "mdeck-preflight")
        with open(copy, "w") as f:
            f.write(script)
        return subprocess.run(["bash", copy], env=environ, capture_output=True, text=True, timeout=20)

    def conf_text(self):
        return open(self.conf).read()

    def test_choosing_steam_ends_the_menu_and_marks_the_boot_as_done(self):
        result = self.run_preflight(["steam"])
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(os.path.exists(self.flag))
        self.assertFalse(os.path.exists(os.path.join(self.home, ".config", "mdeck", "session")))

    def test_a_restart_of_the_session_skips_the_menu(self):
        open(self.flag, "w").close()
        result = self.run_preflight(["desktop"])
        self.assertEqual(result.returncode, 0)
        self.assertFalse(os.path.exists(os.path.join(self.home, ".config", "mdeck", "session")))

    def test_preflight_off_skips_the_menu(self):
        result = self.run_preflight(["desktop"], conf_extra="PREFLIGHT=0\n")
        self.assertEqual(result.returncode, 0)
        self.assertFalse(os.path.exists(self.flag))

    def test_desktop_mode_is_written_for_the_session_script(self):
        self.run_preflight(["desktop"])
        self.assertEqual(open(os.path.join(self.home, ".config", "mdeck", "session")).read().strip(), "desktop")

    def test_toggles_change_the_conf_and_the_menu_stays_until_steam_is_chosen(self):
        self.run_preflight(["gpu", "blur", "gpu", "steam"])
        text = self.conf_text()
        self.assertIn("GPU_D3D=1", text)   # off, then on again
        self.assertIn("UI_BLUR=1", text)   # absent counts as off, so one toggle turns it on

    def test_sleep_toggle_calls_the_sleep_tool_and_the_countdown_only_runs_once(self):
        sleep_flag = os.path.join(self.root, "nosleep")
        open(sleep_flag, "w").close()   # sleep is off, so the toggle turns it on
        self.run_preflight(["sleep", "steam"], conf_extra="PREFLIGHT_SECONDS=7\n", MDECK_SLEEP_FLAG=sleep_flag)
        self.assertIn("mdeck-sleep on", open(self.calls).read())
        menu_calls = open(self.calls + ".menu").read().splitlines()
        self.assertIn("-s 7", menu_calls[0])
        self.assertIn("-s 0", menu_calls[1])


if __name__ == "__main__":
    unittest.main()
