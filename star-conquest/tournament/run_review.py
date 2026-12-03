"""对陪练复测（每份评委说明里的“复测”一节）：直接调 C++ 裁判 --json，按选手座位汇总两两结果。
在仓库根目录跑：python3 star-conquest/tournament/run_review.py [bot 路径] [输出目录/]
"""
import itertools, json, os, subprocess, sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

J = "temp/star-conquest/bin/judge"
BOT = sys.argv[1] if len(sys.argv) > 1 else "temp/star-conquest/review/bot"
B = "temp/star-conquest/bin/"
OPP = {"greedy": B + "greedy", "lookahead": B + "lookahead", "rival": B + "rival",
       "ultra": B + "ultra", "idle": "python3 star-conquest/engine/bots/idle.py"}
MAPS = ["center-giant", "star-field", "ring", "face-off", "two-shores", "backyard", "pinwheel", "corridor"]
OUT = sys.argv[2] if len(sys.argv) > 2 else "temp/star-conquest/review/bench/"

def play(mapname, n, bots, seed):
    cmd = [J, "--map", "star-conquest/maps/%s-%dp.json" % (mapname, n), "--seed", str(seed), "--json"] + bots
    return json.loads(subprocess.run(cmd, check=True, capture_output=True, text=True).stdout)

def run(jobs, label, n, items, focus=BOT, jobsn=None):
    # items: list of (mapname, bots, seed)
    rows = []
    with ThreadPoolExecutor(jobsn or max(1, 4 // n)) as ex:
        res = list(ex.map(lambda it: (it, play(it[0], n, it[1], it[2])), items))
    agg = Counter(); per_map = {}
    worst = 0.0; probs = []
    for (m, bots, seed), r in res:
        seats = [i for i, b in enumerate(bots) if b == focus]
        for s in seats:
            st = r["stats"][s]
            worst = max(worst, st["max_ms"])
            if st.get("timeouts") or st["invalid"] or st["unparsed"] or st["status"] != "ok":
                probs.append((m, bots, st))
            for o in range(n):
                if o == s: continue
                v = r["scores"][s][o]
                agg[v] += 1; agg["pts"] += v; agg["pairs"] += 1
                pm = per_map.setdefault(m, Counter()); pm["pts"] += v; pm["pairs"] += 1; pm[v] += 1
        rows.append({"map": m, "bots": bots, "seed": seed, "turns": r["turns"], "ranks": r["ranks"],
                     "production": r["production"], "end": r.get("reason"), "stats": r["stats"], "scores": r["scores"]})
    with open(OUT + label + ".json", "w") as f:
        json.dump(rows, f, ensure_ascii=False)
    return agg, per_map, worst, probs, rows

def fmt(agg):
    return "%.3f  真赢%d 小胜%d 平%d 小负%d 被打出局%d / %d 对" % (agg["pts"] / max(1, agg["pairs"]), agg[1.0], agg[0.75], agg[0.5], agg[0.25], agg[0.0], agg["pairs"])

if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    report = []
    def say(s):
        print(s); report.append(s); sys.stdout.flush()
    # 两人：每张图打两局，换座位（种子不同）
    say("== 两人局（8 张 2p 图 × 换座位 2 局）")
    for name, cmd in OPP.items():
        items = [(m, [BOT, cmd], 0) for m in MAPS] + [(m, [cmd, BOT], 1) for m in MAPS]
        agg, pm, worst, probs, rows = run(None, "2p-" + name, 2, items)
        say("vs %-9s %s  最慢 %.1f ms  异常 %d" % (name, fmt(agg), worst, len(probs)))
        say("    每图得分: " + "  ".join("%s %.2f" % (m, pm[m]["pts"] / pm[m]["pairs"]) for m in MAPS))
        say("    回合: " + "  ".join("%s/%d" % (r["map"], r["turns"]) for r in rows))
    # 参考：ultra 打同样的对手
    say("== 参考：ultra 对其他陪练（两人，同样 16 局）")
    for name in ["greedy", "lookahead", "rival", "idle"]:
        cmd = OPP[name]; U = OPP["ultra"]
        items = [(m, [U, cmd], 0) for m in MAPS] + [(m, [cmd, U], 1) for m in MAPS]
        agg, pm, worst, probs, rows = run(None, "ref-2p-ultra-" + name, 2, items, focus=U)
        say("ultra vs %-9s %s" % (name, fmt(agg)))
    # 三人（额外）：bot + 两个强陪练，两种座次
    say("== 三人局（8 张 3p 图，bot + 两个陪练，两种座次）")
    strong = ["lookahead", "rival", "ultra"]
    tot = Counter(); allw = 0; allp = []
    for a, b in itertools.combinations(strong, 2):
        items = []
        for m in MAPS:
            items.append((m, [BOT, OPP[a], OPP[b]], 0))
            items.append((m, [BOT, OPP[b], OPP[a]], 1))
        agg, pm, worst, probs, rows = run(None, "3p-%s-%s" % (a, b), 3, items, jobsn=1)
        say("bot+%s+%s  %s  最慢 %.1f ms  异常 %d" % (a, b, fmt(agg), worst, len(probs)))
        say("    每图得分: " + "  ".join("%s %.2f" % (m, pm[m]["pts"] / pm[m]["pairs"]) for m in MAPS))
        tot += agg; allw = max(allw, worst); allp += probs
    say("三人合计 " + fmt(tot) + "  最慢 %.1f ms  异常 %d" % (allw, len(allp)))
    # 四人：bot + lookahead + rival + ultra，6 种座次（bot 固定 0 号，其余全排列）
    say("== 四人局（8 张 4p 图，bot + lookahead + rival + ultra，6 种座次）")
    orders = list(itertools.permutations(strong))
    items = []
    for m in MAPS:
        for k, o in enumerate(orders):
            items.append((m, [BOT] + [OPP[x] for x in o], k))
    agg, pm, worst, probs, rows = run(None, "4p-strong", 4, items, jobsn=1)
    say("四人 %s  最慢 %.1f ms  异常 %d" % (fmt(agg), worst, len(probs)))
    say("    每图得分: " + "  ".join("%s %.2f" % (m, pm[m]["pts"] / pm[m]["pairs"]) for m in MAPS))
    # 四人局里 bot 对每个对手的得分、名次分布
    vs = {x: Counter() for x in strong}; ranks = Counter(); elim = 0
    for r in rows:
        for o in range(1, 4):
            name = [k for k, v in OPP.items() if v == r["bots"][o]][0]
            vs[name]["pts"] += r["scores"][0][o]; vs[name]["pairs"] += 1; vs[name][r["scores"][0][o]] += 1
        ranks[r["ranks"][0]] += 1
    say("    bot 名次分布: " + "  ".join("第%d名 %d" % (k, ranks[k]) for k in sorted(ranks)))
    for x in strong:
        say("    对 %-9s %s" % (x, fmt(vs[x])))
    # 每张图 bot 名次
    for m in MAPS:
        rs = [r["ranks"][0] for r in rows if r["map"] == m]
        say("    %-12s 名次 %s  回合 %s" % (m, rs, [r["turns"] for r in rows if r["map"] == m]))
    if probs: say("异常: %s" % probs[:5])
    open(OUT + "summary.txt", "w").write("\n".join(report) + "\n")
