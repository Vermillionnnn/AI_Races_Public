"""BT 分的标准误：① 模型（Fisher 信息，把每对每局当独立的伯努利）；② 按局重抽样的 bootstrap（同一局里的几对一起抽，保留局内相关）；③ 按地图重抽样（8 张图整张抽）。
用法：python3 star-conquest/tournament/bt_se.py [EXTRA=1 环境变量算 11 张图]"""
import json, os, sys
import numpy as np
ALL = bool(os.environ.get("EXTRA"))
MAPS = ["center-giant", "star-field", "ring", "face-off", "two-shores", "backyard", "pinwheel", "corridor"] + (["islands", "back-to-back", "barren"] if ALL else [])
names = ["Sonnet", "Fable", "Carbon", "Astra", "Neon", "Sol", "Qwen", "DeepSeek", "Kimi", "Mistral", "Hy4", "Step"]
idx = {a: i for i, a in enumerate(names)}; K = len(names)
d = json.load(open("temp/star-conquest/review/tournament.json"))
B = int(os.environ.get("B", "300")); rng = np.random.default_rng(1)

def fit(S, N, iters=3000):
    p = np.ones(K)
    for _ in range(iters):
        W = S.sum(1)
        D = (N / (p[:, None] + p[None, :])).sum(1)
        q = W / D; q /= np.exp(np.log(q).mean())
        if np.max(np.abs(np.log(q) - np.log(p))) < 1e-10: p = q; break
        p = q
    return np.log(p)

out = {}
for n in (2, 3, 4):
    games = []   # 每局：(地图, S 贡献, N 贡献) 用稀疏三元组
    for k, v in d.items():
        nn, order, m = k.split("|")
        if int(nn) != n or m not in MAPS: continue
        o = [idx[x] for x in order.split(",")]
        trip = [(o[i], o[j], v["scores"][i][j]) for i in range(n) for j in range(n) if i != j]
        games.append((MAPS.index(m), trip))
    G = len(games)
    Sg = np.zeros((G, K, K)); Ng = np.zeros((G, K, K))
    for g, (m, trip) in enumerate(games):
        for a, b, s in trip: Sg[g, a, b] += s; Ng[g, a, b] += 1
    S, N = Sg.sum(0), Ng.sum(0)
    th = fit(S, N)
    # ① Fisher：每对局数 = N[a,b]（每次相遇在 N 里只记一次，按 a 的视角）
    P = 1 / (1 + np.exp(th[None, :] - th[:, None]))
    W = N * P * (1 - P)                 # 对称
    L = np.diag(W.sum(1)) - W
    cov = np.linalg.pinv(L)
    se_f = np.sqrt(np.diag(cov))
    # ② 按局 bootstrap
    bs = []
    for _ in range(B):
        w = np.bincount(rng.integers(0, G, G), minlength=G).astype(float)
        bs.append(fit(np.tensordot(w, Sg, 1), np.tensordot(w, Ng, 1), 800))
    se_g = np.std(bs, 0, ddof=1)
    # ③ 按地图 bootstrap
    mid = np.array([m for m, _ in games]); Mn = len(MAPS)
    Sm = np.array([Sg[mid == m].sum(0) for m in range(Mn)]); Nm = np.array([Ng[mid == m].sum(0) for m in range(Mn)])
    bm = []
    for _ in range(B):
        w = np.bincount(rng.integers(0, Mn, Mn), minlength=Mn).astype(float)
        Sw, Nw = np.tensordot(w, Sm, 1), np.tensordot(w, Nm, 1)
        if (Sw.sum(1) == 0).any(): continue
        bm.append(fit(Sw, Nw, 800))
    se_m = np.std(bm, 0, ddof=1)
    order = np.argsort(-th)
    print("==== %d 人：%d 局" % (n, G))
    print("  %-9s %6s %8s %8s %8s" % ("", "BT", "模型SE", "按局SE", "按图SE"))
    for i in order: print("  %-9s %+6.2f %8.3f %8.3f %8.3f" % (names[i], th[i], se_f[i], se_g[i], se_m[i]))
    bm = np.array(bm); bgm = np.array(bs)
    adj = ["%s>%s %.0f%%/%.0f%%" % (names[order[r]], names[order[r + 1]], 100 * np.mean(bgm[:, order[r]] > bgm[:, order[r + 1]]),
                                    100 * np.mean(bm[:, order[r]] > bm[:, order[r + 1]])) for r in range(K - 1)]
    print("  相邻两名先后保持的比例（按局 / 按图）：" + "，".join(adj))
    out[n] = {names[i]: {"bt": th[i], "se_model": se_f[i], "se_game": se_g[i], "se_map": se_m[i],
                         "p_game": {names[j]: float(np.mean(bgm[:, i] > bgm[:, j])) for j in range(K) if j != i},
                         "p_map": {names[j]: float(np.mean(bm[:, i] > bm[:, j])) for j in range(K) if j != i}} for i in range(K)}
json.dump(out, open("temp/star-conquest/review/bt_se%s.json" % ("_all" if ALL else ""), "w"), ensure_ascii=False, indent=1)
