import os
import subprocess
import sys
import tempfile
import unittest

import helpers

SCRIPT = helpers.script("usr", "local", "bin", "mdeck-steam-idle")


def config(system):
    """A config.vdf whose Steam block holds an optional System block, with another "System" key elsewhere that must stay untouched."""
    return ('"InstallConfigStore"\n{\n\t"Software"\n\t{\n\t\t"Valve"\n\t\t{\n\t\t\t"Steam"\n\t\t\t{\n'
            '\t\t\t\t"Accounts"\n\t\t\t\t{\n\t\t\t\t\t"System"\n\t\t\t\t\t{\n\t\t\t\t\t\t"IdleSuspendACSeconds"\t\t"60"\n\t\t\t\t\t}\n\t\t\t\t}\n'
            + system +
            '\t\t\t\t"AutoUpdateWindowEnabled"\t\t"0"\n'
            '\t\t\t}\n\t\t}\n\t}\n}\n')


class SteamIdleTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.flag = os.path.join(self.tmp.name, "nosleep")
        self.cfg = os.path.join(self.tmp.name, "config.vdf")

    def run_with(self, text, sleep_off=True):
        if sleep_off:
            open(self.flag, "w").close()
        with open(self.cfg, "w", newline="") as f:
            f.write(text)
        env = dict(os.environ, MDECK_SLEEP_FLAG=self.flag, MDECK_STEAM_CONFIG=self.cfg)
        r = subprocess.run([sys.executable, SCRIPT], env=env, capture_output=True, text=True, timeout=20)
        self.assertEqual(r.returncode, 0, r.stderr)
        with open(self.cfg, newline="") as f:
            return f.read()

    def steam_system(self, text):
        mod = helpers.load("steam_idle", "usr", "local", "bin", "mdeck-steam-idle")
        steam = mod.steam_block(text)
        system = mod.child(text, "System", steam[1] + 1, steam[2])
        return text[system[1]:system[2] + 1]

    def test_existing_timers_are_set_to_disabled(self):
        out = self.run_with(config('\t\t\t\t"System"\n\t\t\t\t{\n\t\t\t\t\t"IdleScreensaverACSeconds"\t\t"0"\n'
                                   '\t\t\t\t\t"IdleSuspendBatterySeconds"\t\t"900"\n\t\t\t\t\t"IdleSuspendACSeconds"\t\t"3600"\n\t\t\t\t}\n'))
        system = self.steam_system(out)
        self.assertIn('"IdleSuspendBatterySeconds"\t\t"0"', system)
        self.assertIn('"IdleSuspendACSeconds"\t\t"0"', system)
        self.assertIn('"IdleScreensaverACSeconds"\t\t"0"', system)
        self.assertIn('"IdleSuspendACSeconds"\t\t"60"', out)   # the other System block is left alone

    def test_missing_timers_are_added_to_the_system_block(self):
        out = self.run_with(config('\t\t\t\t"System"\n\t\t\t\t{\n\t\t\t\t\t"IdleScreensaverACSeconds"\t\t"0"\n\t\t\t\t}\n'))
        system = self.steam_system(out)
        self.assertIn('\t\t\t\t\t"IdleSuspendBatterySeconds"\t\t"0"\n', system)
        self.assertIn('\t\t\t\t\t"IdleSuspendACSeconds"\t\t"0"\n', system)
        self.assertTrue(out.rstrip().endswith("}"))

    def test_a_missing_system_block_is_created(self):
        out = self.run_with(config(""))
        system = self.steam_system(out)
        self.assertIn('"IdleSuspendBatterySeconds"\t\t"0"', system)
        self.assertIn('\t\t\t\t"System"\n\t\t\t\t{\n', out)

    def test_crlf_files_keep_their_line_endings(self):
        out = self.run_with(config("").replace("\n", "\r\n"))
        self.assertNotIn("\n", out.replace("\r\n", ""))
        self.assertIn('"IdleSuspendACSeconds"\t\t"0"', out)

    def test_with_sleep_on_the_timers_stay_as_set(self):
        text = config('\t\t\t\t"System"\n\t\t\t\t{\n\t\t\t\t\t"IdleSuspendBatterySeconds"\t\t"900"\n\t\t\t\t}\n')
        self.assertEqual(self.run_with(text, sleep_off=False), text)

    def test_running_twice_changes_nothing_more(self):
        once = self.run_with(config(""))
        self.assertEqual(self.run_with(once), once)


if __name__ == "__main__":
    unittest.main()
