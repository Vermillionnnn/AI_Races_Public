"""三张备选地图上七家选手试打（2026-11-30，maps/README 里那张表；正式赛制的跑法见 tournament.py 的 EXTRA=1）：两人全部 21 对，三人、四人每组一种座次。录像统计后删掉。"""
import itertools, json, os, statistics, subprocess
from concurrent.futures import ThreadPoolExecutor
R = "temp/star-conquest/review/"; J = "temp/star-conquest/bin/judge"; OUT = "temp/star-conquest/extramaps/"
os.makedirs(OUT, exist_ok=True)
PL = {"Sonnet": R + "bot", "Fable": R + "fable", "Carbon": R + "carbon", "Astra": R + "astra", "Neon": R + "neon", "Sol": R + "sol", "Qwen": R + "qwen"}
MAPS = ["islands", "back-to-back", "barren"]
jobs = [(m, n, g) for m in MAPS for n in (2, 3, 4) for g in itertools.combinations(PL, n)]
def run(j):
    m, n, g = j
    path = OUT + "%s-%dp-%s.json" % (m, n, "-".join(g))
    if not os.path.exists(path + ".sum"):
        res = json.loads(subprocess.run([J, "--map", "star-conquest/maps/%s-%dp.json" % (m, n), "--out", path, "--json"] + [PL[x] for x in g], check=True, capture_output=True, text=True).stdout)
        r = json.load(open(path)); os.unlink(path)
        sent = {1: 0, 2: 0, 3: 0}
        for t in r["turns"]:
            for o in t["orders"]:
                for s, d, c, v in o: sent[v] += c
        fc = next((t["t"] for t in r["turns"] for e in t["events"] if e["type"] == "battle" and e["owner_before"] > 0 and e["owner_after"] not in (0, e["owner_before"])), None)
        json.dump({"turns": res["turns"], "reason": res["reason"], "ranks": res["ranks"], "scores": res["scores"], "timeouts": [x["timeouts"] for x in res["stats"]], "status": [x["status"] for x in res["stats"]], "sent": sent, "fc": fc}, open(path + ".sum", "w"))
    return j, json.load(open(path + ".sum"))
with ThreadPoolExecutor(2) as ex:
    res = list(ex.map(run, jobs))
json.dump([[list(j[:2]) + [list(j[2])], v] for j, v in res], open(OUT + "all.json", "w"))
print(len(res))
