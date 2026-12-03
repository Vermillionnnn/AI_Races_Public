"""读 tournament.json，按人数统计两两得分、名次、超时，拟合 Bradley–Terry（MM 迭代），写 tour_stats.json。EXTRA=1 时算 11 张图，写 tour_stats_all.json。"""
import json, math, itertools
d = json.load(open("temp/star-conquest/review/tournament.json"))
names = ["Sonnet", "Fable", "Carbon", "Astra", "Neon", "Sol", "Qwen", "DeepSeek", "Kimi", "Mistral", "Hy4", "Step"]
import os
MAPS = ["center-giant", "star-field", "ring", "face-off", "two-shores", "backyard", "pinwheel", "corridor"]
ALL = bool(os.environ.get("EXTRA"))     # EXTRA=1：连三张备选地图一起算，写 tour_stats_all.json
if ALL: MAPS += ["islands", "back-to-back", "barren"]
out = {}
for n in (2, 3, 4):
    S = {(a, b): 0.0 for a in names for b in names}; N = {(a, b): 0 for a in names for b in names}
    pmap = {(a, m): [0.0, 0] for a in names for m in MAPS}
    ranks = {a: [0] * (n + 1) for a in names}
    tos = {a: 0 for a in names}; bad = 0; ngames = 0; maxms = {a: 0 for a in names}
    for k, v in d.items():
        nn, order, m = k.split("|"); nn = int(nn)
        if nn != n or m not in MAPS: continue
        ngames += 1
        order = order.split(",")
        for i, a in enumerate(order):
            ranks[a][v["ranks"][i]] += 1
            tos[a] += v["timeouts"][i]; bad += v["status"][i] != "ok"
            maxms[a] = max(maxms[a], v["max_ms"][i])
            for j, b in enumerate(order):
                if i != j:
                    s = v["scores"][i][j]
                    S[a, b] += s; N[a, b] += 1
                    pmap[(a, m)][0] += s; pmap[(a, m)][1] += 1
    # Bradley–Terry，MM 迭代（Hunter 2004），得分可以是小数
    p = {x: 1.0 for x in names}
    for _ in range(5000):
        q = {}
        for a in names:
            W = sum(S[a, b] for b in names if b != a)
            D = sum(N[a, b] / (p[a] + p[b]) for b in names if b != a and N[a, b])
            q[a] = W / D
        g = math.exp(sum(math.log(v) for v in q.values()) / len(names))
        delta = max(abs(math.log(q[x] / g) - math.log(p[x])) for x in names)
        p = {x: q[x] / g for x in names}
        if delta < 1e-12: break
    th = {x: math.log(p[x]) for x in names}
    out[n] = {"bt": th, "avg": {a: sum(S[a, b] for b in names) / sum(N[a, b] for b in names) for a in names},
              "pmap": {a: {m: pmap[(a, m)][0] / pmap[(a, m)][1] for m in MAPS} for a in names},
              "pair": {a: {b: (S[a, b] / N[a, b] if N[a, b] else None) for b in names} for a in names},
              "ranks": ranks, "games": ngames, "timeouts": tos, "bad": bad, "maxms": maxms}
    order_ = sorted(names, key=lambda x: -th[x])
    print("==== %d 人：%d 局，超时 %s，判负 %d" % (n, ngames, {a: tos[a] for a in names if tos[a]}, bad))
    for a in order_:
        print("  %-7s BT %+.2f  平均 %.3f  名次 %s  最慢 %.1f ms" % (a, th[a], out[n]["avg"][a], ranks[a][1:], maxms[a]))
json.dump(out, open("temp/star-conquest/review/tour_stats%s.json" % ("_all" if ALL else ""), "w"), ensure_ascii=False)
