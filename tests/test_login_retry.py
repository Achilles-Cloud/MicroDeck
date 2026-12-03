import os
import tempfile
import unittest

import helpers


class LoginRetryTest(unittest.TestCase):
    def setUp(self):
        self.mod = helpers.load("mdeck_cli", "usr", "local", "bin", "mdeck")
        d = tempfile.mkdtemp()
        self.mod.LOGIN_RETRY_FLAG = os.path.join(d, "retry")
        self.mod.online = lambda: True
        self.mod.game_running = lambda: False
        self.calls = []

    def stub(self, state):
        def fake(expression, want="SharedJSContext", timeout=20):
            self.calls.append(expression)
            if "RestartAsCurrentUser" in expression:
                return None
            if isinstance(state, Exception):
                raise state
            return state
        self.mod.cdp_eval = fake

    def restarted(self):
        return any("RestartAsCurrentUser" in c for c in self.calls)

    def test_restarts_after_two_checks_of_a_failed_sign_in_while_online(self):
        self.stub("1,130,1")
        strikes = self.mod.login_retry(0)
        self.assertFalse(self.restarted())
        self.mod.login_retry(strikes)
        self.assertTrue(self.restarted())
        self.assertTrue(os.path.exists(self.mod.LOGIN_RETRY_FLAG))

    def test_only_once_per_boot(self):
        self.stub("1,130,1")
        self.mod.login_retry(self.mod.login_retry(0))
        self.calls.clear()
        self.mod.login_retry(self.mod.login_retry(0))
        self.assertFalse(self.restarted())

    def test_leaves_a_signed_in_or_signed_out_steam_alone(self):
        for state in ("5,1,1", "1,1,1", "1,0,1", "1,130,0", "", SystemExit("no target")):
            self.stub(state)
            self.mod.login_retry(self.mod.login_retry(0))
            self.assertFalse(self.restarted(), state)

    def test_waits_for_the_network(self):
        self.stub("1,130,1")
        self.mod.online = lambda: False
        self.mod.login_retry(self.mod.login_retry(0))
        self.assertFalse(self.restarted())

    def test_never_while_a_game_runs(self):
        self.stub("1,130,1")
        self.mod.game_running = lambda: True
        self.mod.login_retry(self.mod.login_retry(0))
        self.assertFalse(self.restarted())


if __name__ == "__main__":
    unittest.main()
