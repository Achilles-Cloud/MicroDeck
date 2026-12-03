import unittest

import helpers


class UiFixesSourceTest(unittest.TestCase):
    def setUp(self):
        self.mod = helpers.load("mdeck_cli", "usr", "local", "bin", "mdeck")
        self.values = {}
        self.mod.conf = lambda key, default="": self.values.get(key, default)

    def test_downloads_pause_on_input_by_default(self):
        self.assertIn("EnableAllDownloads", "".join(self.mod.ui_fixes_sources()))

    def test_the_setting_turns_it_off(self):
        self.values["DOWNLOAD_PAUSE_ON_INPUT"] = "0"
        src = "".join(self.mod.ui_fixes_sources())
        self.assertNotIn("EnableAllDownloads", src)
        self.assertIn("disableremoteplayback", src)   # the other fixes stay

    def test_resumes_only_what_it_paused(self):
        js = self.mod.DOWNLOAD_PAUSE_JS
        self.assertIn("o.paused", js)                 # a download already paused is left alone
        self.assertIn("left = true", js)              # a download the user resumed is left alone
        self.assertIn("localStorage", js)             # a pause left by a restart is undone

    def test_the_daemon_drives_the_resume(self):
        calls = []
        self.mod.cdp_eval = lambda expr, want="SharedJSContext", timeout=20: calls.append((want, expr)) or "resumed"
        self.assertEqual(self.mod.download_pause_tick(), "resumed")
        self.assertEqual(calls, [("SharedJSContext", self.mod.DOWNLOAD_PAUSE_TICK_JS)])
        self.assertIn("__mdeckDlPauseTick", self.mod.DOWNLOAD_PAUSE_JS)
        self.assertNotIn("setInterval", self.mod.DOWNLOAD_PAUSE_JS)   # the page's timers run minutes late

    def test_a_ui_that_does_not_answer_is_skipped(self):
        def fail(*a, **k):
            raise OSError("refused")
        self.mod.cdp_eval = fail
        self.assertIsNone(self.mod.download_pause_tick())


if __name__ == "__main__":
    unittest.main()
