import ast
import os
import tempfile
import unittest

import helpers

MAIN = '''
if __name__ == "__main__":
    if "STEAM_COMPAT_DATA_PATH" not in os.environ:
        sys.exit(1)

    g_proton = Proton(os.path.dirname(sys.argv[0]))

    g_proton.cleanup_legacy_dist()
'''


class PatchProtonTest(unittest.TestCase):
    def setUp(self):
        self.mod = helpers.load("patch_proton", "usr", "local", "bin", "mdeck-patch-proton")

    def test_the_patch_is_inserted_before_the_proton_object_and_parses(self):
        out = self.mod.patch("import os, sys\n" + MAIN)
        self.assertIsNotNone(out)
        ast.parse(out)
        self.assertLess(out.index("iscriptevaluator.exe"), out.index("g_proton = Proton("))

    def test_a_patched_script_or_an_unknown_one_is_left_alone(self):
        once = self.mod.patch(MAIN)
        self.assertIsNone(self.mod.patch(once))
        self.assertIsNone(self.mod.patch("print('another proton')\n"))

    def run_patched(self, argv, data_dir):
        """Runs the patched main of a stub proton script; returns its exit code (the stub ends with exit code 7 when the evaluator was not skipped)."""
        stub = "import os, sys\nclass Proton:\n    def __init__(self, *args):\n        sys.exit(7)\n" + MAIN
        code = self.mod.patch(stub)
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "proton")
            with open(path, "w") as f:
                f.write(code)
            import subprocess
            env = dict(os.environ, STEAM_COMPAT_DATA_PATH=data_dir)
            return subprocess.run(["python3", path] + argv, env=env).returncode

    def test_the_evaluator_runs_until_the_prefix_exists_and_once_after_that(self):
        with tempfile.TemporaryDirectory() as data:
            args = ["run", "/steam/legacycompat/iscriptevaluator.exe", "script.vdf"]
            self.assertEqual(self.run_patched(args, data), 7)          # no prefix yet: the real run
            os.makedirs(os.path.join(data, "pfx"))
            open(os.path.join(data, "pfx", "system.reg"), "w").close()
            self.assertEqual(self.run_patched(args, data), 7)          # first run in an existing prefix does the work and leaves the mark
            self.assertTrue(os.path.exists(os.path.join(data, "mdeck-iscript-done")))
            self.assertEqual(self.run_patched(args, data), 0)          # from then on it is skipped
            self.assertEqual(self.run_patched(["waitforexitandrun", "/g/game.exe"], data), 7)  # the game itself is never skipped

    def test_a_script_with_only_the_evaluator_patch_gets_the_fex_preset_patch(self):
        older = MAIN.replace("    g_proton = Proton(", self.mod.PATCH + "    g_proton = Proton(")
        out = self.mod.patch(older)
        self.assertIn(self.mod.FEX_MARK, out)
        self.assertEqual(out.count(self.mod.MARK), 1)

    def fex_config_seen(self, home, app):
        """FEX_TSOENABLED as the patched script leaves it for the game."""
        stub = "import os, sys\nclass Proton:\n    def __init__(self, *args):\n        print(os.environ.get('FEX_TSOENABLED', ''))\n        sys.exit(0)\n" + MAIN
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "proton")
            with open(path, "w") as f:
                f.write(self.mod.patch(stub))
            import subprocess
            env = {k: v for k, v in os.environ.items() if not k.startswith("FEX_")}
            env.update(STEAM_COMPAT_DATA_PATH=tmp, HOME=home, SteamAppId=app)
            return subprocess.run(["python3", path, "waitforexitandrun", "/g/game.exe"], env=env, capture_output=True, text=True).stdout.strip()

    def test_the_game_preset_wins_over_the_global_one(self):
        with tempfile.TemporaryDirectory() as home:
            fex = os.path.join(home, ".config", "mdeck", "fex")
            self.assertEqual(self.fex_config_seen(home, "100"), "")
            os.makedirs(fex)
            for key, tso in (("global", "1"), ("100", "0")):
                with open(os.path.join(fex, key + ".json"), "w") as f:
                    f.write('{"Config": {"TSOEnabled": "%s"}}' % tso)
            open(os.path.join(fex, "global.preset"), "w").close()
            self.assertEqual(self.fex_config_seen(home, "100"), "1")
            open(os.path.join(fex, "100.preset"), "w").close()
            self.assertEqual(self.fex_config_seen(home, "100"), "0")
            self.assertEqual(self.fex_config_seen(home, "200"), "1")


if __name__ == "__main__":
    unittest.main()
