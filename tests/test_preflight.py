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
        self.conf = os.path.join(self.root, "steam-session.conf")
        with open(self.conf, "w") as f:
            f.write("STEAMOS=1\nGPU_D3D=1\n")
        self.script_file = os.path.join(self.root, "choices")
        self.calls = os.path.join(self.root, "calls")
        # wait screens (-w) take no answer; the others answer the next line of the script
        self.write("mdeck-menu", "#!/bin/sh\n[ \"$1\" = -r ] && { wc -l <" + self.calls + ".menu >>" + self.calls + ".restore; exit 0; }\n"
                   "case \" $* \" in *\" -w \"*) exit 0;; esac\ncase \" $* \" in *\" -k \"*) ;; *) cat >>" + self.calls + ".items;; esac\n"
                   "read c <" + self.script_file + "\nsed -i 1d " + self.script_file + "\nprintf '%s\\n' \"$*\" >>" + self.calls + ".menu\necho \"$c\"\n")
        self.nm_state = os.path.join(self.root, "nm-state")
        with open(self.nm_state, "w") as f:
            f.write("disconnected\n")
        # a NetworkManager with two secured networks (one name holds a colon, and shows up twice) and an open one
        self.write("nmcli", "#!/bin/bash\necho \"nmcli $*\" >>" + self.calls + "\n"
                   "case \"$*\" in\n"
                   "  *'STATE general'*) cat " + self.nm_state + " ;;\n"
                   "  *'STATE,STARTUP general'*) echo \"$(cat " + self.nm_state + "):started\" ;;\n"
                   "  *'active,ssid dev wifi'*) grep -q '^connected' " + self.nm_state + " && echo 'yes:Home:Net' ;;\n"
                   "  *'dev wifi list'*) printf '%s\\n' ':40:WPA2:Home:Net' ' :80:WPA2:Home:Net' ':60::Cafe' ':55:WPA1 WPA2:' ;;\n"
                   "esac\n")
        # the join helper: the password arrives on stdin, never as an argument
        self.write("mdeck-wifi-join", "#!/bin/bash\nIFS= read -r pw\necho \"join $1 [$2] pw=$pw args=$#\" >>" + self.calls + "\n"
                   "[ -z \"$2\" ] || [ \"$pw\" = right ] || { echo 'Error: Secrets were required, but not provided.' >&2; exit 4; }\n"
                   "echo connected >" + self.nm_state + "\n")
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
        self.write("mountpoint", "#!/bin/sh\n[ -e " + os.path.join(self.root, "no-data") + " ] && exit 1\nexit 0\n")
        environ = dict(os.environ, MDECK_STEAM_HOME=self.home, PATH=self.bin + ":" + os.environ["PATH"], MDECK_CONF=self.conf)
        environ.update(env)
        script = open(SCRIPT).read().replace("/usr/local/sbin/mdeck-sleep", "mdeck-sleep").replace("/usr/local/sbin/mdeck-wifi-join", "mdeck-wifi-join")
        copy = os.path.join(self.root, "mdeck-preflight")
        with open(copy, "w") as f:
            f.write(script)
        return subprocess.run(["bash", copy], env=environ, capture_output=True, text=True, timeout=20)

    def conf_text(self):
        return open(self.conf).read()

    def test_choosing_steam_ends_the_menu(self):
        result = self.run_preflight(["steam"])
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.home, ".config", "mdeck", "session")))

    def test_the_console_is_given_back_once_after_the_last_screen(self):
        self.run_preflight(["gpu", "blur", "steam"])
        self.assertEqual(open(self.calls + ".restore").read().split(), ["3"])

    def test_preflight_off_skips_the_menu(self):
        result = self.run_preflight(["desktop"], conf_extra="PREFLIGHT=0\n")
        self.assertEqual(result.returncode, 0)
        self.assertFalse(os.path.exists(self.calls + ".menu"))

    def test_desktop_mode_is_written_for_the_session_script(self):
        self.run_preflight(["desktop"])
        self.assertEqual(open(os.path.join(self.home, ".config", "mdeck", "session")).read().strip(), "desktop")

    def test_toggles_change_the_conf_and_the_menu_stays_until_steam_is_chosen(self):
        self.run_preflight(["gpu", "blur", "gpu", "steam"])
        text = self.conf_text()
        self.assertIn("GPU_D3D=1", text)   # off, then on again
        self.assertIn("UI_BLUR=1", text)   # absent counts as off, so one toggle turns it on

    def test_the_fex_row_shows_the_global_preset_and_cycles_it(self):
        self.write("mdeck-fex-profile", "#!/bin/sh\necho \"fex $*\" >>" + self.calls + "\n"
                   "case \"$1\" in get) echo balanced ;; list) printf 'default\\tFEX default\\nbalanced\\tBalanced\\n' ;; esac\n")
        self.run_preflight(["fex", "steam"])
        self.assertIn("fex next global", open(self.calls).read())
        self.assertIn("FEX for all games: Balanced", open(self.calls + ".items").read())

    def test_session_and_arm64ec_toggles(self):
        self.run_preflight(["session", "arm64ec", "steam"])
        text = self.conf_text()
        self.assertIn("SESSION=xorg", text)   # absent counts as gamescope, so one toggle picks Xorg
        self.assertIn("D3D_ARM64EC=1", text)
        menus = open(self.calls + ".menu").read().splitlines()
        self.assertEqual(len(menus), 3)
        self.run_preflight(["session", "steam"])
        self.assertIn("SESSION=gamescope", self.conf_text())
        self.assertNotIn("SESSION=xorg", self.conf_text())

    def test_sleep_toggle_calls_the_sleep_tool_and_the_countdown_only_runs_once(self):
        sleep_flag = os.path.join(self.root, "nosleep")
        open(sleep_flag, "w").close()   # sleep is off, so the toggle turns it on
        self.run_preflight(["sleep", "steam"], conf_extra="PREFLIGHT_SECONDS=7\n", MDECK_SLEEP_FLAG=sleep_flag)
        self.assertIn("mdeck-sleep on", open(self.calls).read())
        menu_calls = open(self.calls + ".menu").read().splitlines()
        self.assertIn("-s 7", menu_calls[0])
        self.assertIn("-s 0", menu_calls[1])

    def wifi_env(self, steam_installed=False):
        dev = os.path.join(self.root, "wlan0")
        open(dev, "w").close()
        steam = os.path.join(self.root, "steam")
        if steam_installed:
            open(steam, "w").close()
            os.chmod(steam, 0o755)
        return {"MDECK_WIFI_DEV": dev, "MDECK_STEAM_BIN": steam}

    def test_wifi_lists_networks_strongest_first_and_joins_with_the_typed_password(self):
        # Wi-Fi, the first network (Home:Net, 80 %), a wrong password, Back on the error, the network again, the right one, Back, Steam
        result = self.run_preflight(["wifi", "n0", "wrong", "back", "n0", "right", "back", "steam"], **self.wifi_env(steam_installed=True))
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = open(self.calls).read()
        self.assertIn("join Home:Net [WPA2] pw=wrong args=2", calls)
        self.assertIn("join Home:Net [WPA2] pw=right args=2", calls)
        self.assertNotIn("password", calls)
        menus = open(self.calls + ".menu").read().splitlines()
        self.assertIn("-k -p", menus[2])   # the password keyboard, masked
        self.assertEqual(menus[-1].count("-s 0"), 1)

    def test_an_open_network_joins_without_a_password(self):
        # the list: n0 Home:Net (80), n1 Cafe (60, open); the nameless network is left out
        self.run_preflight(["wifi", "n1", "back", "steam"], **self.wifi_env(steam_installed=True))
        calls = open(self.calls).read()
        self.assertIn("join Cafe [] pw= args=2", calls)
        self.assertNotIn(" -k ", open(self.calls + ".menu").read())

    def test_first_start_without_a_network_waits_on_wifi(self):
        self.run_preflight(["steam"], conf_extra="PREFLIGHT_SECONDS=7\n", **self.wifi_env(steam_installed=False))
        first = open(self.calls + ".menu").read().splitlines()[0]
        self.assertIn("-s 0", first)   # no countdown into a setup that cannot download
        self.assertIn("-i 2", first)   # Wi-Fi highlighted

    def test_a_card_without_a_data_partition_is_called_too_small(self):
        open(os.path.join(self.root, "no-data"), "w").close()
        shown = os.path.join(self.root, "shown")
        self.write("mdeck-menu", "#!/bin/sh\ncat >/dev/null\nwhile [ $# -gt 0 ]; do [ \"$1\" = -m ] && cp \"$2\" " + shown + "; shift; done\necho steam\n")
        self.run_preflight([])
        self.assertIn("16 GB", open(shown).read())

    def test_a_normal_start_counts_down_on_steam(self):
        self.run_preflight(["steam"], conf_extra="PREFLIGHT_SECONDS=7\n", **self.wifi_env(steam_installed=True))
        first = open(self.calls + ".menu").read().splitlines()[0]
        self.assertIn("-s 7", first)
        self.assertIn("-i 0", first)


if __name__ == "__main__":
    unittest.main()
