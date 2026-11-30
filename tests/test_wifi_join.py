import glob
import os
import stat
import subprocess
import tempfile
import unittest

import helpers

SCRIPT = helpers.script("usr", "local", "sbin", "mdeck-wifi-join")

# A NetworkManager that joins when the keyfile's psk is "right" (or the network is open), and knows one older profile, old-1, for "Home Net".
NMCLI = r"""#!/bin/bash
echo "nmcli $*" >>"$CALLS"
case "$*" in
  "connection load "*) cp "$3" "$MDECK_NM_DIR/../loaded"; exit 0 ;;
  "-w 50 connection up uuid "*)
    f=$(grep -l "uuid=$6" "$MDECK_NM_DIR"/*.nmconnection)
    grep -q '^psk=' "$f" && ! grep -qx 'psk=right' "$f" && { echo 'Error: Connection activation failed: Secrets were required, but not provided.' >&2; exit 4; }
    exit 0 ;;
  "-t -f UUID,TYPE connection show") echo "old-1:802-11-wireless"; echo "eth-1:802-3-ethernet"
    for f in "$MDECK_NM_DIR"/*.nmconnection; do [ -e "$f" ] && echo "$(sed -n 's/^uuid=//p' "$f"):802-11-wireless"; done ;;
  "-e no -g 802-11-wireless.ssid connection show uuid old-1") echo "Home Net" ;;
  "-e no -g 802-11-wireless.ssid connection show uuid "*) sed -n 's/^ssid=//p' "$MDECK_NM_DIR"/*.nmconnection | head -1 ;;
  "connection delete uuid "*) rm -f $(grep -l "uuid=$4" "$MDECK_NM_DIR"/*.nmconnection 2>/dev/null) ;;
esac
"""


class WifiJoinTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.bin = os.path.join(self.tmp.name, "bin")
        self.nm = os.path.join(self.tmp.name, "nm")
        os.makedirs(self.bin)
        os.makedirs(self.nm)
        self.calls = os.path.join(self.tmp.name, "calls")
        path = os.path.join(self.bin, "nmcli")
        with open(path, "w") as f:
            f.write(NMCLI)
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)

    def join(self, ssid, security, password=""):
        env = dict(os.environ, PATH=self.bin + ":" + os.environ["PATH"], MDECK_NM_DIR=self.nm, CALLS=self.calls)
        return subprocess.run(["bash", SCRIPT, ssid, security], input=password + "\n", env=env, capture_output=True, text=True, timeout=20)

    def keyfiles(self):
        return glob.glob(os.path.join(self.nm, "*.nmconnection"))

    def test_the_password_goes_into_a_private_keyfile_and_never_onto_a_command_line(self):
        result = self.join("Home Net", "WPA2", "right")
        self.assertEqual(result.returncode, 0, result.stderr)
        [f] = self.keyfiles()
        text = open(f).read()
        self.assertIn("ssid=Home Net\n", text)
        self.assertIn("key-mgmt=wpa-psk\npsk=right\n", text)
        self.assertEqual(os.stat(f).st_mode & 0o777, 0o600)
        self.assertNotIn("right", open(self.calls).read())

    def test_an_older_profile_for_the_network_is_removed_after_joining(self):
        self.join("Home Net", "WPA2", "right")
        self.assertIn("connection delete uuid old-1", open(self.calls).read())
        self.assertNotIn("delete uuid eth-1", open(self.calls).read())

    def test_a_wrong_password_leaves_no_profile_and_keeps_the_old_one(self):
        result = self.join("Home Net", "WPA2", "wrong")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Secrets were required", result.stderr)
        self.assertEqual(self.keyfiles(), [])
        self.assertNotIn("old-1", open(self.calls).read())

    def test_an_open_network_has_no_security_section(self):
        self.assertEqual(self.join("Cafe", "").returncode, 0)
        self.assertNotIn("wifi-security", open(self.keyfiles()[0]).read())

    def test_wpa3_only_uses_sae_and_special_characters_are_escaped(self):
        self.join(" Lab", "WPA3", "right")
        text = open(self.keyfiles()[0]).read()
        self.assertIn("ssid=\\sLab\n", text)
        self.assertIn("key-mgmt=sae\n", text)
        self.join("Mixed", "WPA2 WPA3", "right")
        self.assertTrue(any("key-mgmt=wpa-psk" in open(f).read() for f in self.keyfiles()))

    def test_backslashes_in_the_password_are_kept(self):
        self.join("Home Net", "WPA2", "a\\b c")
        loaded = open(os.path.join(self.tmp.name, "loaded")).read()
        self.assertIn("psk=a\\\\b c\n", loaded)


if __name__ == "__main__":
    unittest.main()
