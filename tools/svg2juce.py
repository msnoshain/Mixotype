#!/usr/bin/env python3
"""SVG -> JUCE Path 转译工具（Mixotype 图标交付约定，UiDesign.md §7）。

把扁平化的 SVG path 数据转译为 JUCE `Path` 调用代码，供图标从素材
（src/Assets/svg_icon/）转译入库时使用——见 UiDesign.md §7.5 的 Path 构造表。

用法（Python 3，无第三方依赖）：
    python tools/svg2juce.py icon.svg [more.svg ...]

输出：每个输入文件一段 JUCE Path 构建语句（`p.startNewSubPath` /
`lineTo` / `cubicTo` / `quadraticTo` / `addCentredArc` / `closeSubPath`），
坐标为源 SVG 的 24×24 画布值。把输出嵌入目标 Path 构建函数（如
UiHelpers::trackTypePath），注意变量名按现场改名（脚本统一用 p）。

支持的路径命令：M/L/H/V/C/S/Q/T/A/Z（绝对与相对）。
转译约定：
  - arc（A/a）经 SVG 圆心参数化（F.6.5）转为 `addCentredArc`，角度按
    JUCE 约定（0 = 12 点钟、顺时针为正；from < to 即顺时针扫掠），
    跨 0/2π 的角度用 > 2π 的 to 值表达（JUCE 原生支持）。
  - Tabler 风格 SVG 自带的 viewBox 矩形（stroke="none"）会被跳过——
    只转译实际内容路径。
  - 描边宽度由人工按 2/24 × 目标尺寸换算（PathStrokeType 圆头圆角）。
"""

import re
import sys
import math


def fmt(v):
    r = round(v, 3)
    if r == int(r):
        return f"{int(r)}.0f"
    return f"{r}f"


def parse_args(tokens, i, n):
    args = []
    while len(args) < n and i < len(tokens) and tokens[i] not in CMDS:
        args.append(float(tokens[i]))
        i += 1
    if len(args) != n:
        raise ValueError(f"expected {n} args")
    return args, i


CMDS = set("MmLlHhVvCcSsQqTtAaZz")


