#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""本地 mock 服务：模仿 OpenAI / Anthropic 的响应结构，用来验证解析与记账，不花一分钱。"""
from __future__ import annotations

import argparse
import json
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

CALLS = {"n": 0}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_a):  # 静音
        pass

    def do_GET(self):  # noqa: N802
        if self.path.startswith("/v1/models"):
            ids = [f"mock-model-{i:02d}" for i in range(1, 14)] + [
                "mock-alpha",
                "mock-beta",
                "mock-really-long-model-name-for-overflow-check",
            ]
            payload = {"object": "list", "data": [{"id": m} for m in ids]}
            data = json.dumps(payload).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        self.send_response(404)
        self.end_headers()

    def do_POST(self):  # noqa: N802
        length = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(length).decode("utf-8") if length else "{}"
        try:
            body = json.loads(raw)
        except Exception:
            body = {}

        msgs = body.get("messages") or []
        chars = sum(len(m.get("content") or "") for m in msgs)
        CALLS["n"] += 1
        n = CALLS["n"]

        model = body.get("model")
        if model == "only-responses" and self.path.endswith("/chat/completions"):
            self.send_error(404, "use /responses")
            return
        if self.path.endswith("/responses"):
            if not body.get("stream") or not body.get("input") or not body.get("max_output_tokens"):
                self.send_error(400)
                return
            if model == "slow":
                time.sleep(3)
                self.close_connection = True
                return
            events = [{"type": "response.output_text.delta", "delta": "测试🟠"}]
            if model != "broken-stream":
                events.append({"type": "response.completed", "response": {
                    "usage": {"input_tokens": 12, "output_tokens": 128}}})
            data = "".join("data: " + json.dumps(e) + "\r\n\r\n" for e in events).encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return

        if self.path.endswith("/v1/messages"):  # Anthropic 形状
            payload = {
                "id": f"msg_{n}",
                "type": "message",
                "role": "assistant",
                "content": [{"type": "text", "text": f"第{n}次复述。" * 40}],
                "usage": {"input_tokens": chars // 4, "output_tokens": 128},
            }
        else:  # OpenAI 形状
            payload = {
                "id": f"chatcmpl-{n}",
                "object": "chat.completion",
                "choices": [
                    {
                        "index": 0,
                        "message": {"role": "assistant", "content": f"第{n}次复述。" * 40},
                        "finish_reason": "stop",
                    }
                ],
                "usage": {
                    "prompt_tokens": max(1, chars // 4),
                    "completion_tokens": 128,
                    "total_tokens": max(1, chars // 4) + 128,
                },
            }

        data = json.dumps(payload).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=18080)
    args = ap.parse_args()
    srv = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    print(f"mock 服务已起: http://127.0.0.1:{args.port}/v1", flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
