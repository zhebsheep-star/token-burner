"""Run the Windows client and engine against a loopback-only fake API."""
from __future__ import annotations

import subprocess
import threading
from pathlib import Path

import mock_server


def main():
    root = Path(__file__).resolve().parents[1]
    with mock_server.ThreadingHTTPServer(("127.0.0.1", 18080), mock_server.Handler) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            subprocess.run([root / "cpp" / "engine-tests.exe"], timeout=15, check=True)
            subprocess.run([root / "TokenBurner.exe", "--test-models"], timeout=15, check=True)
            print("Native protocol tests passed")
        finally:
            server.shutdown()


if __name__ == "__main__":
    main()
