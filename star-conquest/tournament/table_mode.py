"""按 tour_stats.json、bt_se.json 画分图得分表（2/3/4 人各一张）和三种人数的汇总表，写到 temp/star-conquest/deliver/。
先跑 tour_stats.py、bt_se.py。EXTRA=1 时用 11 张图的统计，文件名带 -all。"""
import json, os
ALL = bool(os.environ.get("EXTRA"))     # EXTRA=1：11 张图（加三张备选），文件名带 -all
SUF = "-all" if ALL else ""
st = {int(k): v for k, v in json.load(open("temp/star-conquest/review/tour_stats%s.json" % ("_all" if ALL else ""))).items()}
full = {"Sonnet": "Claude Sonnet 5.5", "Fable": "Claude Fable 5.2", "Astra": "GPT-6.2 Astra", "Carbon": "Gemini 4 Carbon",
        "Neon": "Gemini 4 Neon", "Sol": "GPT-6.2 Sol", "Qwen": "Qwen4 Max", "DeepSeek": "DeepSeek V4.1 Flash", "Kimi": "Kimi K3.1 Pro", "Mistral": "Mistral Large 4", "Hy4": "Hy4", "Step": "Step 5"}
effort = {"Sonnet": "Max", "Fable": "Extra High", "Astra": "Extra High", "Carbon": "High", "Neon": "Extra High", "Sol": "Max", "Qwen": "Extra High", "DeepSeek": "Max", "Kimi": "Max", "Mistral": "High", "Hy4": "High", "Step": "Default"}
maps = [("center-giant", "中路巨星", True), ("star-field", "满天星", True), ("ring", "星环", True), ("face-off", "贴脸", False),
        ("two-shores", "隔海", False), ("backyard", "后院富矿", False), ("pinwheel", "风车", False), ("corridor", "长廊", False)]
if ALL: maps += [("islands", "中岛", None), ("back-to-back", "背靠背", None), ("barren", "荒原", None)]
CN = {2: "两人", 3: "三人", 4: "四人"}
CNUM = {6: "六", 7: "七", 8: "八", 9: "九", 10: "十", 11: "十一", 12: "十二"}
# 分割线：相邻两名在 bootstrap（bt_se.py）里先后保持 ≥ 95% 才画线；按局、按图都 ≥ 95% 画实线，只有按局 ≥ 95% 画虚线
SE = {int(k): v for k, v in json.load(open("temp/star-conquest/review/bt_se%s.json" % ("_all" if ALL else ""))).items()}
def sep_rows(n, order, ncol):
    """返回 {插在第几行前: 线型}"""
    out = {}
    for r in range(len(order) - 1):
        a, b = order[r], order[r + 1]
        pg, pm = SE[n][a]["p_game"][b], SE[n][a]["p_map"][b]
        if pg >= 0.95: out[r + 1] = "solid" if pm >= 0.95 else "dashed"
    return out
def sep_row(kind, ncol):
    return '<tr class="sep %s"><td colspan="%d"></td></tr>' % (kind, ncol)
def color(v):
    if v >= 0.5:
        t = (v - .5) / .5; c = (235 - 189 * t, 238 - 78 * t, 242 - 152 * t)
    else:
        t = (.5 - v) / .5; c = (235 - 21 * t, 238 - 158 * t, 242 - 162 * t)
    return "rgb(%d,%d,%d)" % c, ("#fff" if abs(v - .5) > .33 else "#1d2230")
def cell(v, cls="v"):
    bg, fg = color(v)
    return '<td class="%s" style="background:%s;color:%s">%.2f</td>' % (cls, bg, fg, v)
CSS = """<style>
:root{--bg:#f6f7f9;--fg:#1d2230;--mut:#6b7385;--line:#dfe3ea;--pub:#2f6fdc}
body{margin:0;background:var(--bg);font-family:"Noto Sans SC","WenQuanYi Zen Hei",sans-serif;color:var(--fg)}
.wrap{padding:48px 56px} h1{font-size:34px;margin:0 0 6px} .sub{color:var(--mut);font-size:18px;margin-bottom:26px}
table{border-collapse:separate;border-spacing:4px;font-size:20px}
th{font-weight:600;padding:10px 8px;font-size:19px;text-align:center;border-radius:8px}
th small{display:block;font-size:13px;font-weight:500;margin-top:3px;letter-spacing:1px}
th.pub{background:#e3ecfb;color:var(--pub);border:2px solid var(--pub)} th.pub small{color:var(--pub)}
th.hid{background:#eceef2;color:#40485a} th.hid small{color:var(--mut)}
th.grp{background:none;color:var(--mut);font-size:15px}
td{padding:12px 10px;text-align:center;border-radius:8px} td.v{min-width:74px;font-variant-numeric:tabular-nums;font-weight:600}
td.sum{outline:2px solid #c9ced8} td.tot{outline:2px solid #1d2230}
td.rk{color:var(--mut);font-size:22px;width:30px} td.nm{text-align:left;padding-right:18px;white-space:nowrap}
td.nm span{display:block;color:var(--mut);font-size:14px;margin-top:2px} td.bt{font-weight:700;font-variant-numeric:tabular-nums;min-width:70px}
.note{color:var(--mut);font-size:15px;margin-top:22px;line-height:1.7}
.key{display:inline-block;width:14px;height:14px;border-radius:3px;vertical-align:-2px;margin:0 4px 0 10px}
</style>"""
css = CSS[CSS.index("<style>"):CSS.index("</style>")] + "tr.sep td{padding:0;height:0;border-radius:0}tr.sep.solid td{border-top:3px solid #1d2230}tr.sep.dashed td{border-top:2px dashed #8a93a6}th.ext{background:#f6efe2;color:#8a5a12;border:2px dashed #c89a4a}th.ext small{color:#8a5a12}</style>"
def page(title, sub, table, note):
    return ('<!doctype html><html lang="zh"><head><meta charset="utf-8"><title>%s</title>%s</head><body><div class="wrap">'
            '<h1>%s</h1><div class="sub">%s</div>%s<div class="note">%s</div></div></body></html>') % (title, css, title, sub, table, note)
