"""生成正式地图：每张图一份扇区描述，转出 2、3、4 人三个版本。

每颗星用极坐标写在座位 0 的扇区里：
  r：离中心多远（两人图的尺度；三人、四人图按 SCALE 放大，免得扇区变窄后挤在一起）；
  f：在扇区里偏哪边，0 是扇区中线（母星一般在这），±1 是扇区边界，正数往逆时针方向；
     |f| > 1 就伸进了相邻扇区，用来做手性（顺、逆时针不对称）的布局；
  g：产量；s：开局守军。
座位 0 的扇区中线朝左（180°）。引擎按旋转对称转出其余扇区。

THEMES 是 round-1 用的 8 张正式图；EXTRA 是之后加的备选图（2026-11-30），round-1 没用，生成方式一样。

用法（在仓库根目录）：
  python3 star-conquest/maps/make_maps.py            # 写出 maps/*-2p.json、*-3p.json、*-4p.json
  python3 star-conquest/maps/make_maps.py --check    # 只检查、打印每张图的距离统计，不写文件
"""
import argparse
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "engine", "py"))
import engine  # noqa: E402

HOME = {"g": 5, "s": 100}
SCALE = {2: 1.0, 3: 1.15, 4: 1.3}
MIN_GAP = 4.0       # 任意两颗星（含转出来的）至少隔这么远，回放页面里才不挤


def P(r, f, g, s):
    return {"r": r, "f": f, "g": g, "s": s}


# 中路巨星原来是手写的直角坐标两人图（坐标保持原样；中心星 2026-11-29 从产量 7、守军 80 加大到 10、100），三人、四人版从它换算
CENTER_GIANT_2P = [
    (-18, -3, 5, 100, True), (-14, -9, 2, 8, False), (-15, 4, 2, 8, False), (-22, 5, 1, 3, False),
    (-24, -8, 1, 2, False), (-10, 0, 3, 20, False), (-6, -12, 3, 25, False), (-4, 9, 2, 15, False),
]


def polar_of(x, y):
    a = math.degrees(math.atan2(y, x)) % 360
    return math.hypot(x, y), (a - 180) / 90


THEMES = {
    "center-giant": {
        "name": "中路巨星",
        "note": "中间一颗产量 10、守军 100 的大星，离各家母星都是 19 左右；母星周围是几颗小星，往中间各有一颗产量 3 的中星。考什么时候抢中路。",
        "center": {"g": 10, "s": 100},
        "home": polar_of(-18, -3),
        "planets": [P(*polar_of(x, y), g, s) for x, y, g, s, home in CENTER_GIANT_2P if not home],
    },
    "star-field": {
        "name": "满天星",
        "note": "没有大星，满地产量 1–2 的小星，守军都很少。考扩张速度和兵力怎么分。",
        "home": (20, 0),
        "planets": [
            P(13, 0.15, 1, 3), P(12, -0.35, 2, 6), P(17, 0.45, 1, 2), P(17, -0.6, 1, 3),
            P(22, 0.5, 2, 5), P(23, -0.4, 1, 2), P(27, 0.12, 2, 6), P(7, 0.3, 1, 4),
            P(6, -0.55, 2, 7), P(27, -0.75, 1, 3), P(15, 0.82, 2, 6), P(9, -0.9, 1, 4),
        ],
    },
    "face-off": {
        "name": "贴脸",
        "note": "母星离得很近（两人图相距 18），中间一颗产量 4 的星，周围的星不多。考开局的攻守。",
        "center": {"g": 4, "s": 30},
        "home": (9, 0),
        "planets": [
            P(14, 0.38, 2, 6), P(14, -0.38, 2, 6), P(19, 0, 3, 12), P(18, 0.75, 1, 3),
            P(18, -0.75, 1, 3), P(6, 0.82, 3, 20),
        ],
    },
    "two-shores": {
        "name": "隔海",
        "note": "各家的星都聚在自己那一侧，中间一大片空。两岸最近也隔着十七八格，快档飞过去剩不下多少兵。考远距离运兵。",
        "scale": {2: 1.0, 3: 1.2, 4: 1.45},
        "home": (21, 0),
        "planets": [
            P(16.5, 0.3, 2, 6), P(16.5, -0.3, 2, 6), P(25, 0.42, 3, 14), P(25, -0.42, 3, 14),
            P(20, 0.66, 2, 8), P(20, -0.66, 2, 8), P(28, 0, 4, 30), P(14.5, 0, 1, 3),
        ],
    },
    "backyard": {
        "name": "后院富矿",
        "note": "母星身后有两颗产量 6 的大星，但守军 90；往前是几颗便宜的小星。考先投资打大星还是先抢地盘。",
        "home": (15, 0),
        "planets": [
            P(25, 0.28, 6, 90), P(25, -0.28, 6, 90), P(9, 0.42, 1, 2), P(9, -0.42, 1, 2),
            P(14, 0.75, 2, 5), P(14, -0.75, 2, 5), P(4, 0.0, 2, 6),
        ],
    },
    "pinwheel": {
        "name": "风车",
        "note": "每家伸出一条弯向中心的星链，越靠中心的星越大越贵，链尾伸到逆时针方向邻居的地盘里。顺、逆时针两边的邻居不对等。",
        "home": (22, 0),
        "planets": [
            P(17, 0.3, 2, 6), P(13, 0.6, 3, 10), P(9.5, 0.9, 3, 14), P(6, 1.2, 4, 24),
            P(26, -0.45, 1, 3), P(19, -0.55, 2, 8),
        ],
    },
    "ring": {
        "name": "星环",
        "note": "星都排在一个环上，中心是空的。和邻居之间夹着一颗产量 4 的星；环上只能沿两个方向打。",
        "home": (18, 0),
        "planets": [
            P(18, 0.25, 2, 6), P(18, -0.25, 2, 6), P(18, 0.5, 3, 12), P(18, -0.5, 3, 12),
            P(18, 1.0, 4, 25), P(9, 0.45, 1, 4),
        ],
    },
    "corridor": {
        "name": "长廊",
        "note": "从母星到中心是一串星，越往中心越大，中心一颗产量 6、守军 60；两侧只有几颗小星。只有一条正面战线。",
        "center": {"g": 6, "s": 60},
        "home": (24, 0),
        "planets": [
            P(19, 0, 2, 6), P(14, 0, 3, 12), P(9, 0, 3, 16), P(25, 0.5, 1, 3),
            P(25, -0.5, 1, 3), P(17, 0.48, 1, 4), P(17, -0.48, 1, 4),
        ],
    },
}


