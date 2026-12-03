"""引擎自测：python3 -m unittest discover -s star-conquest/engine

会把示例选手 bots/sample.cpp 和 C++ 版裁判 cpp/judge.cpp 编译到临时目录，
对拍两版裁判；没有 g++ 时跳过用到它们的测试。"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "py"))
import engine  # noqa: E402
import genmap  # noqa: E402

RULES = engine.load_rules()
MAP = os.path.join(HERE, "..", "maps", "center-giant-2p.json")
IDLE = "%s %s" % (sys.executable, os.path.join(HERE, "bots", "idle.py"))
FUZZ = "%s %s" % (sys.executable, os.path.join(HERE, "bots", "fuzz.py"))
_BUILT = {}


def build(name, src):
    if name not in _BUILT:
        if not shutil.which("g++"):
            raise unittest.SkipTest("没有 g++")
        exe = os.path.join(tempfile.mkdtemp(), name)
        subprocess.run(["g++", "-O2", "-std=c++17", "-o", exe, os.path.join(HERE, src)], check=True)
        _BUILT[name] = exe
    return _BUILT[name]


def sample_cmd():
    return build("sample", "bots/sample.cpp")


TINY = {"players": 2, "center": {"x": 0, "y": 0, "growth": 2, "ships": 5},
        "sector": [{"x": -10, "y": 0, "growth": 1, "ships": 50, "home": True}]}


def tiny_map():
    """两人图：母星在 (-10,0) 和 (10,0)，中心一颗中立星，守军 5。"""
    return engine.GameMap(TINY)


class Decay(unittest.TestCase):
    def test_linear(self):
        r = dict(RULES, decay="linear", decay_k=10)
        self.assertEqual(engine.arrive_ships(100, 1, 10, r), 90)
        self.assertEqual(engine.arrive_ships(10, 3, 10, r), 7)      # 浮点会算成 6.999…
        self.assertEqual(engine.arrive_ships(100, 3, 40, r), 0)     # 超出射程

    def test_exp(self):
        r = dict(RULES, decay="exp", decay_k=10)
        self.assertEqual(engine.arrive_ships(100, 1, 10, r), 90)     # 0.99^10 = 0.904
        self.assertGreater(engine.arrive_ships(100, 3, 40, r), 0)

    def test_logistic_growth(self):
        r = dict(RULES, growth="logistic", capacity=40)           # 产量 5 的星上限 200
        self.assertEqual(engine.grow(100, 5, r), 5)                # 一半上限时最快，等于产量
        self.assertEqual(engine.grow(0, 5, r), 1)                  # 空星至少长 1
        self.assertEqual(engine.grow(190, 5, r), 0 + 1)            # 4·5·190·10/40000 = 0.95 → 至少 1
        self.assertEqual(engine.grow(200, 5, r), 0)                # 到上限不长
        self.assertEqual(engine.grow(500, 5, r), 0)                # 超过上限也不掉
        self.assertEqual(engine.grow(7, 5, dict(RULES, growth="linear")), 5)

    def test_flight_turns(self):
        self.assertEqual([engine.flight_turns(3, d) for d in (1, 3, 4, 10)], [1, 1, 2, 4])


class Combat(unittest.TestCase):
    def setUp(self):
        self.m = tiny_map()
        self.g = engine.Game(self.m, dict(RULES, decay_k=0), seed=1)
        self.c = 0  # 中心星
        self.h = [self.m.gid(0, 0), self.m.gid(1, 0)]

    def send_both(self, a, b):
        g = self.g
        g.step([[(self.h[0], self.c, a, 1)], [(self.h[1], self.c, b, 1)]])
        while g.fleets:
            g.step([[], []])

    def test_capture(self):
        self.send_both(20, 1)                # 20 : 1 : 守军 5，最多减第二多：20 − 5 = 15
        self.assertEqual((self.g.owner[self.c], self.g.ships[self.c]), (1, 15))

    def test_attackers_tie_random(self):
        self.send_both(12, 12)               # 12 : 12 : 5，进攻方并列，随机给一家，守军 0
        self.assertIn(self.g.owner[self.c], (1, 2))

    def test_owner_in_tie_keeps(self):
        g = self.g
        g.ships[self.c] = 12                 # 中立守军 12，进攻 12：原主在并列里，留给中立
        g.step([[(self.h[0], self.c, 12, 1)], []])
        while g.fleets:
            g.step([[], []])
        self.assertEqual((g.owner[self.c], g.ships[self.c]), (0, 0))

    def test_invalid_orders(self):
        ev = self.g.step([[(self.h[1], self.c, 1, 1), (self.h[0], self.c, 999, 1),
                           (self.h[0], self.c, 1, 7)], []])
        whys = [e["why"] for e in ev if e["type"] == "invalid"]
        self.assertEqual(whys, ["出发星不归你", "出发星上的兵不够", "没有这档速度"])


class Symmetry(unittest.TestCase):
    """同一个程序坐不同座位，收到的输入要逐字相同，直到出现兵力相同的随机结算。"""

    def check(self, gmap, turns=200):
        g0 = engine.Game(gmap, RULES, seed=3)
        self.assertEqual(len({g0.init_text(s) for s in range(gmap.n)}), 1)
        state = {}

        def observer(game):
            # 出现过随机并列之后各座位的局面本来就会不同，不再检查
            if state.get("stop") or game.rng.draws:
                state["stop"] = True
                return
            texts = {game.turn_text(s) for s in range(gmap.n)}
            self.assertEqual(len(texts), 1, "第 %d 回合各座位看到的局面不同" % game.turn)

        rep = engine.play(gmap, dict(RULES, max_turns=turns), [sample_cmd()] * gmap.n,
                          seed=3, observer=observer)
        self.assertTrue(all(st["status"] == "ok" for st in rep["result"]["stats"]), rep["result"]["stats"])

    def test_center_giant(self):
        self.check(engine.load_map(MAP))

    def test_random_maps(self):
        for n in (2, 3, 4):
            for seed in range(5):
                m = engine.GameMap(genmap.generate(n, seed))
                for i in range(m.N):
                    for j in range(m.N):
                        self.assertEqual(m.dist[i][j], m.dist[j][i])
                self.check(m, turns=60)


class Process(unittest.TestCase):
    def write_bot(self, body):
        f = tempfile.NamedTemporaryFile("w", suffix=".py", delete=False)
        f.write(body)
        f.close()
        self.addCleanup(os.unlink, f.name)
        return "%s %s" % (sys.executable, f.name)

    def test_timeout_passes_and_late_output_dropped(self):
        # 第 3 回合睡过头：这回合空过，不判负；晚到的那条指令（派 999 个兵，本身也不合法）必须丢掉，
        # 不能算到下一回合头上
        slow = self.write_bot(
            "import sys,time\n"
            "t=0\n"
            "for line in sys.stdin:\n"
            "    if line.strip()=='go':\n"
            "        t+=1\n"
            "        if t==3: time.sleep(0.3); print('1 0 999 1')\n"
            "        print('go', flush=True)\n")
        rules = dict(RULES, max_turns=20, turn_ms=100)
        for judge in ("py", "cpp"):
            res = self.run_both(judge, tiny_map(), rules, [slow, IDLE])
            st = res["stats"][0]
            self.assertEqual(st["status"], "ok", judge)
            self.assertGreaterEqual(st["timeouts"], 1, judge)
            self.assertLess(st["timeouts"], 20, judge)
            self.assertEqual((st["invalid"], st["unparsed"]), (0, 0), judge)

    def test_timeouts_add_up_to_forfeit(self):
        slow = self.write_bot(
            "import sys,time\n"
            "for line in sys.stdin:\n"
            "    if line.strip()=='go':\n"
            "        time.sleep(0.15); print('go', flush=True)\n")
        rules = dict(RULES, max_turns=50, turn_ms=50, init_ms=0, max_timeouts=3)
        for judge in ("py", "cpp"):
            res = self.run_both(judge, tiny_map(), rules, [slow, IDLE])
            st = res["stats"][0]
            self.assertEqual((st["status"], st["timeouts"], res["reason"], res["ranks"]),
                             ("timeout", 3, "forfeit", [2, 1]), judge)

    def run_both(self, judge, gmap_obj, rules, cmds):
        if judge == "py":
            return engine.play(gmap_obj, rules, cmds)["result"]
        exe = build("judge", "cpp/judge.cpp")
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d)
        mp, rp = os.path.join(d, "m.json"), os.path.join(d, "r.json")
        with open(mp, "w") as f:
            json.dump(TINY, f)
        with open(rp, "w") as f:
            json.dump(rules, f)
        out = subprocess.run([exe, "--map", mp, "--rules", rp, "--json"] + cmds, check=True,
                             capture_output=True, text=True).stdout
        return json.loads(out)

    def test_crash_forfeits(self):
        crash = self.write_bot("import sys\nsys.exit(1)\n")
        rep = engine.play(tiny_map(), dict(RULES, max_turns=3), [crash, IDLE])
        self.assertEqual(rep["result"]["stats"][0]["status"], "exited")
        self.assertEqual(rep["result"]["ranks"], [2, 1])

    def test_pair_scores(self):
        m = engine.GameMap(genmap.generate(3, 0))
        g = engine.Game(m, RULES)
        homes = [m.gid(s, m.home_b) for s in range(3)]
        g.alive[2], g.elim_turn[2] = False, 5          # 座位 2 出局：另两人对它都是真打赢
        extra = g.owner.index(0)
        g.owner[extra] = 1                             # 座位 0 多占一颗中立星，产量更高：对座位 1 是小胜
        self.assertGreater(g.production(0), g.production(1))
        s = g.pair_scores()
        self.assertEqual((s[0][2], s[2][0], s[1][2]), (1.0, 0.0, 1.0))
        self.assertEqual((s[0][1], s[1][0]), (0.75, 0.25))
        g.owner[extra] = 0                             # 产量相同：平局（兵力不算）
        g.ships[homes[0]] += 1000
        self.assertEqual(g.pair_scores()[0][1], 0.5)

    def test_forfeit_ranks_below_eliminated(self):
        g = engine.Game(engine.GameMap(genmap.generate(3, 0)), RULES)
        g.alive[1], g.elim_turn[1] = False, 5
        g.turn = 9
        g.forfeit(2, "timeout")
        self.assertEqual(g.ranks(), [1, 2, 3])


class CppJudge(unittest.TestCase):
    """C++ 版裁判和 Python 版逐局对拍：每回合局面、指令、事件和最终结果都要相同。"""

    def compare(self, map_path, cmds, rules, seed):
        judge = build("judge", "cpp/judge.cpp")
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d)
        out = os.path.join(d, "c.json")
        subprocess.run([judge, "--map", map_path, "--rules", os.path.join(HERE, "rules.json"),
                        "--seed", str(seed), "--decay", rules["decay"], "--k", str(rules["decay_k"]),
                        "--max-turns", str(rules["max_turns"]), "--growth", rules.get("growth", "linear"),
                        "--capacity", str(rules.get("capacity", 0)), "--out", out, "--json"] + cmds,
                       check=True, capture_output=True)
        with open(out, encoding="utf-8") as f:
            c = json.load(f)
        p = json.loads(json.dumps(engine.play(engine.load_map(map_path), rules, cmds, seed=seed)))
        for key in ("planets", "final"):
            self.assertEqual(c[key], p[key], key)
        for tc, tp in zip(c["turns"], p["turns"]):
            self.assertEqual(tc, tp, "第 %d 回合" % tp["t"])
        self.assertEqual(len(c["turns"]), len(p["turns"]))
        strip = [{k: v for k, v in st.items() if k != "max_ms"} for st in c["result"]["stats"]]
        self.assertEqual({**c["result"], "stats": strip},
                         {**p["result"], "stats": [{k: v for k, v in st.items() if k != "max_ms"}
                                                   for st in p["result"]["stats"]]})
        return c

    def test_center_giant(self):
        self.compare(MAP, [sample_cmd(), FUZZ], RULES, 0)

    def test_random_maps(self):
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d)
        events = set()
        for n in (2, 3, 4):
            for seed in range(3):
                path = os.path.join(d, "m%d_%d.json" % (n, seed))
                with open(path, "w", encoding="utf-8") as f:
                    json.dump(genmap.generate(n, seed), f, ensure_ascii=False)
                cmds = ([sample_cmd(), FUZZ, FUZZ, sample_cmd()])[:n]
                rules = dict(RULES, max_turns=120, decay="exp" if seed % 2 else "linear", decay_k=5 + 5 * seed,
                             growth="logistic" if (n + seed) % 2 else "linear", capacity=10 + 15 * seed)
                c = self.compare(path, cmds, rules, seed)
                events |= {e["type"] for t in c["turns"] for e in t["events"]}
        # 对拍要覆盖到这些情况才算数
        self.assertLessEqual({"invalid", "battle", "tie_random"}, events)

    def test_forfeit(self):
        crash = os.path.join(tempfile.mkdtemp(), "crash.py")
        with open(crash, "w") as f:
            f.write("import sys\nfor i, line in enumerate(sys.stdin):\n"
                    "    if line.strip() == 'go':\n        sys.exit(0) if i > 400 else print('go', flush=True)\n")
        self.compare(MAP, ["%s %s" % (sys.executable, crash), sample_cmd()], dict(RULES, max_turns=60), 0)


if __name__ == "__main__":
    unittest.main()
