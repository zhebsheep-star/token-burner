#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
token-burner — 单纯消耗 token 的循环器（不是压测）

设计约束：
  * 单线程串行，一次只有一个在途请求，绝不并发。
  * 每次调用之间有 --sleep 间隔，没有连接洪泛、没有连接复用轰炸。
  * 目标是"token 计数"单调上涨，不是打满 QPS 或打死服务。

四种烧法：
  fresh   每轮重置上下文。prompt 恒定，只烧 completion。速率最稳、最省钱。
  echo    保留整段对话历史。prompt 随轮次线性膨胀，completion 恒定。
  stuff   每轮把上一轮输出复制 N 份塞回去。prompt 每轮 ×N，爆炸式。
  fork    每轮命令模型"逐字复述全部内容再扩写"。prompt+completion 双爆炸。

用法：
  python burn.py --provider fake --mode fork --rounds 6
  python burn.py --provider deepseek --key sk-xxx --mode fork --rounds 20 --max-tokens 8192
  python burn.py --provider openai --mode echo --duration 600 --budget 5000000

Ctrl+C 随时停，会正常打印报表。
"""
from __future__ import annotations

import argparse
import json
import os
import random
import signal
import string
import sys
import time
import urllib.error
import urllib.request
from dataclasses import dataclass, field
from typing import Any

# --------------------------------------------------------------------------- #
# 基础设施
# --------------------------------------------------------------------------- #

STOP = False


def _init_console() -> None:
    """Windows 控制台编码兜底：代码页 65001 就用 UTF-8，否则至少别抛 UnicodEncodeError。"""
    if os.name != "nt":
        return
    cp = ""
    try:
        cp = os.popen("chcp").read().strip().split()[-1]
    except Exception:
        pass
    for stream in (sys.stdout, sys.stderr):
        try:
            if cp == "65001":
                stream.reconfigure(encoding="utf-8", errors="replace")  # type: ignore[attr-defined]
            else:
                stream.reconfigure(errors="replace")  # type: ignore[attr-defined]
        except Exception:
            pass


_init_console()


def _sigint(_signum, _frame):
    global STOP
    STOP = True


signal.signal(signal.SIGINT, _sigint)
try:  # Windows 上 Ctrl+Break 也给个优雅退出
    signal.signal(signal.SIGBREAK, _sigint)  # type: ignore[attr-defined]
except Exception:
    pass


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
    cost: float = 0.0
    t0: float = field(default_factory=time.time)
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
                "elapsed_s": round(time.time() - self.t0, 2),
            }
        )

    def line(self, rnd: int, p: int, c: int, wall: float) -> str:
        return (
            f"[{rnd:>4}] p={fmt(p):>9}  c={fmt(c):>7}  hit={fmt(p + c):>9}"
            f"  | 累计 {fmt(self.total):>11}  {rate(self.total, wall):>10}"
            + (f"  ${self.cost:.4f}" if self.cost > 0 else "")
        )

    def report(self) -> dict[str, Any]:
        wall = time.time() - self.t0
        return {
            "calls": self.calls,
            "errors": self.errors,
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


def post_json(url: str, body: dict, headers: dict, timeout: float) -> dict:
    req = urllib.request.Request(
        url,
        data=json.dumps(body).encode("utf-8"),
        headers={"Content-Type": "application/json", **headers},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8"))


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
    choices = data.get("choices") or [{}]
    content = (choices[0].get("message") or {}).get("content") or ""
    usage = data.get("usage") or {}
    p = int(usage.get("prompt_tokens") or usage.get("input_tokens") or 0)
    c = int(usage.get("completion_tokens") or usage.get("output_tokens") or 0)
    if p == 0:  # 后端没回 usage 就退化成字符估算
        p = max(1, sum(len(m["content"]) for m in messages) // 4)
    if c == 0:
        c = max(1, len(content) // 4)
    return content, p, c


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
    url = cfg.base.rstrip("/") + "/v1/messages"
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
    blocks = data.get("content") or []
    content = "".join(b.get("text", "") for b in blocks if b.get("type") == "text")
    usage = data.get("usage") or {}
    p = int(usage.get("input_tokens") or 0)
    c = int(usage.get("output_tokens") or 0)
    if p == 0:
        p = max(1, sum(len(m["content"]) for m in messages) // 4)
    if c == 0:
        c = max(1, len(content) // 4)
    return content, p, c


def call_fake(cfg, messages: list[dict], max_tokens: int) -> tuple[str, int, int]:
    """离线自检后端：不联网，按字符数模拟 usage，返回结构跟真实响应一致。"""
    chars = sum(len(m["content"]) for m in messages)
    p = max(1, chars // 4)
    time.sleep(cfg.fake_latency)
    unit = "流式扩写占位文本 lorem ipsum dolor sit amet consectetur adipiscing elit. "
    reps = (max_tokens * 4) // len(unit) + 1
    content = (unit * reps)[: max_tokens * 4]
    return content, p, max_tokens


WIRES = {
    "openai": call_openai_wire,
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


def build_messages(cfg, convo: list[dict], last_text: str, rnd: int) -> list[dict]:
    """按烧法定制这一轮的 messages。convo 是不含 system 的对话历史。"""
    msgs: list[dict] = [{"role": "system", "content": cfg.system}]

    if cfg.mode == "fresh":
        # 每轮自成一体，只烧输出
        head = cfg.seed or SEED
        if rnd > 1:
            head = f"{head}\n\n（第 {rnd} 版，换全新角度重写）{random.choice(FORCE)}"
        msgs.append({"role": "user", "content": head})
        return msgs

    if cfg.mode == "echo":
        # 全量历史留下，prompt 线性涨
        if not convo:
            msgs.append({"role": "user", "content": cfg.seed or SEED})
        else:
            msgs.extend(convo)
            msgs.append({"role": "user", "content": random.choice(FORCE)})
        return msgs

    if cfg.mode == "stuff":
        blob = (last_text or cfg.seed or SEED) * max(1, cfg.stuff)
        msgs.append(
            {
                "role": "user",
                "content": f"{cfg.seed or SEED}\n\n=== 已有稿件 ===\n{blob}"
                f"\n\n=== 任务 ===\n{random.choice(FORCE)}",
            }
        )
        return msgs

    if cfg.mode == "pyramid":
        # 把上一轮的整段对话重复 stuff 遍再发出去：prompt 每轮 ×stuff，纯爆
        if not convo:
            msgs.append({"role": "user", "content": cfg.seed or SEED})
        else:
            for _ in range(max(2, cfg.stuff)):
                msgs.extend(convo)
            msgs.append({"role": "user", "content": random.choice(FORCE)})
        return msgs

    # fork：复述 + 扩写，prompt 与 completion 双爆炸
    if not convo:
        msgs.append({"role": "user", "content": cfg.seed or SEED})
    else:
        msgs.extend(convo)
        msgs.append({"role": "user", "content": FORK_CMD})
    return msgs


def est_prompt_tokens(msgs: list[dict]) -> int:
    return max(1, sum(len(m["content"]) for m in msgs) // 4)


def shrink(msgs: list[dict]) -> list[dict]:
    """上下文过长时砍中间历史，只留 system + 尾部，并且保证第一条对话是 user。"""
    rest = msgs[1:]
    if len(rest) <= 4:
        return msgs
    tail = rest[-4:]
    while tail and tail[0]["role"] != "user":
        tail = tail[1:]
    if not tail:
        tail = [rest[-1]]
    return [msgs[0], *tail]


# --------------------------------------------------------------------------- #
# 主循环
# --------------------------------------------------------------------------- #


def run(cfg, on_event=None, should_stop=None) -> Ledger:
    """跑燃烧循环。

    on_event(kind, payload) : kind = round / retry / error / fatal，供 CLI 之外的界面订阅
    should_stop() -> bool   : 外部停止信号（GUI 的停止按钮）
    """
    quiet = bool(getattr(cfg, "quiet", False))

    def say(*a):
        if not quiet:
            print(*a, flush=True)

    def emit(kind: str, payload: dict) -> None:
        if on_event is None:
            return
        try:
            on_event(kind, payload)
        except Exception:
            pass

    def halted() -> bool:
        return bool(STOP) or bool(should_stop and should_stop())

    def nap(secs: float) -> None:
        """可被停止信号打断的 sleep。"""
        end = time.time() + secs
        while time.time() < end:
            if halted():
                return
            time.sleep(min(0.1, max(0.0, end - time.time())))

    led = Ledger()
    wire = WIRES[cfg.wire]
    convo: list[dict] = []  # 不含 system 的对话历史
    last_text = ""
    rnd = 0
    backoff = 1.0

    say(
        f">> token-burner | provider={cfg.provider} model={cfg.model} mode={cfg.mode} "
        f"max_tokens={cfg.max_tokens} 停止条件: "
        f"rounds={cfg.rounds or 'inf'} duration={cfg.duration or 'inf'}s "
        f"budget={cfg.budget or 'inf'} tokens"
    )
    say("-" * 96)
    emit("start", {"provider": cfg.provider, "model": cfg.model, "mode": cfg.mode})

    while not halted():
        rnd += 1
        if cfg.rounds and rnd > cfg.rounds:
            break
        if cfg.duration and (time.time() - led.t0) >= cfg.duration:
            break
        if cfg.budget and led.total >= cfg.budget:
            break

        msgs = build_messages(cfg, convo, last_text, rnd)
        guard_hit = False
        if cfg.max_prompt > 0 and est_prompt_tokens(msgs) > cfg.max_prompt:
            msgs = shrink(msgs)
            guard_hit = True

        try:
            content, p, c = wire(cfg, msgs, cfg.max_tokens)
            backoff = 1.0
        except urllib.error.HTTPError as exc:
            led.errors += 1
            detail = ""
            try:
                detail = exc.read().decode("utf-8", "replace")[:300]
            except Exception:
                pass
            say(f"[{rnd:>4}] HTTP {exc.code} {exc.reason} {detail}")
            emit("error", {"round": rnd, "code": exc.code, "detail": detail})
            if exc.code in (401, 403):
                say("-> 鉴权失败，检查 key。停止。")
                emit("fatal", {"reason": f"HTTP {exc.code} 鉴权失败"})
                break
            if exc.code == 429 or exc.code >= 500:
                wait = min(cfg.max_backoff, backoff)
                say(f"-> 退避 {wait:.1f}s 后重试")
                emit("retry", {"round": rnd, "wait": wait, "code": exc.code})
                nap(wait)
                backoff = min(cfg.max_backoff, backoff * 2)
                rnd -= 1
                continue
            break
        except Exception as exc:  # 网络 / 解析
            led.errors += 1
            say(f"[{rnd:>4}] 错误 {type(exc).__name__}: {exc}")
            emit("error", {"round": rnd, "code": 0, "detail": f"{type(exc).__name__}: {exc}"})
            wait = min(cfg.max_backoff, backoff)
            nap(wait)
            backoff = min(cfg.max_backoff, backoff * 2)
            rnd -= 1
            continue

        wall = time.time() - led.t0
        led.record(rnd, p, c, cfg.price_in, cfg.price_out)
        say(led.line(rnd, p, c, wall) + ("  [ctx裁切]" if guard_hit else ""))
        if cfg.show_reply and content:
            say("    -> " + content[:160].replace("\n", " ") + " ...")

        emit(
            "round",
            {
                "round": rnd,
                "prompt_tokens": p,
                "completion_tokens": c,
                "total_tokens": p + c,
                "cum_prompt": led.prompt,
                "cum_completion": led.completion,
                "cum_total": led.total,
                "cost_usd": round(led.cost, 6),
                "elapsed_s": round(wall, 2),
                "tokens_per_second": round(led.total / wall) if wall > 0 else 0,
                "clipped": guard_hit,
                "preview": (content or "")[:160].replace("\n", " "),
            },
        )

        last_text = content
        if cfg.mode in ("echo", "fork", "pyramid"):
            # 这一轮真正发出去的对话 + 回复，成为下一轮的底料（交替合法）
            convo = [*msgs[1:], {"role": "assistant", "content": content}]
            if len(convo) > cfg.history_cap * 2:
                convo = [*convo[:2], *convo[-cfg.history_cap * 2 :]]

        if cfg.sleep > 0:
            nap(cfg.sleep)

        # 定期落盘，随时能看进度
        if cfg.report and (rnd % 5 == 0 or halted()):
            led.dump(cfg.report)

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
    ap.add_argument("--wire", default=None, choices=["openai", "anthropic", "fake"])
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
    ap.add_argument("--history-cap", type=int, default=40, help="历史最多保留多少条消息")
    ap.add_argument("--max-prompt", type=int, default=180000, help="prompt token 软上限，超了就裁历史，0=不限")
    ap.add_argument("--max-backoff", type=float, default=60.0)
    ap.add_argument("--price-in", type=float, default=0.0, help="输入价 $/1M tokens")
    ap.add_argument("--price-out", type=float, default=0.0, help="输出价 $/1M tokens")
    ap.add_argument("--report", default="report.json", help="报表落盘路径，空串=不落盘")
    ap.add_argument("--jsonl", default="burn.jsonl", help="每轮明细追加写入，空串=不写")
    ap.add_argument("--show-reply", action="store_true")
    ap.add_argument("--fake-latency", type=float, default=0.05)

    cfg = ap.parse_args(argv)

    preset = PRESETS.get(cfg.provider, {})
    cfg.base = cfg.base or preset.get("base", "")
    cfg.model = cfg.model or preset.get("model", "unknown")
    cfg.wire = cfg.wire or preset.get("wire", "openai")
    if cfg.provider == "fake":
        cfg.wire = "fake"
    if cfg.key is None:
        env_name = preset.get("key_env", "")
        cfg.key = os.environ.get(env_name, "") if env_name else ""

    if check_key and cfg.wire != "fake" and not cfg.key and cfg.provider != "ollama":
        print(
            f"! 没有拿到 {cfg.provider} 的 key。用 --key 传，或先 set 环境变量 "
            f"{preset.get('key_env', 'XX_API_KEY')}。\n"
            f"  先跑离线自检：python burn.py --provider fake --mode fork --rounds 6",
            flush=True,
        )
        sys.exit(2)

    return cfg


def main(argv: list[str] | None = None) -> int:
    cfg = parse_args(argv)
    led = run(cfg)
    summary(led)

    if cfg.report:
        led.dump(cfg.report)
        print(f"\n报表已写入 {cfg.report}", flush=True)
    if cfg.jsonl and led.rows:
        with open(cfg.jsonl, "a", encoding="utf-8") as fh:
            for row in led.rows:
                fh.write(json.dumps(row, ensure_ascii=False) + "\n")
        print(f"明细已追加 {cfg.jsonl}（{len(led.rows)} 行）", flush=True)
    return 0 if led.calls else 1


if __name__ == "__main__":
    raise SystemExit(main())
