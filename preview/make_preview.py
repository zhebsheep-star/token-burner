#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""生成 Token Burner 新版界面静态预览图（仅设计稿，不涉及程序实现）。"""
from __future__ import annotations

import os

from PIL import Image, ImageChops, ImageDraw, ImageFont

W, H = 1600, 1000
S = 2

BG = (13, 14, 17)
PANEL = (19, 21, 25)
RAISED = (25, 28, 34)
INPUT = (10, 12, 16)
BORDER = (35, 39, 47)
BORDER_HI = (51, 58, 69)
TEXT = (232, 234, 240)
MUTED = (138, 147, 163)
FAINT = (90, 98, 112)
ACCENT = (255, 106, 61)
GOOD = (61, 220, 151)
WARN = (245, 184, 61)
INBAR = (58, 66, 80)

FONT_PATHS = {
    "ui": r"C:\Windows\Fonts\msyh.ttc",
    "uib": r"C:\Windows\Fonts\msyhbd.ttc",
    "num": r"C:\Windows\Fonts\segoeuib.ttf",
    "numr": r"C:\Windows\Fonts\segoeui.ttf",
    "mono": r"C:\Windows\Fonts\consola.ttf",
    "monob": r"C:\Windows\Fonts\consolab.ttf",
}

_fonts: dict[tuple[str, int], ImageFont.FreeTypeFont] = {}


def px(v: float) -> int:
    return int(round(v * S))


def F(name: str, size: float) -> ImageFont.FreeTypeFont:
    key = (name, int(size * S))
    if key not in _fonts:
        _fonts[key] = ImageFont.truetype(FONT_PATHS[name], key[1])
    return _fonts[key]


def rr(d, box, radius, fill=None, outline=None, width=1):
    d.rounded_rectangle(
        [px(box[0]), px(box[1]), px(box[2]), px(box[3])],
        radius=px(radius),
        fill=fill,
        outline=outline,
        width=px(width) if outline else 0,
    )


def txt(d, x, y, s, font, fill, anchor="la"):
    d.text((px(x), px(y)), s, font=F(*font), fill=fill, anchor=anchor)


def f_for(text, base="mono"):
    """含中文的文本退回雅黑，避免等宽字体缺字。"""
    return base if text.isascii() else "ui"


def tri_down(d, cx, cy, fill):
    d.polygon(
        [(px(cx - 4), px(cy - 2)), (px(cx + 4), px(cy - 2)), (px(cx), px(cy + 3))],
        fill=fill,
    )


def line(d, x0, y0, x1, y1, fill, width=1):
    d.line([px(x0), px(y0), px(x1), px(y1)], fill=fill, width=max(1, px(width)))


def dashed_hline(d, x0, x1, y, fill, dash=8, gap=6):
    x = x0
    while x < x1:
        xe = min(x + dash, x1)
        line(d, x, y, xe, y, fill, 1)
        x += dash + gap


