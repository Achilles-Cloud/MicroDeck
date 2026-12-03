import json
import shutil
import subprocess
import unittest

import helpers

# The script runs in Steam's shared context; here it runs in Node against a fake Steam whose pause shows up late, as it does under load.
HARNESS = r"""
let now = 1000;
Date.now = () => now;
const calls = [], store = {};
let paused = false, reported = false, rate = 3000000, appid = 7, inputCb = null, pages = "/routes/library/home";
const entry = {get paused() { return reported; }, get update_appid() { return appid; }, get update_network_bytes_per_second() { return rate; }};
global.window = global;
global.location = {get pathname() { return pages; }};
global.localStorage = {getItem: k => store[k] || null, setItem: (k, v) => { store[k] = v; }, removeItem: k => { delete store[k]; }};
global.downloadsStore = {m_DownloadOverview: {get: k => (k === "0" ? entry : null)}};
global.SteamClient = {
  Downloads: {EnableAllDownloads: (on, id) => { calls.push((on ? "resume" : "pause") + ":" + id); paused = !on; rate = on ? 3000000 : 0; }},
  Input: {RegisterForControllerInputMessages: cb => { inputCb = cb; }},
};
global.setTimeout = f => f();
const steps = [];
function press() { inputCb(15, 21, true); }
function tick() { return window.__mdeckDlPauseTick(); }
function report() { reported = paused; }
const scenario = process.argv[process.argv.length - 1];
eval(require("fs").readFileSync(0, "utf8"));
if (scenario === "late-report") {
  press();                                  // pauses
  now += 15000; steps.push(tick());         // Steam has not reported the pause yet: still ours
  report(); now += 5000; steps.push(tick());
  now += 31000; steps.push(tick());         // 30 s without input: resumes
} else if (scenario === "user-resumes") {
  press(); report(); now += 5000; steps.push(tick());
  paused = false; report(); now += 5000; steps.push(tick());   // the user resumed it
  rate = 3000000; press(); now += 40000; steps.push(tick());    // not paused again for this download
} else if (scenario === "downloads-page") {
  pages = "/routes/downloads"; press();
} else if (scenario === "left-by-restart") {
  // localStorage holds the flag from before the restart: the script resumes at start
}
console.log(JSON.stringify({calls, steps, flag: store.mdeckDownloadsPaused || null}));
"""


class DownloadPauseJsTest(unittest.TestCase):
    def setUp(self):
        if not shutil.which("node"):
            self.skipTest("node is not installed")
        self.js = helpers.load("mdeck_cli", "usr", "local", "bin", "mdeck").DOWNLOAD_PAUSE_JS

    def run_scenario(self, name, pre=""):
        out = subprocess.run(["node", "-e", HARNESS, name], input=pre + self.js, capture_output=True, text=True, check=True)
        return json.loads(out.stdout)

    def test_a_late_report_is_not_taken_for_the_user_resuming(self):
        r = self.run_scenario("late-report")
        self.assertEqual(r["calls"], ["pause:0", "resume:0"])
        self.assertEqual(r["steps"], ["paused", "paused", "resumed"])
        self.assertIsNone(r["flag"])

    def test_a_download_the_user_resumed_is_left_alone(self):
        r = self.run_scenario("user-resumes")
        self.assertEqual(r["calls"], ["pause:0"])
        self.assertEqual(r["steps"], ["paused", "left to the user", ""])

    def test_never_on_the_downloads_page(self):
        self.assertEqual(self.run_scenario("downloads-page")["calls"], [])

    def test_a_pause_left_by_a_restart_is_undone(self):
        r = self.run_scenario("left-by-restart", pre='localStorage.setItem("mdeckDownloadsPaused", "1");\n')
        self.assertEqual(r["calls"], ["resume:0"])
        self.assertIsNone(r["flag"])


if __name__ == "__main__":
    unittest.main()
