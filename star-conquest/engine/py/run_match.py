"""跑一局，写录像。

例：
  python3 star-conquest/engine/py/run_match.py --map star-conquest/maps/center-giant-2p.json \
      --out temp/star-conquest/replay.json \
      temp/star-conquest/bin/sample "python3 star-conquest/engine/bots/idle.py"

示例选手要先编译，见 engine/README.md。选手命令按座位顺序写，个数要和地图人数一致。规则参数默认读 engine/rules.json，可以用 --decay、--k 等临时覆盖。
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engine  # noqa: E402


def add_rule_args(ap):
    ap.add_argument("--rules", help="规则文件，默认 engine/rules.json")
    ap.add_argument("--decay", choices=["linear", "exp"])
    ap.add_argument("--k", type=int, dest="decay_k", help="损耗系数，千分之几")
    ap.add_argument("--max-turns", type=int, dest="max_turns")
    ap.add_argument("--turn-ms", type=int, dest="turn_ms")
    ap.add_argument("--growth", choices=["linear", "logistic"])
    ap.add_argument("--capacity", type=int, help="logistic 增长的上限倍数：上限 = 倍数 × 产量")


def rules_from(args):
    return engine.load_rules(args.rules, decay=args.decay, decay_k=args.decay_k,
                             max_turns=args.max_turns, turn_ms=args.turn_ms,
                             growth=args.growth, capacity=args.capacity)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bots", nargs="+", help="各座位的启动命令")
    ap.add_argument("--map", required=True)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--out", help="录像 JSON 写到哪")
    ap.add_argument("--log-dir", help="各选手的 stderr 存到这个目录")
    add_rule_args(ap)
    args = ap.parse_args()

    if args.log_dir:
        os.makedirs(args.log_dir, exist_ok=True)
    replay = engine.play(engine.load_map(args.map), rules_from(args), args.bots,
                         seed=args.seed, log_dir=args.log_dir, record=bool(args.out))
    if args.out:
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        with open(args.out, "w", encoding="utf-8") as f:
            json.dump(replay, f, ensure_ascii=False, separators=(",", ":"))
    res = replay["result"]
    print("回合 %d，结束原因 %s" % (res["turns"], res["reason"]))
    for seat, cmd in enumerate(args.bots):
        st = res["stats"][seat]
        print("  座位 %d  名次 %d  兵力 %5d  超时 %d  无效指令 %d  解析失败 %d  最慢 %.1f ms  %s  %s" % (
            seat, res["ranks"][seat], res["ships"][seat], st["timeouts"], st["invalid"],
            st["unparsed"], st["max_ms"], st["status"], cmd))


if __name__ == "__main__":
    main()