def main():
    img = Image.new("RGBA", (px(W), px(H)), BG + (255,))
    d = ImageDraw.Draw(img)

    # ===================== 顶部标题栏 =====================
    rr(d, (24, 19, 50, 45), 7, fill=ACCENT)
    # logo: 上升折线
    pts = [(30, 40), (35, 35), (40, 37), (45, 26)]
    d.line([(px(x), px(y)) for x, y in pts], fill=(24, 12, 8), width=px(2.2), joint="curve")

    txt(d, 64, 32, "Token Burner", ("num", 18), TEXT, "lm")
    txt(d, 216, 32, "纯 token 消耗器 · 单线程串行", ("ui", 11), FAINT, "lm")

    # 状态
    d.ellipse([px(1284 - 4), px(32 - 4), px(1284 + 4), px(32 + 4)], fill=GOOD)
    txt(d, 1296, 32, "运行中", ("ui", 12), GOOD, "lm")

    # 暂停按钮
    rr(d, (1352, 16, 1450, 48), 6, fill=(29, 33, 41), outline=BORDER)
    txt(d, 1401, 32, "暂停", ("ui", 12), TEXT, "mm")

    # 停止按钮（主操作）
    rr(d, (1462, 16, 1580, 48), 6, fill=ACCENT)
    txt(d, 1521, 32, "停止", ("uib", 12), (24, 12, 8), "mm")

    line(d, 0, 64, W, 64, BORDER)

    # ===================== 左侧：控制面板 =====================
    rr(d, (20, 84, 360, 940), 10, fill=PANEL, outline=BORDER)

    txt(d, 36, 106, "连接", ("ui", 11), FAINT)
    txt(d, 344, 106, "PARAMETERS" if False else "", ("ui", 11), FAINT, "ra")

    def field(label, label_y, value, box_y, arrow=False, mono=False, muted=False):
        txt(d, 36, label_y, label, ("ui", 11), MUTED)
        rr(d, (36, box_y, 344, box_y + 34), 6, fill=INPUT, outline=BORDER)
        fam = "mono" if mono else "ui"
        txt(d, 46, box_y + 17, value, (fam, 12), MUTED if muted else TEXT, "lm")
        if arrow:
            tri_down(d, 332, box_y + 17, MUTED)

    field("后端", 128, "deepseek", 144, arrow=True)
    field("模型", 188, "deepseek-chat", 204, mono=True)
    field("API Key", 248, "已保存 · 点击修改", 264, muted=True)

    line(d, 36, 314, 344, 314, BORDER)

    txt(d, 36, 326, "烧法", ("ui", 11), FAINT)
    modes = [
        ("fresh", "每轮重置上下文"),
        ("echo", "保留全部历史"),
        ("stuff", "上轮内容复制 N 份"),
        ("fork", "复述全文再扩写"),
        ("pyramid", "整段历史 ×N 翻倍"),
    ]
    for i, (name, desc) in enumerate(modes):
        cy = 365 + i * 34
        selected = name == "pyramid"
        if selected:
            rr(d, (36, cy - 15, 344, cy + 15), 6, fill=RAISED)
        cx = 48
        if selected:
            d.ellipse([px(cx - 5), px(cy - 5), px(cx + 5), px(cy + 5)], fill=ACCENT)
            d.ellipse([px(cx - 2), px(cy - 2), px(cx + 2), px(cy + 2)], fill=RAISED)
        else:
            d.ellipse([px(cx - 5), px(cy - 5), px(cx + 5), px(cy + 5)], outline=BORDER_HI, width=px(1.2))
        txt(d, 62, cy, name, ("monob", 12), TEXT if selected else MUTED, "lm")
        txt(d, 344, cy, desc, ("ui", 11), MUTED if selected else FAINT, "rm")

    line(d, 36, 528, 344, 528, BORDER)

    txt(d, 36, 540, "参数", ("ui", 11), FAINT)

    def pair(l1, v1, l2, v2, y):
        txt(d, 36, y, l1, ("ui", 11), MUTED)
        rr(d, (36, y + 16, 182, y + 50), 6, fill=INPUT, outline=BORDER)
        txt(d, 46, y + 33, v1, (f_for(v1), 12), TEXT, "lm")
        txt(d, 198, y, l2, ("ui", 11), MUTED)
        rr(d, (198, y + 16, 344, y + 50), 6, fill=INPUT, outline=BORDER)
        txt(d, 208, y + 33, v2, (f_for(v2), 12), TEXT, "lm")

    pair("单轮 token", "2048", "放大倍数", "4", 562)
    pair("轮间隔 (s)", "0.5", "最大轮数", "不限", 620)

    field("预算 token", 680, "2,000,000", 696)
    field("prompt 上限", 738, "180,000", 754)

    line(d, 36, 802, 344, 802, BORDER)
    txt(d, 36, 824, "单价与温度", ("ui", 12), TEXT, "lm")
    txt(d, 330, 824, "展开", ("ui", 11), MUTED, "rm")
    tri_down(d, 340, 824, MUTED)

    txt(d, 36, 878, "单线程 · 轮间休眠", ("ui", 10), FAINT)
    txt(d, 36, 896, "不会产生并发洪峰", ("ui", 10), FAINT)

    # ===================== 中栏：指标带 =====================
    rr(d, (380, 84, 1180, 184), 10, fill=PANEL, outline=BORDER)

    metrics = [
        ("累计消耗", "970,420", 32, ACCENT),
        ("本轮", "271,200", 24, TEXT),
        ("速率 tok/s", "42.8k", 24, TEXT),
        ("预计花费", "$0.31", 24, WARN),
    ]
    for i, (label, value, size, color) in enumerate(metrics):
        x = 396 + i * 192
        txt(d, x, 100, label, ("ui", 11), MUTED)
        txt(d, x, 148, value, ("num", size), color, "lm")
        if i:
            line(d, x - 14, 104, x - 14, 164, BORDER)

    # ===================== 中栏：实时曲线 =====================
    rr(d, (380, 200, 1180, 720), 10, fill=PANEL, outline=BORDER)
    txt(d, 398, 226, "每轮 token 用量", ("uib", 13), TEXT, "lm")
    txt(d, 1162, 226, "线性刻度", ("ui", 11), FAINT, "rm")
    d.ellipse([px(1052 - 3), px(226 - 3), px(1052 + 3), px(226 + 3)], fill=ACCENT)
    txt(d, 1062, 226, "本轮总量", ("ui", 11), MUTED, "lm")

    x0, x1, y0, y1 = 462, 1150, 268, 642
    vals = [1940, 7820, 30960, 121400, 268900, 271200, 270800, 271050]
    vmax = 300000

    for k, v in enumerate([300000, 200000, 100000, 0]):
        yy = y1 - (v / vmax) * (y1 - y0)
        dashed_hline(d, x0, x1, yy, (30, 34, 42))
        lab = "0" if v == 0 else f"{v // 1000}k"
        txt(d, 444, yy, lab, ("mono", 10), FAINT, "rm")

    pts = []
    for i, v in enumerate(vals):
        xx = x0 + (x1 - x0) * i / (len(vals) - 1)
        yy = y1 - (v / vmax) * (y1 - y0)
        pts.append((xx, yy))

    # 面积填充（Alpha 渐变）
    mask = Image.new("L", img.size, 0)
    md = ImageDraw.Draw(mask)
    poly = [(px(x), px(y)) for x, y in pts] + [(px(pts[-1][0]), px(y1)), (px(pts[0][0]), px(y1))]
    md.polygon(poly, fill=255)

    grad = Image.new("L", img.size, 0)
    gp = grad.load()
    for yy in range(px(y0), px(y1) + 1):
        t = (yy - px(y0)) / max(1, px(y1) - px(y0))
        a = int(64 * (1 - t))
        for xx in range(px(x0), px(x1) + 1):
            gp[xx, yy] = a
    alpha = ImageChops.multiply(grad, mask)
    layer = Image.new("RGBA", img.size, ACCENT + (0,))
    layer.putalpha(alpha)
    img.alpha_composite(layer)
    d = ImageDraw.Draw(img)

    # 折线
    d.line([(px(x), px(y)) for x, y in pts], fill=ACCENT, width=px(2.4), joint="curve")

    for i, (xx, yy) in enumerate(pts):
        if i == 5:
            d.ellipse([px(xx - 6), px(yy - 6), px(xx + 6), px(yy + 6)], fill=BG)
            d.ellipse([px(xx - 4), px(yy - 4), px(xx + 4), px(yy + 4)], fill=ACCENT)
        else:
            d.ellipse([px(xx - 3), px(yy - 3), px(xx + 3), px(yy + 3)], fill=ACCENT)

    # x 轴刻度
    for i in range(len(vals)):
        xx = x0 + (x1 - x0) * i / (len(vals) - 1)
        txt(d, xx, y1 + 26, str(i + 1), ("mono", 10), FAINT, "mm")

    # tooltip（第 6 轮）
    tx, ty = pts[5]
    bx0, by0, bx1, by1 = tx - 216, ty - 92, tx - 16, ty - 18
    rr(d, (bx0, by0, bx1, by1), 7, fill=RAISED, outline=BORDER_HI)
    txt(d, bx0 + 12, by0 + 16, "第 6 轮", ("uib", 11), TEXT, "lm")
    txt(d, bx1 - 12, by0 + 16, "271,200", ("num", 12), ACCENT, "rm")
    txt(d, bx0 + 12, by0 + 42, "输入 269,152 / 输出 2,048", ("ui", 10), MUTED, "lm")
    txt(d, bx0 + 12, by0 + 61, "用时 2.1 s", ("ui", 10), FAINT, "lm")

    # ===================== 中栏：构成 =====================
    rr(d, (380, 736, 1180, 940), 10, fill=PANEL, outline=BORDER)
    txt(d, 398, 760, "输入 / 输出构成", ("uib", 13), TEXT, "lm")

    bar_x0, bar_x1, bar_y = 398, 1162, 790
    bar_w = bar_x1 - bar_x0
    split = bar_x0 + bar_w * 0.972
    rr(d, (bar_x0, bar_y, split, bar_y + 10), 5, fill=INBAR)
    rr(d, (split, bar_y, bar_x1, bar_y + 10), 5, fill=ACCENT)

    rows = [
        ("输入 tokens", "954,064", "98.3%"),
        ("输出 tokens", "16,356", "1.7%"),
        ("合计", "970,420", "100%"),
    ]
    ry = 834
    for i, (name, val, pct) in enumerate(rows):
        col = TEXT if i == 2 else MUTED
        txt(d, 398, ry, name, ("ui", 11), MUTED, "lm")
        txt(d, 1100, ry, pct, ("mono", 11), FAINT, "rm")
        txt(d, 1162, ry, val, ("mono", 12), col, "rm")
        if i < 2:
            line(d, 398, ry + 21, 1162, ry + 21, BORDER)
        ry += 42

    # ===================== 右栏：本轮 =====================
    rr(d, (1200, 84, 1580, 300), 10, fill=PANEL, outline=BORDER)
    txt(d, 1218, 108, "本轮", ("uib", 13), TEXT, "lm")
    txt(d, 1562, 108, "#06", ("mono", 12), MUTED, "rm")
    txt(d, 1218, 150, "271,200", ("num", 30), TEXT, "lm")
    txt(d, 1392, 160, "tokens", ("ui", 11), FAINT, "lm")

    cells = [
        ("输入", "269,152", "输出", "2,048"),
        ("用时", "2.1 s", "状态", "完成"),
    ]
    cy = 208
    for (l1, v1, l2, v2) in cells:
        txt(d, 1218, cy, l1, ("ui", 10), FAINT, "lm")
        txt(d, 1372, cy, v1, ("mono", 12), TEXT, "rm")
        txt(d, 1398, cy, l2, ("ui", 10), FAINT, "lm")
        txt(d, 1562, cy, v2, (f_for(v2), 12), GOOD if v2 == "完成" else TEXT, "rm")
        cy += 40

    # ===================== 右栏：最近轮次 =====================
    rr(d, (1200, 316, 1580, 560), 10, fill=PANEL, outline=BORDER)
    txt(d, 1218, 340, "最近轮次", ("uib", 13), TEXT, "lm")
    txt(d, 1218, 376, "轮次", ("ui", 10), FAINT, "lm")
    txt(d, 1480, 376, "tokens", ("ui", 10), FAINT, "rm")
    txt(d, 1562, 376, "用时", ("ui", 10), FAINT, "rm")
    line(d, 1218, 394, 1562, 394, BORDER)

    recent = [
        ("06", "271,200", "2.1s", True),
        ("05", "268,900", "2.0s", False),
        ("04", "121,400", "1.6s", False),
        ("03", "30,960", "0.9s", False),
        ("02", "7,820", "0.5s", False),
    ]
    ry = 414
    for i, (rnd, tok, sec, hi) in enumerate(recent):
        if hi:
            rr(d, (1210, ry - 13, 1570, ry + 13), 5, fill=RAISED)
        txt(d, 1224, ry, rnd, ("mono", 11), ACCENT if hi else MUTED, "lm")
        txt(d, 1480, ry, tok, ("mono", 12), TEXT, "rm")
        txt(d, 1562, ry, sec, ("mono", 11), MUTED, "rm")
        ry += 30

    # ===================== 右栏：事件日志 =====================
    rr(d, (1200, 576, 1580, 940), 10, fill=PANEL, outline=BORDER)
    txt(d, 1218, 602, "事件日志", ("uib", 13), TEXT, "lm")
    line(d, 1218, 628, 1562, 628, BORDER)

    logs = [
        ("14:32:07", "第 6 轮完成", "271,200 tok", GOOD),
        ("14:32:06", "上下文裁切", "180,000 上限", WARN),
        ("14:32:04", "第 5 轮完成", "268,900 tok", MUTED),
        ("14:32:02", "已连接", "deepseek-chat", MUTED),
        ("14:32:01", "开始", "pyramid ×4", MUTED),
        ("14:32:00", "读取配置", "预算 2,000,000", FAINT),
        ("14:31:59", "就绪", "", FAINT),
    ]
    ly = 652
    for ts, msg, val, col in logs:
        txt(d, 1218, ly, ts, ("mono", 10), FAINT, "lm")
        txt(d, 1286, ly, msg, ("ui", 11), col, "lm")
        if val:
            txt(d, 1562, ly, val, (f_for(val), 11), FAINT, "rm")
        ly += 32

    # ===================== 底部状态栏 =====================
    line(d, 20, 956, 1580, 956, BORDER)
    txt(d, 24, 978, "deepseek · deepseek-chat · pyramid ×4", ("ui", 11), MUTED, "lm")
    txt(d, 790, 978, "串行 · 在途请求 1", ("ui", 11), MUTED, "mm")

    txt(d, 1320, 978, "预算", ("ui", 11), FAINT, "rm")
    rr(d, (1330, 973, 1470, 981), 4, fill=(35, 39, 47))
    rr(d, (1330, 973, 1330 + int(140 * 0.485), 981), 4, fill=ACCENT)
    txt(d, 1482, 978, "48.5%", ("mono", 11), TEXT, "lm")

    out = img.convert("RGB").resize((W, H), Image.LANCZOS)
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ui-v2.png")
    out.save(path, "PNG", optimize=True)
    print("saved", path, out.size)


if __name__ == "__main__":
    main()
