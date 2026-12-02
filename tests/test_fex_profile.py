import json
import os
import subprocess
import tempfile
import unittest

import helpers

SCRIPT = helpers.script("usr", "local", "bin", "mdeck-fex-profile")
PRESETS = helpers.script("usr", "local", "share", "mdeck", "fex-presets.json")


class FexProfileTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = os.path.join(self.tmp.name, ".config", "mdeck", "fex")

    def run_tool(self, *args):
        env = dict(os.environ, MDECK_STEAM_HOME=self.tmp.name, MDECK_FEX_PRESETS=PRESETS)
        r = subprocess.run(["python3", SCRIPT, *args], env=env, capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout.strip()

    def test_nothing_set_means_fex_defaults(self):
        self.assertEqual(self.run_tool("get", "100"), "default")
        self.assertEqual(self.run_tool("path", "100"), "")

    def test_a_game_preset_wins_and_global_drops_it_again(self):
        self.run_tool("set", "global", "balanced")
        self.run_tool("set", "100", "performance")
        self.assertEqual(self.run_tool("get", "100"), "performance")
        self.assertEqual(self.run_tool("get", "200"), "balanced")
        with open(self.run_tool("path", "100")) as f:
            config = json.load(f)["Config"]
        self.assertEqual(config["TSOEnabled"], "0")
        self.run_tool("set", "100", "global")
        self.assertEqual(self.run_tool("path", "100"), os.path.join(self.dir, "global.json"))

    def test_the_global_preset_cycles_through_every_preset_and_back_to_defaults(self):
        ids = [line.split("\t")[0] for line in self.run_tool("list").splitlines()]
        seen = [self.run_tool("next", "global") for _ in ids]
        self.assertEqual(seen, ids[1:] + ids[:1])
        self.assertEqual(self.run_tool("path", "100"), "")


if __name__ == "__main__":
    unittest.main()