for n, s in st.items():
    order = sorted(s["bt"], key=lambda a: -s["bt"][a])
    rows = []
    for i, a in enumerate(order, 1):
        vals = [s["pmap"][a][m] for m, _, _ in maps]
        pub, hid = sum(vals[:3]) / 3, sum(vals[3:8]) / 5
        if ALL: pub, hid = sum(vals[:8]) / 8, sum(vals[8:]) / 3
        rk = s["ranks"][a][1:]; tot = sum(rk)
        first = "第一 %d%%" % round(100 * rk[0] / tot)
        rows.append('<tr><td class="rk">%d</td><td class="nm"><b>%s</b><span>%s · %s</span></td>%s%s%s%s<td class="bt">%+.2f</td></tr>' % (
            i, full[a], effort[a], first, "".join(cell(v) for v in vals), cell(pub, "v sum"), cell(hid, "v sum"),
            cell(s["avg"][a], "v sum tot"), s["bt"][a]))
    ncol = 2 + len(maps) + 4
    for pos, kind in sorted(sep_rows(n, order, ncol).items(), reverse=True):
        rows.insert(pos, sep_row(kind, ncol))
    head = "".join('<th class="%s">%s<small>%s</small></th>' % ({True: "pub", False: "hid", None: "ext"}[p], cn, {True: "公开", False: "隐藏", None: "备选"}[p]) for _, cn, p in maps)
    g1, g2, g3 = ("正式 8 张", "备选 3 张", "11 张合计") if ALL else ("公开 3 张", "隐藏 5 张", "8 张合计")
    table = ('<table><tr><th class="grp"></th><th class="grp">选手 · 思考强度 · 拿第一</th>%s<th class="grp">%s</th>'
             '<th class="grp">%s</th><th class="grp">%s</th><th class="grp">BT 分</th></tr>%s</table>') % (head, g1, g2, g3, "".join(rows))
    K = 11 if ALL else 8
    from math import comb
    NP = len(s["bt"])
    detail = {2: "%d 对 × %d 张图 = %d 局（座次无关）" % (comb(NP, 2), K, comb(NP, 2) * K), 3: "%d 组 × 2 种座次 × %d 张图 = %d 局" % (comb(NP, 3), K, comb(NP, 3) * 2 * K),
              4: "%d 组 × 6 种座次 × %d 张图 = %d 局" % (comb(NP, 4), K, comb(NP, 4) * 6 * K)}[n]
    html = page("星球争夺 round-1 · %s家%s局%s" % (CNUM[NP], CN[n], "（加三张备选地图）" if ALL else ""),
                "每格是该选手在这张图上所有对局里的平均两两得分；真打赢 1、小胜 0.75、平 0.5、小负 0.25、被打出局 0",
                table, ("蓝框表头是选手包里公开的 3 张图，虚线框是 2026-11-30 加的 3 张备选地图（round-1 正式排名不算）。" if ALL else "蓝框表头是选手包里公开的 3 张图。") + ("%s，%s家同场，无超时、无判负。BT 分是 Bradley–Terry 对数几率（用全部两两得分拟合），%s家平均为 0。"
                "<br>分割线：相邻两名在重抽样 300 次里先后保持 ≥ 95%% 才画线。实线：按局、按地图重抽样都 ≥ 95%%；虚线：只有按局 ≥ 95%%（换一批同类地图就不一定）。没画线的几家分不开。"
                "<br>颜色：0（全输）红 → 0.5 灰 → 1（全胜）绿" % (detail, CNUM[NP], CNUM[NP])))
    open("temp/star-conquest/deliver/table-%dp%s.html" % (n, SUF), "w").write(html)
# 汇总
names = sorted(st[2]["bt"], key=lambda a: -(st[2]["bt"][a] + st[3]["bt"][a] + st[4]["bt"][a]))
rows = []
for a in names:
    cells = ""
    for n in (2, 3, 4):
        rk = sorted(st[n]["bt"], key=lambda x: -st[n]["bt"][x]).index(a) + 1
        cells += cell(st[n]["avg"][a]) + '<td class="bt">%+.2f<span style="color:#6b7385;font-weight:400"> · 第 %d</span></td>' % (st[n]["bt"][a], rk)
    rows.append('<tr><td class="nm"><b>%s</b><span>%s</span></td>%s</tr>' % (full[a], effort[a], cells))
table = ('<table><tr><th class="grp">选手</th>' + "".join('<th class="hid" colspan="2">%s局<small>平均得分 · BT 分 · 名次</small></th>' % CN[n] for n in (2, 3, 4))
         + "</tr>%s</table>") % "".join(rows)
open("temp/star-conquest/deliver/table-summary%s.html" % SUF, "w").write(page(
    "星球争夺 round-1 · 三种人数排名" + ("（加三张备选地图）" if ALL else ""),
    "%s家同场对打，%s，每张图分量相同；两人 %d 局、三人 %d 局、四人 %d 局" % (CNUM[NP], "11 张图（正式 8 + 备选 3）" if ALL else "8 张正式地图（公开 3 + 隐藏 5）", comb(NP, 2) * K, comb(NP, 3) * 2 * K, comb(NP, 4) * 6 * K),
    table, "按三种人数 BT 分之和排序。BT 分%s家平均为 0。" % CNUM[NP]))
