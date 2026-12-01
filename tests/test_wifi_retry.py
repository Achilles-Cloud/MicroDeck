import os
import stat
import subprocess
import tempfile
import unittest

import helpers

SCRIPT = helpers.script("usr", "local", "sbin", "mdeck-wifi-retry")

FAKE_NMCLI = """#!/bin/sh
echo "$*" >> "$LOG"
case "$*" in
  "radio wifi") echo "$RADIO" ;;
  "-g GENERAL.STATE device show wlan0") echo "$STATE" ;;
  "-g GENERAL.AUTOCONNECT device show wlan0") echo "$AUTO" ;;
  "-g TYPE,AUTOCONNECT connection show") printf '%b' "$CONNS" ;;
  *) exit 0 ;;
esac
"""


class WifiRetryTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.nmcli = os.path.join(self.tmp.name, "nmcli")
        with open(self.nmcli, "w", newline="\n") as f:
            f.write(FAKE_NMCLI)
        os.chmod(self.nmcli, os.stat(self.nmcli).st_mode | stat.S_IEXEC)
        self.log = os.path.join(self.tmp.name, "log")

    def run_script(self, radio="enabled", state="30 (disconnected)", auto="yes",
                   conns="802-11-wireless:yes\\nloopback:no\\n"):
        env = dict(os.environ, MDECK_NMCLI=self.nmcli, LOG=self.log, RADIO=radio, STATE=state, AUTO=auto, CONNS=conns)
        result = subprocess.run(["sh", SCRIPT], env=env, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = open(self.log).read() if os.path.exists(self.log) else ""
        return "device connect wlan0" in calls

    def test_reconnects_an_idle_wlan0_with_a_saved_network(self):
        self.assertTrue(self.run_script())

    def test_leaves_a_connected_or_connecting_wlan0_alone(self):
        self.assertFalse(self.run_script(state="100 (connected)"))
        self.assertFalse(self.run_script(state="50 (connecting (configuring))"))

    def test_respects_an_explicit_disconnect(self):
        self.assertFalse(self.run_script(auto="no"))

    def test_does_nothing_with_wifi_off_or_no_saved_network(self):
        self.assertFalse(self.run_script(radio="disabled"))
        self.assertFalse(self.run_script(conns="802-3-ethernet:yes\\n"))
        self.assertFalse(self.run_script(conns="802-11-wireless:no\\n"))


if __name__ == "__main__":
    unittest.main()
