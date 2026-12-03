"""统计 extramaps.py 的结果（maps/README 里备选地图那张表）。"""
import json, statistics, math, collections
A = json.load(open("temp/star-conquest/extramaps/all.json"))
names = ["Sonnet", "Fable", "Carbon", "Astra", "Neon", "Sol", "Qwen"]
CN = {"islands": "中岛", "back-to-back": "背靠背", "barren": "荒原"}
for m in CN:
    for n in (2, 3, 4):
        G = [(g, v) for (mm, nn, g), v in A if mm == m and nn == n]
        turns = [v["turns"] for g, v in G]
        pairs = true = 0; S = collections.Counter(); C = collections.Counter()
        for g, v in G:
            for i in range(n):
                for j in range(i + 1, n):
                    pairs += 1; true += v["scores"][i][j] == 1 or v["scores"][j][i] == 1
            for i, a in enumerate(g):
                for j in range(n):
                    if j != i: S[a] += v["scores"][i][j]; C[a] += 1
        sent = collections.Counter()
        for g, v in G:
            for k, c in v["sent"].items(): sent[k] += c
        tot = sum(sent.values())
        fcs = [v["fc"] for g, v in G if v["fc"]]
        to = sum(sum(v["timeouts"]) for g, v in G); bad = sum(x != "ok" for g, v in G for x in v["status"])
        rank = sorted(names, key=lambda a: -S[a] / C[a])
        print("%s %d人 %3d局 中位回合 %3d 打满%2d局 真打赢对 %3d/%3d 速度 %s 首次夺对手星 %s 超时%d 判负%d" % (
            CN[m], n, len(G), statistics.median(turns), sum(t >= 300 for t in turns), true, pairs,
            "/".join("%d" % round(100 * sent[k] / tot) for k in ("1", "2", "3")), statistics.median(fcs) if fcs else "-", to, bad))
        print("    " + "  ".join("%s %.2f" % (a, S[a] / C[a]) for a in rank))