def convert(d):
    tokens = re.findall(r"[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?", d)
    i = 0
    x = y = 0.0          # current point
    sx = sy = 0.0        # subpath start
    last_cmd = None
    ctrl = None          # last control point (for S/T reflection)
    at_subpath_start = False
    lines = []

    def rel_cmd(c):
        return c.islower()

    def rel_pts(args):
        # relative args come as (x,y) coordinate pairs; each coordinate adds
        # the matching current coordinate (x for even indices, y for odd)
        if last_cmd in ("h", "H", "v", "V"):
            base = (x if last_cmd in ("h", "H") else y,)
        else:
            base = (x, y)
        return [base[i % len(base)] + a if rel else a for i, a in enumerate(args)]

    while i < len(tokens):
        tok = tokens[i]
        if tok in CMDS:
            cmd = tok
            i += 1
        else:
            cmd = last_cmd if last_cmd else None
            if cmd is None:
                raise ValueError("leading numbers without command")
            if cmd in "Mm":
                cmd = "L" if cmd == "M" else "l"  # implicit lineto after moveto
        last_cmd = cmd
        rel = rel_cmd(cmd)
        c = cmd.upper()

        if c == "M":
            args, i = parse_args(tokens, i, 2)
            pts = rel_pts(args)
            lines.append(f"p.startNewSubPath ({fmt(pts[0])}, {fmt(pts[1])});")
            x, y, sx, sy = pts[0], pts[1], pts[0], pts[1]
            ctrl = None
            at_subpath_start = True
            while i < len(tokens) and tokens[i] not in CMDS:
                args, i = parse_args(tokens, i, 2)
                pts = rel_pts(args)
                lines.append(f"p.lineTo ({fmt(pts[0])}, {fmt(pts[1])});")
                x, y = pts
                at_subpath_start = False
        elif c == "L":
            args, i = parse_args(tokens, i, 2)
            pts = rel_pts(args)
            lines.append(f"p.lineTo ({fmt(pts[0])}, {fmt(pts[1])});")
            x, y = pts
            ctrl = None
            at_subpath_start = False
        elif c == "H":
            args, i = parse_args(tokens, i, 1)
            pts = rel_pts(args)
            lines.append(f"p.lineTo ({fmt(pts[0])}, {fmt(y)});")
            x = pts[0]
            ctrl = None
            at_subpath_start = False
        elif c == "V":
            args, i = parse_args(tokens, i, 1)
            pts = rel_pts(args)
            lines.append(f"p.lineTo ({fmt(x)}, {fmt(pts[0])});")
            y = pts[0]
            ctrl = None
            at_subpath_start = False
        elif c == "C":
            args, i = parse_args(tokens, i, 6)
            pts = rel_pts(args)
            lines.append(f"p.cubicTo ({fmt(pts[0])}, {fmt(pts[1])}, {fmt(pts[2])}, "
                         f"{fmt(pts[3])}, {fmt(pts[4])}, {fmt(pts[5])});")
            x, y = pts[4], pts[5]
            ctrl = (pts[2], pts[3])
            at_subpath_start = False
        elif c == "S":
            args, i = parse_args(tokens, i, 4)
            pts = rel_pts(args)
            if ctrl is None:
                c1 = (x, y)
            else:
                c1 = (2 * x - ctrl[0], 2 * y - ctrl[1])
            lines.append(f"p.cubicTo ({fmt(c1[0])}, {fmt(c1[1])}, {fmt(pts[0])}, "
                         f"{fmt(pts[1])}, {fmt(pts[2])}, {fmt(pts[3])});")
            x, y = pts[2], pts[3]
            ctrl = (pts[0], pts[1])
            at_subpath_start = False
        elif c == "Q":
            args, i = parse_args(tokens, i, 4)
            pts = rel_pts(args)
            lines.append(f"p.quadraticTo ({fmt(pts[0])}, {fmt(pts[1])}, {fmt(pts[2])}, {fmt(pts[3])});")
            x, y = pts[2], pts[3]
            ctrl = (pts[0], pts[1])
            at_subpath_start = False
        elif c == "T":
            args, i = parse_args(tokens, i, 2)
            pts = rel_pts(args)
            if ctrl is None:
                c1 = (x, y)
            else:
                c1 = (2 * x - ctrl[0], 2 * y - ctrl[1])
            lines.append(f"p.quadraticTo ({fmt(c1[0])}, {fmt(c1[1])}, {fmt(pts[0])}, {fmt(pts[1])});")
            x, y = pts
            ctrl = c1
            at_subpath_start = False
        elif c == "A":
            # rx ry x-rot large-arc sweep x y
            args, i = parse_args(tokens, i, 7)
            rx, ry, phi_deg, laf, sf = args[0], args[1], args[2], args[3], args[4]
            ex = x + args[5] if rel else args[5]
            ey = y + args[6] if rel else args[6]
            x1, y1, x2, y2 = x, y, ex, ey
            if rx == 0 or ry == 0 or (x1 == x2 and y1 == y2):
                lines.append(f"p.lineTo ({fmt(x2)}, {fmt(y2)});")
                x, y = x2, y2
                ctrl = None
                at_subpath_start = False
                continue
            phi = math.radians(phi_deg)
            rx, ry = abs(rx), abs(ry)
            dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
            x1p = math.cos(phi) * dx + math.sin(phi) * dy
            y1p = -math.sin(phi) * dx + math.cos(phi) * dy
            lam = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry)
            if lam > 1:
                s = math.sqrt(lam)
                rx, ry = rx * s, ry * s
            sign = 1 if laf != sf else -1
            num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p
            den = rx * rx * y1p * y1p + ry * ry * x1p * x1p
            coef = sign * math.sqrt(max(0.0, num / den))
            cxp = coef * (rx * y1p / ry)
            cyp = coef * (-ry * x1p / rx)
            cx = math.cos(phi) * cxp - math.sin(phi) * cyp + (x1 + x2) / 2
            cy = math.sin(phi) * cxp + math.cos(phi) * cyp + (y1 + y2) / 2
            # angles in JUCE convention: 0 = 12 o'clock, clockwise positive
            def jangle(px, py):
                return math.atan2(px - cx, cy - py)

            a1 = jangle(x1, y1)
            a2 = jangle(x2, y2)
            if sf == 1:  # clockwise
                sweep = (a2 - a1) % (2 * math.pi)
                if sweep == 0:
                    sweep = 2 * math.pi
                a2 = a1 + sweep
            else:        # counter-clockwise
                sweep = (a1 - a2) % (2 * math.pi)
                if sweep == 0:
                    sweep = 2 * math.pi
                a2 = a1 - sweep
            new_sub = "true" if at_subpath_start else "false"
            lines.append(f"p.addCentredArc ({fmt(cx)}, {fmt(cy)}, {fmt(rx)}, {fmt(ry)}, "
                         f"{fmt(phi)}, {fmt(a1)}, {fmt(a2)}, {new_sub});")
            x, y = x2, y2
            ctrl = None
            at_subpath_start = False
        elif c == "Z":
            lines.append("p.closeSubPath ();")
            x, y = sx, sy
            ctrl = None
            at_subpath_start = True
    return lines


def convert_file(path):
    svg = open(path, encoding="utf-8").read()
    # Tabler icons carry a viewBox rect (stroke="none") as their first path;
    # skip it - only the stroked content paths translate to icon geometry.
    ds = [m.group(1) for m in re.finditer(r'<path\b[^>]*\bd="([^"]*)"[^>]*/?>', svg)
          if 'stroke="none"' not in m.group(0)]
    out = []
    for d in ds:
        out.extend(convert(d))
    return out


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        sys.exit(1)
    for path in sys.argv[1:]:
        print(f"// === {path.split('/')[-1]} ===")
        for line in convert_file(path):
            print("        " + line)
        print()
