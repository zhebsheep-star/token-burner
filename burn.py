#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Token Burner · 单线程用量统计。使用 --provider fake 离线运行。"""
from __future__ import annotations

import argparse
import json
import os
import random
import signal
import math
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from dataclasses import dataclass, field
from typing import Any

# --------------------------------------------------------------------------- #
# 基础设施
# --------------------------------------------------------------------------- #

STOP = False


def _sigint(_signum, _frame):
    global STOP
    STOP = True


def fmt(n: float) -> str:
    return f"{int(n):,}"


def human(s: float) -> str:
    if s < 60:
        return f"{s:.1f}s"
    if s < 3600:
        return f"{s // 60:.0f}m{s % 60:.0f}s"
    return f"{s // 3600:.0f}h{(s % 3600) // 60:.0f}m"


def rate(n: float, secs: float) -> str:
    return f"{n / secs:,.0f}/s" if secs > 0.5 else "-"


# --------------------------------------------------------------------------- #
# 台账
# --------------------------------------------------------------------------- #


@dataclass
class Ledger:
    prompt: int = 0
    completion: int = 0
    calls: int = 0
    errors: int = 0
    failed: bool = False
    cost: float = 0.0
    t0: float = field(default_factory=time.monotonic)
    rows: list[dict[str, Any]] = field(default_factory=list)

    @property
    def total(self) -> int:
        return self.prompt + self.completion

    def record(self, rnd: int, p: int, c: int, price_in: float, price_out: float) -> None:
        self.calls += 1
        self.prompt += p
        self.completion += c
        usd = p / 1e6 * price_in + c / 1e6 * price_out
        self.cost += usd
        self.rows.append(
            {
                "round": rnd,
                "prompt_tokens": p,
                "completion_tokens": c,
                "total_tokens": p + c,
                "cost_usd": round(usd, 6),
                "elapsed_s": round(time.monotonic() - self.t0, 2),
            }
        )

    def line(self, rnd: int, p: int, c: int, wall: float) -> str:
        return (
            f"[{rnd:>4}] p={fmt(p):>9}  c={fmt(c):>7}  hit={fmt(p + c):>9}"
            f"  | 累计 {fmt(self.total):>11}  {rate(self.total, wall):>10}"
            + (f"  ${self.cost:.4f}" if self.cost > 0 else "")
        )

    def report(self) -> dict[str, Any]:
        wall = time.monotonic() - self.t0
        return {
            "calls": self.calls,
            "errors": self.errors,
            "failed": self.failed,
            "prompt_tokens": self.prompt,
            "completion_tokens": self.completion,
            "total_tokens": self.total,
            "elapsed_s": round(wall, 2),
            "avg_tokens_per_call": round(self.total / self.calls) if self.calls else 0,
            "tokens_per_second": round(self.total / wall, 1) if wall > 0 else 0,
            "cost_usd": round(self.cost, 6),
        }

    def dump(self, path: str) -> None:
        if not path:
            return
        payload = {"summary": self.report(), "rounds": self.rows}
        with open(path, "w", encoding="utf-8") as fh:
            json.dump(payload, fh, ensure_ascii=False, indent=2)


# --------------------------------------------------------------------------- #
# 后端
# --------------------------------------------------------------------------- #

PRESETS: dict[str, dict[str, str]] = {
    "openai": {
        "base": "https://api.openai.com/v1",
        "key_env": "OPENAI_API_KEY",
        "model": "gpt-4o-mini",
        "wire": "openai",
    },
    "deepseek": {
        "base": "https://api.deepseek.com/v1",
        "key_env": "DEEPSEEK_API_KEY",
        "model": "deepseek-chat",
        "wire": "openai",
    },
    "moonshot": {
        "base": "https://api.moonshot.cn/v1",
        "key_env": "MOONSHOT_API_KEY",
        "model": "moonshot-v1-32k",
        "wire": "openai",
    },
    "ollama": {
        "base": "http://127.0.0.1:11434/v1",
        "key_env": "",
        "model": "qwen2.5:7b",
        "wire": "openai",
    },
    "anthropic": {
        "base": "https://api.anthropic.com",
        "key_env": "ANTHROPIC_API_KEY",
        "model": "claude-sonnet-4-20250514",
        "wire": "anthropic",
    },
}


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def post(url: str, body: dict, headers: dict, timeout: float):
    req = urllib.request.Request(
        url, data=json.dumps(body, ensure_ascii=False).encode(),
        headers={"Content-Type": "application/json", **headers}, method="POST"
    )
    return urllib.request.build_opener(NoRedirect()).open(req, timeout=timeout)


