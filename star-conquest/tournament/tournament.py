"""round-1 选手同场对打（正式赛制），加人时只跑含新选手的组合：
两人：每两家在每张图上一局（局面按各自视角发，座次无关）；
三人：每三家一组 × 2 种座次 × 每张图；
四人：每四家一组 × 6 种座次 × 每张图。
座次 = 相对顺序：组里第一个人固定 0 号位，其余全排列。逐局结果缓存在 temp/star-conquest/review/tournament.json（键是“人数|座次|地图”），
已经有的局不重跑。EXTRA=1 时连三张备选地图一起跑。先跑 build.sh 编译。
用法（仓库根目录）：python3 star-conquest/tournament/tournament.py [人数 ...]
"""
import itertools, json, math, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
B = "temp/star-conquest/bin/judge"; R = "temp/star-conquest/review/"
PL = {"Sonnet": R + "bot", "Fable": R + "fable", "Carbon": R + "carbon", "Astra": R + "astra", "Neon": R + "neon", "Sol": R + "sol", "Qwen": R + "qwen", "DeepSeek": R + "deepseek", "Kimi": R + "kimi", "Mistral": R + "mistral", "Hy4": R + "hy4", "Step": R + "step"}
MAPS = ["center-giant", "star-field", "ring", "face-off", "two-shores", "backyard", "pinwheel", "corridor"]
if os.environ.get("EXTRA"): MAPS += ["islands", "back-to-back", "barren"]   # 备选地图（2026-11-30）
CACHE = R + "tournament.json"
done = json.load(open(CACHE)) if os.path.exists(CACHE) else {}
modes = [int(x) for x in sys.argv[1:]] or [2, 3, 4]
jobs = []
for n in modes:
    for group in itertools.combinations(PL, n):
        orders = [group] if n == 2 else [(group[0],) + p for p in itertools.permutations(group[1:])]
        for order in orders:
            for m in MAPS:
                jobs.append((n, order, m))
key = lambda j: "%d|%s|%s" % (j[0], ",".join(j[1]), j[2])
todo = [j for j in jobs if key(j) not in done]
def run(j):
    n, order, m = j
    r = json.loads(subprocess.run([B, "--map", "star-conquest/maps/%s-%dp.json" % (m, n), "--json"] + [PL[p] for p in order],
                                  check=True, capture_output=True, text=True).stdout)
    return key(j), {"ranks": r["ranks"], "scores": r["scores"], "turns": r["turns"], "reason": r["reason"],
                    "timeouts": [s["timeouts"] for s in r["stats"]], "status": [s["status"] for s in r["stats"]],
                    "max_ms": [s["max_ms"] for s in r["stats"]]}
def save():   # 先写临时文件再改名，读的人不会读到写了一半的缓存
    json.dump(done, open(CACHE + ".tmp", "w")); os.replace(CACHE + ".tmp", CACHE)
print("待跑 %d 局" % len(todo), flush=True)
with ThreadPoolExecutor(2) as ex:
    for i, (k, v) in enumerate(ex.map(run, todo), 1):
        done[k] = v
        if i % 50 == 0:
            save(); print(i, flush=True)
save()