# 备选地图（2026-11-30 加，round-1 没用）
EXTRA = {
    "islands": {
        "name": "中岛",
        "note": "母星在最外圈，家门口只有几颗产量 1–2 的小星；值钱的星都挤在中间一片岛上（中心产量 6，周围产量 3–4）。家里养不活，必须出远门抢岛。",
        "center": {"g": 6, "s": 50},
        "home": (26, 0),
        "planets": [
            P(29, 0.4, 1, 3), P(29, -0.4, 1, 3), P(21, 0.5, 2, 6),
            P(11, 0.0, 4, 25), P(7, 0.6, 3, 15), P(7, -0.6, 3, 15),
        ],
    },
    "back-to-back": {
        "name": "背靠背",
        "note": "反过来的地图：母星都挤在中心附近，彼此只隔十来格；资源在外圈，越往外越大越贵。出门扩张就是把后背亮给邻居。",
        "home": (5, 0),
        "planets": [
            P(11, 0.45, 1, 3), P(11, -0.45, 1, 3), P(16, 0.2, 2, 8), P(16, -0.2, 2, 8),
            P(22, 0.6, 3, 15), P(22, -0.6, 3, 15), P(28, 0.0, 5, 40),
        ],
    },
    "barren": {
        "name": "荒原",
        "note": "星少，而且个个都贵：中立星的守军是产量的十几倍，打下来要十几回合才回本。对手的星反倒可能是最便宜的目标。",
        "center": {"g": 6, "s": 90},
        "home": (18, 0),
        "planets": [
            P(11, 0.45, 2, 25), P(11, -0.45, 2, 25), P(20, 0.55, 3, 40), P(20, -0.55, 3, 40),
            P(26, 0.0, 3, 45),
        ],
    },
}


def to_xy(r, f, n, sc):
    a = math.pi + f * math.pi / n
    return round(r * sc * math.cos(a), 1), round(r * sc * math.sin(a), 1)


def build(key, n):
    t = THEMES.get(key) or EXTRA[key]
    if key == "center-giant" and n == 2:   # 原来手写的两人图原样保留
        sector = [{"x": x, "y": y, "growth": g, "ships": s, **({"home": True} if h else {})}
                  for x, y, g, s, h in CENTER_GIANT_2P]
    else:
        sc = t.get("scale", SCALE)[n]
        hr, hf = t["home"]
        hx, hy = to_xy(hr, hf, n, sc)
        sector = [{"x": hx, "y": hy, "growth": HOME["g"], "ships": HOME["s"], "home": True}]
        for p in t["planets"]:
            x, y = to_xy(p["r"], p["f"], n, sc)
            sector.append({"x": x, "y": y, "growth": p["g"], "ships": p["s"]})
    d = {"name": "%s（%d 人）" % (t["name"], n), "players": n, "note": t["note"]}
    if "center" in t:
        d["center"] = {"x": 0, "y": 0, "growth": t["center"]["g"], "ships": t["center"]["s"]}
    d["sector"] = sector
    return d


def stats(d):
    m = engine.GameMap(d)
    pts = [m.coords(i) for i in range(m.N)]
    gap = min(math.hypot(pts[i][0] - pts[j][0], pts[i][1] - pts[j][1])
              for i in range(m.N) for j in range(i + 1, m.N))
    homes = [m.gid(s, m.home_b) for s in range(m.n)]
    h0 = homes[0]
    near = sorted(m.dist[h0][j] for j in range(m.N) if j != h0)[:3]
    hh = sorted(m.dist[h0][h] for h in homes[1:])
    g_sector = sum(p["growth"] for p in d["sector"])
    return {"N": m.N, "gap": gap, "home_home": hh, "near3": near,
            "growth_per_seat": g_sector, "center": d.get("center", {}).get("growth", 0)}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = False
    for key in list(THEMES) + list(EXTRA):
        for n in (2, 3, 4):
            d = build(key, n)
            st = stats(d)
            flag = "" if st["gap"] >= MIN_GAP else "  ← 太挤"
            bad |= bool(flag)
            print("%-13s %d人  星 %2d  最近两星 %4.1f  母星到对手母星 %-10s  母星最近三颗 %-10s  每家产量 %2d  中心 %d%s" % (
                key, n, st["N"], st["gap"], st["home_home"], st["near3"], st["growth_per_seat"], st["center"], flag))
            if not args.check:
                with open(os.path.join(HERE, "%s-%dp.json" % (key, n)), "w", encoding="utf-8") as f:
                    json.dump(d, f, ensure_ascii=False, indent=1)
                    f.write("\n")
    if bad:
        sys.exit("有地图太挤，调一下坐标")


if __name__ == "__main__":
    main()
