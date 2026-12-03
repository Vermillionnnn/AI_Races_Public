"""统计选手的速度选择：每个程序在一批对局里，各档速度派出的兵力和指令数，按目标类型（自己的星 / 中立 / 对手）和距离分。"""
import itertools, json, os, subprocess, sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, "star-conquest/engine/py"); import engine
B = "temp/star-conquest/bin"; R = "temp/star-conquest/review"
BOTS = {"sonnet": R + "/bot", "carbon": R + "/carbon", "lookahead": B + "/lookahead", "rival": B + "/rival", "ultra": B + "/ultra"}
MAPS = sorted(f for f in os.listdir("star-conquest/maps") if f.endswith("-2p.json"))
out = "temp/star-conquest/review/speeds"; os.makedirs(out, exist_ok=True)
jobs = [(m, a, b) for m in MAPS for a, b in itertools.combinations(BOTS, 2)]
def run(j):
    m, a, b = j
    p = "%s/%s-%s-%s.json" % (out, m[:-5], a, b)
    if not os.path.exists(p):
        subprocess.run([B + "/judge", "--map", "star-conquest/maps/" + m, "--out", p, "--json", BOTS[a], BOTS[b]], check=True, capture_output=True)
    return m, (a, b), json.load(open(p))
st = defaultdict(lambda: defaultdict(lambda: [0, 0, 0]))   # bot -> (kind, speed) -> [ships, orders, dist*ships]
with ThreadPoolExecutor(2) as ex:
    for m, names, rep in ex.map(run, jobs):
        gm = engine.load_map("star-conquest/maps/" + m)
        for t in rep["turns"]:
            for seat, orders in enumerate(t["orders"]):
                for s, d, c, v in orders:
                    if not (0 <= s < gm.N and 0 <= d < gm.N) or t["owner"][s] != seat + 1:
                        continue
                    o = t["owner"][d]
                    kind = "己方" if o == seat + 1 else ("中立" if o == 0 else "对手")
                    dist = gm.dist[s][d]
                    for k in (kind, "全部"):
                        x = st[names[seat]][(k, v)]
                        x[0] += c; x[1] += 1; x[2] += dist * c
for bot in BOTS:
    print("==", bot)
    for kind in ("全部", "己方", "中立", "对手"):
        tot = sum(st[bot][(kind, v)][0] for v in (1, 2, 3)) or 1
        cnt = sum(st[bot][(kind, v)][1] for v in (1, 2, 3))
        parts = []
        for v in (1, 2, 3):
            sh, n, ds = st[bot][(kind, v)]
            parts.append("%d档 %3.0f%%（%5d 条，平均距离 %4.1f）" % (v, 100 * sh / tot, n, ds / sh if sh else 0))
        print("  %-3s 兵力 %7d、指令 %5d： %s" % (kind, tot, cnt, "  ".join(parts)))