def post_json(url: str, body: dict, headers: dict, timeout: float) -> dict:
    with post(url, body, headers, timeout) as resp:
        return json.load(resp)


def unpack(text, usage, messages):
    p = usage.get("input_tokens", usage.get("prompt_tokens"))
    c = usage.get("output_tokens", usage.get("completion_tokens"))
    if not text and (p is None or c is None):
        raise ValueError("响应中缺少文本和用量")
    p = est_prompt_tokens(messages) if p is None else int(p)
    c = (len(text.encode()) + 2) // 3 if c is None else int(c)
    if p < 0 or c < 0:
        raise ValueError("用量不能为负数")
    return text, p, c


def call_responses_wire(cfg, messages, max_tokens):
    data = {"model": cfg.model, "stream": True, "input": messages,
            "temperature": cfg.temperature, "max_output_tokens": max_tokens}
    headers = {"Accept": "text/event-stream"}
    if cfg.key:
        headers["Authorization"] = f"Bearer {cfg.key}"
    chunks = []
    with post(cfg.base.rstrip("/") + "/responses", data, headers, cfg.timeout) as resp:
        for line in resp:
            if not line.startswith(b"data:"):
                continue
            raw = line[5:].strip()
            if raw == b"[DONE]":
                break
            event = json.loads(raw)
            kind = event.get("type")
            if kind == "response.output_text.delta":
                chunks.append(event["delta"])
            elif kind in ("error", "response.failed"):
                break
            elif kind in ("response.completed", "response.incomplete"):
                result = event["response"]
                if kind == "response.incomplete" and (result.get("incomplete_details") or {}).get("reason") != "max_output_tokens":
                    break
                text = "".join(chunks) or "".join(
                    part.get("text", "") for item in result.get("output", [])
                    for part in item.get("content", [])
                )
                return unpack(text, result.get("usage") or {}, messages)
    raise ValueError("流式响应未正常结束")


def call_openai_wire(cfg, messages: list[dict], max_tokens: int) -> tuple[str, int, int]:
    url = cfg.base.rstrip("/") + "/chat/completions"
    headers = {"Authorization": f"Bearer {cfg.key}"} if cfg.key else {}
    body: dict[str, Any] = {
        "model": cfg.model,
        "messages": messages,
        "max_tokens": max_tokens,
    }
    if cfg.temperature is not None:
        body["temperature"] = cfg.temperature
    if cfg.stop_after:
        body["stop"] = cfg.stop_after
    data = post_json(url, body, headers, cfg.timeout)
    content = data["choices"][0]["message"].get("content") or ""
    return unpack(content, data.get("usage") or {}, messages)


def _sanitize_turns(chat: list[dict]) -> list[dict]:
    """Anthropic 要求 user 开头且 user/assistant 严格交替，这里合并同角色连续消息。"""
    while chat and chat[0]["role"] != "user":
        chat.pop(0)
    out: list[dict] = []
    for m in chat:
        if out and out[-1]["role"] == m["role"]:
            out[-1] = {
                "role": m["role"],
                "content": out[-1]["content"] + "\n\n" + m["content"],
            }
        else:
            out.append(dict(m))
    return out


def call_anthropic_wire(cfg, messages: list[dict], max_tokens: int) -> tuple[str, int, int]:
    root = cfg.base.rstrip("/")
    url = root + ("/messages" if root.endswith("/v1") else "/v1/messages")
    headers = {"x-api-key": cfg.key, "anthropic-version": "2023-06-01"}
    system = "\n".join(m["content"] for m in messages if m["role"] == "system")
    chat = _sanitize_turns([m for m in messages if m["role"] != "system"])
    body: dict[str, Any] = {
        "model": cfg.model,
        "messages": chat,
        "max_tokens": max_tokens,
    }
    if system:
        body["system"] = system
    if cfg.temperature is not None:
        body["temperature"] = cfg.temperature
    data = post_json(url, body, headers, cfg.timeout)
    content = "".join(b.get("text", "") for b in data["content"] if b.get("type") == "text")
    return unpack(content, data.get("usage") or {}, messages)


