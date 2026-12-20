"""Offline regression tests. No account or API key required."""
import io
import json
import os
import tempfile
import threading
import unittest
import urllib.error
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import Mock, patch

import burn
import mock_server


def options(*args):
    cfg = burn.parse_args(["--rounds", "4", "--fake-latency", "0", "--sleep", "0",
                           "--jsonl", "", "--report", "", "--max-tokens", "256", *args])
    cfg.quiet = True
    return cfg


class SessionTests(unittest.TestCase):
    def test_modes(self):
        for mode in ("fresh", "echo", "stuff", "fork", "pyramid"):
            with self.subTest(mode=mode):
                led = burn.run(options("--mode", mode, "--max-prompt", "300"))
                self.assertEqual(led.calls, 4)
                self.assertEqual(led.completion, 1024)
                self.assertTrue(all(r["prompt_tokens"] <= 300 for r in led.rows))

    def test_shrink_and_budget(self):
        cfg = options("--budget", "320", "--seed", "漢💡" * 500, "--max-prompt", "120")
        led = burn.run(cfg)
        self.assertEqual(led.total, 320)
        self.assertTrue(led.rows[0]["clipped"])
        self.assertEqual(led.calls, 1)

    def test_refuses_too_small_prompt(self):
        self.assertEqual(burn.run(options("--budget", "2")).calls, 0)

    def test_retry_same_round(self):
        error = urllib.error.HTTPError("http://localhost", 429, "", {}, None)
        call = Mock(side_effect=[error, ("ok", 2, 8)])
        with patch.dict(burn.WIRES, fake=call):
            led = burn.run(options("--rounds", "1", "--max-backoff", "0"))
        self.assertEqual((led.calls, led.total, led.errors, led.failed), (1, 10, 1, False))
        self.assertEqual(call.call_count, 2)

    def test_cancel_during_retry(self):
        error = urllib.error.HTTPError("http://localhost", 503, "", {}, None)
        call = Mock(side_effect=error)
        with patch.dict(burn.WIRES, fake=call):
            led = burn.run(options(), should_stop=lambda: call.called)
        self.assertEqual((led.calls, led.errors), (0, 1))

    def test_no_retry_auth_failure(self):
        error = urllib.error.HTTPError("http://localhost", 401, "", {}, None)
        with patch.dict(burn.WIRES, fake=Mock(side_effect=error)):
            led = burn.run(options())
        self.assertTrue(led.failed)
        self.assertEqual(led.errors, 1)

    def test_retry_limit(self):
        error = urllib.error.HTTPError("http://localhost", 500, "", {}, None)
        with patch.dict(burn.WIRES, fake=Mock(side_effect=error)):
            led = burn.run(options("--max-backoff", "0"))
        self.assertTrue(led.failed)
        self.assertEqual(led.errors, 4)

    def test_custom_base_never_inherits_provider_key(self):
        with patch.dict(os.environ, OPENAI_API_KEY="example", TOKEN_BURNER_API_KEY=""):
            self.assertEqual(options("--provider", "openai", "--base", "http://127.0.0.1/v1").key, "")

    def test_reports(self):
        with tempfile.TemporaryDirectory() as folder:
            rows = Path(folder) / "usage.jsonl"
            report = Path(folder) / "report.json"
            with redirect_stdout(io.StringIO()):
                rc = burn.main(["--rounds", "2", "--sleep", "0", "--fake-latency", "0",
                                "--report", str(report), "--jsonl", str(rows)])
            self.assertEqual(rc, 0)
            self.assertEqual(json.loads(report.read_text())["summary"]["calls"], 2)
            self.assertEqual(len(rows.read_text().splitlines()), 2)


class ProtocolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = mock_server.ThreadingHTTPServer(("127.0.0.1", 0), mock_server.Handler)
        cls.base = "http://127.0.0.1:%s/v1" % cls.server.server_port
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()

    def run_wire(self, wire, model):
        return burn.run(options("--provider", "custom", "--key", "dummy", "--base", self.base,
                                "--wire", wire, "--model", model, "--rounds", "1"))

    def test_all_protocols(self):
        for wire in ("openai", "anthropic", "responses"):
            with self.subTest(wire=wire):
                led = self.run_wire(wire, "mock-alpha")
                self.assertFalse(led.failed)
                self.assertEqual(led.completion, 128)

    def test_broken_stream_is_not_counted(self):
        led = self.run_wire("responses", "broken-stream")
        self.assertTrue(led.failed)
        self.assertEqual(led.calls, 0)


if __name__ == "__main__":
    unittest.main()
