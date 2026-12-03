"""批量对局：同一组选手在一批地图上各打一局，统计名次和两两得分（真打赢 1、小胜 0.75、平 0.5）。

因为局面按各自视角发，座位不影响结果，每张图只打一局。

例（两人，30 张随机图）：
  python3 star-conquest/engine/bench.py --random 30 \
      temp/star-conquest/bin/sample "python3 star-conquest/engine/bots/idle.py"
例（正式地图）：
  python3 star-conquest/engine/bench.py --map star-conquest/maps/center-giant-2p.json "..." "..."

加 --judge temp/star-conquest/bin/judge 就改用 C++ 版裁判跑（结果和 Python 版相同）。
选手命令的个数就是人数；随机图按这个人数生成。示例选手要先编译，见 engine/README.md。
"""
import argparse
import json
import os
import subprocess
import sys
import tempfile
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "py"))
import engine  # noqa: E402
import genmap  # noqa: E402
from run_match import add_rule_args, rules_from  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bots", nargs="+")
    ap.add_argument("--map", action="append", default=[], dest="maps", help="地图文件，可以写多次")
    ap.add_argument("--random", type=int, default=0, help="再加几张随机图")
    ap.add_argument("--map-seed", type=int, default=0, help="随机图从这个种子开始编号")
    ap.add_argument("--seed", type=int, default=0,
                    help="对局种子从这个数开始，第 i 张图用 种子 + i；每局不同，兵力相同时的抽签才不会每局都偏向同一个座位")
    ap.add_argument("--judge", help="C++ 版裁判的可执行文件；不给就用 Python 版")
    ap.add_argument("--jobs", type=int, help="同时跑几局，默认 核数 ÷ 人数，保证每个选手独占一个核")
    add_rule_args(ap)
    args = ap.parse_args()
    n = len(args.bots)
    rules = rules_from(args)
    jobs = args.jobs or max(1, (os.cpu_count() or 1) // n)

    maps = [(p, engine.load_map(p), p) for p in args.maps]
    for i in range(args.random):
        s = args.map_seed + i
        maps.append(("random-%d" % s, engine.GameMap(genmap.generate(n, s)), None))
    for name, m, _ in maps:
        if m.n != n:
            sys.exit("%s 是 %d 人图，给了 %d 个选手" % (name, m.n, n))

    tmp = tempfile.mkdtemp()

    def run_cpp(name, path, seed):
        cmd = [args.judge, "--map", path, "--rules", args.rules or engine.DEFAULT_RULES_PATH,
               "--seed", str(seed), "--json"]
        for flag, value in (("--decay", args.decay), ("--k", args.decay_k),
                            ("--max-turns", args.max_turns), ("--turn-ms", args.turn_ms),
                            ("--growth", args.growth), ("--capacity", args.capacity)):
            if value is not None:
                cmd += [flag, str(value)]
        out = subprocess.run(cmd + args.bots, check=True, capture_output=True, text=True).stdout
        return json.loads(out)

    def run(indexed):
        i, (name, m, path) = indexed
        seed = args.seed + i
        if args.judge:
            if path is None:
                path = os.path.join(tmp, name + ".json")
                with open(path, "w", encoding="utf-8") as f:
                    json.dump(genmap.generate(n, int(name.split("-")[1])), f, ensure_ascii=False)
            return name, run_cpp(name, path, seed)
        return name, engine.play(m, rules, args.bots, seed=seed, record=False)["result"]

    tally = [Counter() for _ in range(n)]
    points = [0.0] * n          # 两两得分之和
    pairs = [0] * n             # 打了几对
    kinds = Counter()           # 每对的结果：真打赢 / 小胜 / 平
    worst = [0.0] * n
    problems = []
    with ThreadPoolExecutor(jobs) as ex:
        for name, res in ex.map(run, enumerate(maps)):
            for seat in range(n):
                tally[seat][res["ranks"][seat]] += 1
                for other in range(n):
                    if other != seat:
                        points[seat] += res["scores"][seat][other]
                        pairs[seat] += 1
                        if seat < other:
                            v = max(res["scores"][seat][other], res["scores"][other][seat])
                            kinds[{1.0: "真打赢", 0.75: "小胜", 0.5: "平"}[v]] += 1
                st = res["stats"][seat]
                worst[seat] = max(worst[seat], st["max_ms"])
                if st.get("timeouts") or st["invalid"] or st["unparsed"] or st["status"] != "ok":
                    problems.append("%s 座位%d %s" % (name, seat, st))
            print("%-24s 回合 %3d  名次 %s  产量 %s  兵力 %s" % (name, res["turns"], res["ranks"], res["production"], res["ships"]))
    print()
    for seat, cmd in enumerate(args.bots):
        dist = "  ".join("第%d名 %d" % (r, tally[seat][r]) for r in sorted(tally[seat]))
        print("%s\n    %s  平均得分 %.3f  最慢一回合 %.1f ms" % (cmd, dist, points[seat] / max(1, pairs[seat]), worst[seat]))
    print("各对结果：" + "  ".join("%s %d" % (k, kinds[k]) for k in ("真打赢", "小胜", "平")))
    if problems:
        print("\n超时、判负、无效指令或解析失败：")
        for p in problems:
            print("  " + p)


if __name__ == "__main__":
    main()