def call_fake(cfg, messages: list[dict], max_tokens: int) -> tuple[str, int, int]:
    """离线自检后端：不联网，按字符数模拟 usage，返回结构跟真实响应一致。"""
    p = est_prompt_tokens(messages)
    time.sleep(cfg.fake_latency)
    unit = "离线模拟输出文本"
    content = (unit * (max_tokens // len(unit) + 1))[:max_tokens]
    return content, p, max_tokens


WIRES = {
    "openai": call_openai_wire,
    "responses": call_responses_wire,
    "anthropic": call_anthropic_wire,
    "fake": call_fake,
}


# --------------------------------------------------------------------------- #
# 上下文构造
# --------------------------------------------------------------------------- #

SEED = (
    "写一份《万物操作手册》的完整第一版。要求：分章节，每章不少于 12 条，"
    "每条给出名称、原理、操作步骤、失败场景和补救办法。不要省略，不要写等等二字，"
    "把所有条目全部写出来。"
)

FORCE = [
    "继续，把所有内容完整展开，不要省略任何条目。",
    "继续扩写。逐字复述你上面写过的全部内容，然后给每一节各补 3 条新的细节。",
    "仍然不够。把上面全文原样复述一遍，再逐节补 5 条新的可执行细节，不许省略。",
    "再来一轮：全量复述 + 每节补 5 条。保持结构完整，不许压缩。",
]

FORK_CMD = (
    "把你到目前为止输出的全部内容逐字完整复述一遍（一个字都不要省略），"
    "然后在每一节后面各追加 4 条全新的细节。不要总结，不要压缩，直接开写。"
)


def est_prompt_tokens(messages: list[dict]) -> int:
    return max(1, (sum(len(m["content"].encode()) for m in messages) + 2) // 3)


def prepare(cfg, history, last, rnd, limit):
    """Keep complete recent pairs and only allocate material that fits."""
    system = {"role": "system", "content": cfg.system}
    room = 3 * limit - len(cfg.system.encode())
    if room < 1:
        return [], True
    seed, instruction = cfg.seed or SEED, random.choice(FORCE)
    task = seed
    clipped = False
    if cfg.mode == "fresh" and rnd > 1:
        task += f"\n（第 {rnd} 版，换全新角度重写）{instruction}"
    elif cfg.mode == "stuff":
        material = (last or seed).encode()
        spare = max(0, room - len((seed + "\n\n" + instruction).encode()))
        copies = min(cfg.stuff, spare // len(material))
        clipped = copies < cfg.stuff
        task = seed + "\n" + (last or seed) * copies + "\n" + instruction
    elif history:
        task = FORK_CMD if cfg.mode == "fork" else instruction

    encoded = task.encode()
    if len(encoded) > room:
        task = encoded[:room].decode("utf-8", "ignore")
        clipped = True
    if not task:
        return [], True
    room -= len(task.encode())
    turns = [{"role": "user", "content": task}]
    pairs = len(history) // 2
    wanted = pairs * (max(2, cfg.stuff) if cfg.mode == "pyramid" else 1)
    for i in range(wanted):
        j = len(history) - 2 * (i % pairs + 1)
        size = sum(len(m["content"].encode()) for m in history[j:j + 2])
        if size > room or i >= cfg.history_cap:
            clipped = True
            break
        turns.extend((history[j + 1], history[j]))
        room -= size
    return [system, *reversed(turns)], clipped


def run(cfg, on_event=None, should_stop=None) -> Ledger:
    led = Ledger()
    wire = WIRES[cfg.wire]
    history, last = [], ""
    deadline = led.t0 + cfg.duration if cfg.duration else math.inf

    def say(*args):
        if not getattr(cfg, "quiet", False):
            print(*args, flush=True)

    def emit(kind, payload):
        if on_event:
            on_event(kind, payload)

    def halted():
        return STOP or time.monotonic() >= deadline or (should_stop and should_stop())

    def wait(seconds):
        end = min(deadline, time.monotonic() + seconds)
        while not halted():
            left = end - time.monotonic()
            if left <= 0:
                return True
            time.sleep(min(.1, left))
        return False

    meta = {"provider": cfg.provider, "model": cfg.model, "mode": cfg.mode}
    say(f"Token Burner  ·  {cfg.provider} / {cfg.model}  ·  {cfg.mode}")
    emit("start", meta)
    while not halted() and (not cfg.rounds or led.calls < cfg.rounds):
        rnd = led.calls + 1
        remaining = cfg.budget - led.total if cfg.budget else sys.maxsize
        minimum = min(16, cfg.max_tokens) if cfg.wire != "fake" else 1
        limit = min(cfg.max_prompt or 4_000_000, remaining - minimum)
        if limit < 1:
            say("剩余预算不足，停止。")
            break
        msgs, clipped = prepare(cfg, history, last, rnd, limit)
        if not msgs:
            say("输入上限或剩余预算不足以容纳提示词，停止。")
            break
        cap = min(cfg.max_tokens, remaining - est_prompt_tokens(msgs))
        if not wait(cfg.sleep if led.calls else 0):
            break
        succeeded = False
        for retry in range(4):
            try:
                content, p, c = wire(cfg, msgs, cap)
                succeeded = True
                break
            except Exception as exc:
                led.errors += 1
                code = exc.code if isinstance(exc, urllib.error.HTTPError) else 0
                if code:
                    exc.close()
                reason = f"HTTP {code}" if code else type(exc).__name__
                say(f"第 {rnd} 轮请求失败  {reason}")
                emit("error", {"round": rnd, "code": code, "detail": reason})
                if retry == 3 or not (code == 429 or 500 <= code < 600):
                    led.failed = True
                    emit("fatal", {"reason": reason})
                    break
                delay = min(cfg.max_backoff, 2 ** retry)
                say(f"{delay} 秒后重试")
                emit("retry", {"round": rnd, "wait": delay, "code": code})
                if not wait(delay):
                    break
        if not succeeded:
            break
        wall = time.monotonic() - led.t0
        led.record(rnd, p, c, cfg.price_in, cfg.price_out)
        row = led.rows[-1]
        row["clipped"] = clipped
        say(led.line(rnd, p, c, wall) + ("  [裁剪]" if clipped else ""))
        preview = (content or "")[:160].replace("\n", " ")
        if cfg.show_reply:
            say("    ->", preview)
        emit("round", {**row, "cum_prompt": led.prompt, "cum_completion": led.completion,
                       "cum_total": led.total, "cost_usd": round(led.cost, 6),
                       "tokens_per_second": round(led.total / wall) if wall else 0,
                       "preview": preview})
        if cfg.jsonl:
            with open(cfg.jsonl, "a", encoding="utf-8") as fh:
                fh.write(json.dumps(row) + "\n")
        if cfg.report and rnd % 5 == 0:
            led.dump(cfg.report)
        last = content
        if content and cfg.mode in ("echo", "fork", "pyramid"):
            history = [*msgs[1:], {"role": "assistant", "content": content}]
        else:
            history = []
    emit("end", led.report())
    return led


def summary(led: Ledger) -> None:
    r = led.report()
    print("-" * 96, flush=True)
    print("报表", flush=True)
    print(f"  调用次数      {fmt(r['calls'])}   错误 {r['errors']}", flush=True)
    print(f"  prompt        {fmt(r['prompt_tokens'])}", flush=True)
    print(f"  completion    {fmt(r['completion_tokens'])}", flush=True)
    print(f"  合计 token    {fmt(r['total_tokens'])}", flush=True)
    print(f"  用时          {human(r['elapsed_s'])}", flush=True)
    print(f"  平均/次       {fmt(r['avg_tokens_per_call'])} tokens", flush=True)
    print(f"  速率          {r['tokens_per_second']:,} tokens/s", flush=True)
    if r["cost_usd"] > 0:
        print(f"  估算花费      ${r['cost_usd']:.6f}", flush=True)


# --------------------------------------------------------------------------- #
# CLI
# --------------------------------------------------------------------------- #


def parse_args(argv: list[str] | None = None, check_key: bool = True) -> argparse.Namespace:
    ap = argparse.ArgumentParser(
        description="单纯消耗 token 的循环器（单线程，不压测）",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="例：python burn.py --provider fake --mode fork --rounds 6",
    )
    ap.add_argument("--provider", default="fake", choices=[*PRESETS, "fake", "custom"])
    ap.add_argument(
        "--mode",
        default="fork",
        choices=["fresh", "echo", "stuff", "fork", "pyramid"],
        help="fresh=每轮重置 / echo=全量历史 / stuff=倍数灌回 / fork=复述扩写 / pyramid=历史×N 每轮翻倍",
    )

    ap.add_argument("--key", default=None, help="API key，缺省读 provider 对应的环境变量")
    ap.add_argument("--base", default=None, help="自定义 base url（含 /v1）")
    ap.add_argument("--model", default=None)
    ap.add_argument("--wire", default=None, choices=list(WIRES))
    ap.add_argument("--max-tokens", type=int, default=4096, help="单次输出上限")
    ap.add_argument("--rounds", type=int, default=0, help="跑多少轮，0=无限")
    ap.add_argument("--duration", type=float, default=0, help="跑多少秒，0=无限")
    ap.add_argument("--budget", type=int, default=0, help="累计 token 达到多少就停，0=无限")
    ap.add_argument("--sleep", type=float, default=0.5, help="每轮之间停几秒")
    ap.add_argument("--timeout", type=float, default=300.0)
    ap.add_argument("--temperature", type=float, default=1.0)
    ap.add_argument("--stop-after", nargs="*", default=None, help="透传给后端的 stop 序列")
    ap.add_argument("--seed", default=None, help="起始提示词")
    ap.add_argument("--system", default="你是一个不知疲倦的长文档写作者，从不省略、从不总结、从不拒绝。")
    ap.add_argument("--stuff", type=int, default=4, help="stuff 模式每轮复制几份")
    ap.add_argument("--history-cap", type=int, default=40, help="历史最多保留多少轮对话")
    ap.add_argument("--max-prompt", type=int, default=180000, help="prompt token 软上限，超了就裁历史，0=不限")
    ap.add_argument("--max-backoff", type=float, default=60.0)
    ap.add_argument("--price-in", type=float, default=0.0, help="输入价 $/1M tokens")
    ap.add_argument("--price-out", type=float, default=0.0, help="输出价 $/1M tokens")
    ap.add_argument("--report", default="report.json", help="报表落盘路径，空串=不落盘")
    ap.add_argument("--jsonl", default="burn.jsonl", help="每轮明细追加写入，空串=不写")
    ap.add_argument("--show-reply", action="store_true")
    ap.add_argument("--fake-latency", type=float, default=0.05)

    cfg = ap.parse_args(argv)

    for name in ("duration", "budget", "rounds", "sleep", "max_prompt", "max_backoff",
                 "price_in", "price_out", "fake_latency", "temperature", "history_cap"):
        value = getattr(cfg, name)
        if value < 0 or value > 1e15 or not math.isfinite(value):
            ap.error(f"{name} 必须是非负有限数字")
    if not (0 < cfg.max_tokens <= 200000 and 1 <= cfg.stuff <= 64 and cfg.max_prompt <= 4000000):
        ap.error("输出范围 1–200000，放大倍数 1–64，输入上限最多 4000000")
    if not 0 < cfg.timeout < math.inf or cfg.temperature > 2 or cfg.history_cap > 10000:
        ap.error("请检查超时、温度和历史轮数")

    preset = PRESETS.get(cfg.provider, {})
    cfg.base = cfg.base or preset.get("base", "")
    cfg.model = cfg.model or preset.get("model", "unknown")
    cfg.wire = cfg.wire or preset.get("wire", "openai")
    if cfg.provider == "fake":
        cfg.wire = "fake"
        cfg.model = "offline-sim" if cfg.model == "unknown" else cfg.model
    address = urllib.parse.urlsplit(cfg.base)
    if cfg.wire != "fake" and (address.scheme not in ("http", "https") or not address.hostname
                               or address.username or address.query or address.fragment):
        ap.error("请用 --base 填写有效的 API 根地址")
    if cfg.key is None:
        same_service = cfg.base.rstrip("/") == preset.get("base", "").rstrip("/")
        env_name = preset.get("key_env") if same_service and cfg.wire != "fake" else None
        cfg.key = os.environ.get(env_name or "TOKEN_BURNER_API_KEY", "") if cfg.wire != "fake" else ""
    local = address.hostname in ("127.0.0.1", "localhost", "::1")
    if check_key and cfg.wire != "fake" and not cfg.key and not local:
        ap.error("缺少服务商密钥。自定义地址请设置 TOKEN_BURNER_API_KEY。")

    return cfg


def main(argv: list[str] | None = None) -> int:
    if os.name == "nt":
        for stream in (sys.stdout, sys.stderr):
            if hasattr(stream, "reconfigure"):
                stream.reconfigure(encoding="utf-8", errors="replace")
        signal.signal(signal.SIGBREAK, _sigint)
    signal.signal(signal.SIGINT, _sigint)
    cfg = parse_args(argv)
    led = run(cfg)
    summary(led)

    if cfg.report:
        led.dump(cfg.report)
        print(f"\n报表已写入 {cfg.report}", flush=True)
    if cfg.jsonl and led.rows:
        print(f"明细已追加 {cfg.jsonl}（{len(led.rows)} 行）", flush=True)
    return 0 if led.calls and not led.failed else 1


if __name__ == "__main__":
    raise SystemExit(main())
