"""星球争夺比赛：引擎原型。

规则和通讯协议以 ../../rules/接口.md 为准，这里是它的参考实现。只用标准库。

- GameMap：读地图文件，按旋转对称展开所有星球，算距离表，给出每个座位视角下的编号。
- Game：纯规则，不碰进程。step() 结算一回合。
- Bot / play()：起选手进程，按协议收发，限时，写录像。
"""

import collections
import json
import math
import os
import queue
import re
import shlex
import subprocess
import threading
import time
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_RULES_PATH = os.path.join(HERE, "..", "rules.json")


def load_rules(path=None, **override):
    with open(path or DEFAULT_RULES_PATH, encoding="utf-8") as f:
        rules = json.load(f)
    for key, value in override.items():
        if value is not None:
            rules[key] = value
    return rules


# ---------------------------------------------------------------- 损耗

def arrive_ships(sent, speed, dist, rules):
    """出发 sent 个兵、速度 speed、距离 dist，到达时剩几个。"""
    k = rules["decay_k"]  # 每单位"速度×距离"损耗千分之 k
    x = speed * dist
    if rules["decay"] == "linear":
        keep = max(0, 1000 - k * x)
        return sent * keep // 1000
    if rules["decay"] == "exp":
        # 加一点余量，免得 9.9999999 这种浮点误差被向下取整成 9
        return int(sent * (1 - k / 1000) ** x + 1e-9)
    raise ValueError("未知的损耗形式：%r" % rules["decay"])


def grow(ships, growth, rules):
    """有主星球本回合产几个兵。linear：固定加产量。logistic：上限 K = capacity × 产量，
    增长 ⌊4·产量·N·(K−N)/K²⌋（驻军到一半上限时最快，等于产量），低于上限时至少 1，到上限不再增长。"""
    if rules.get("growth", "linear") == "linear":
        return growth
    cap = rules["capacity"] * growth
    if ships >= cap:
        return 0
    return max(1, 4 * growth * ships * (cap - ships) // (cap * cap))


def flight_turns(speed, dist):
    return max(1, -(-dist // speed))


# ---------------------------------------------------------------- 地图

def _rotate(x, y, k, n):
    """把 (x, y) 绕原点转 k/n 圈。四分之一圈的整数倍精确计算，其余用浮点并保留 6 位。"""
    k %= n
    if (4 * k) % n == 0:
        q = (4 * k // n) % 4
        for _ in range(q):
            x, y = -y, x
        return x, y
    a = 2 * math.pi * k / n
    c, s = math.cos(a), math.sin(a)
    return _round6(x * c - y * s), _round6(x * s + y * c)


# 下面几处浮点运算故意写成 C++ 版能逐位复现的形式：
# 不用 round()（十进制舍入）和 math.hypot()（Python 自己的实现），改用 floor 和 sqrt。

def _round6(v):
    return math.floor(v * 1e6 + 0.5) / 1e6


def _ceil_dist(dx, dy):
    return max(1, math.ceil(math.sqrt(dx * dx + dy * dy) - 1e-9))


class SplitMix64:
    """兵力并列时的随机。用 splitmix64 而不是 random 模块，C++ 版好逐位复现。"""
    MASK = (1 << 64) - 1

    def __init__(self, seed):
        self.state = seed & self.MASK
        self.draws = 0

    def next(self):
        self.state = (self.state + 0x9E3779B97F4A7C15) & self.MASK
        z = self.state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & self.MASK
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & self.MASK
        return z ^ (z >> 31)

    def choice(self, items):
        self.draws += 1
        return items[self.next() % len(items)]


class GameMap:
    """地图文件里只写中心星（可选，必须在原点）和第一个扇区（座位 0）的星球，
    其余扇区按旋转对称生成。全局编号：中心星在前，然后扇区 0、扇区 1……"""

    def __init__(self, data):
        self.name = data.get("name", "")
        self.n = data["players"]
        center = data.get("center")
        sector = data["sector"]
        if center is not None and (center.get("x", 0) != 0 or center.get("y", 0) != 0):
            raise ValueError("中心星必须在原点")
        homes = [b for b, p in enumerate(sector) if p.get("home")]
        if len(homes) != 1:
            raise ValueError("每个扇区要有且只有一颗母星")
        self.center = center
        self.sector = sector
        self.C = 1 if center else 0
        self.m = len(sector)
        self.N = self.C + self.n * self.m
        self.home_b = homes[0]

        # 每颗星的 (扇区, 扇区内编号)；中心星扇区记 None
        self.gb = []
        if center:
            self.gb.append((None, None))
        for g in range(self.n):
            for b in range(self.m):
                self.gb.append((g, b))

        self.growth = [self._base(i)["growth"] for i in range(self.N)]
        self.init_ships = [self._base(i)["ships"] for i in range(self.N)]
        self.init_owner = [0] * self.N
        for g in range(self.n):
            self.init_owner[self.gid(g, self.home_b)] = g + 1

        self.dist = [[0] * self.N for _ in range(self.N)]
        for i in range(self.N):
            for j in range(self.N):
                if i != j:
                    self.dist[i][j] = self._canon_dist(i, j)

    def gid(self, g, b):
        return self.C + g * self.m + b

    def _base(self, i):
        g, b = self.gb[i]
        return self.center if g is None else self.sector[b]

    def coords(self, i, rot=0):
        """星球 i 的坐标；rot 表示整张图再往回转几个扇区（给某个座位看时用）。"""
        g, b = self.gb[i]
        if g is None:
            return 0, 0
        p = self.sector[b]
        return _rotate(p["x"], p["y"], g - rot, self.n)

    def _canon_dist(self, i, j):
        """距离只取决于两颗星在各自扇区里的编号和扇区差；按规范形式计算，
        保证转一个扇区、交换两颗星后，浮点运算完全相同，距离表严格对称。"""
        gi, bi = self.gb[i]
        gj, bj = self.gb[j]
        if gi is None or gj is None:
            b = bj if gi is None else bi
            p = self.sector[b]
            return _ceil_dist(p["x"], p["y"])
        key = min((bi, bj, (gj - gi) % self.n), (bj, bi, (gi - gj) % self.n))
        b1, b2, delta = key
        p1 = self.sector[b1]
        x2, y2 = _rotate(self.sector[b2]["x"], self.sector[b2]["y"], delta, self.n)
        return _ceil_dist(x2 - p1["x"], y2 - p1["y"])

    # ---- 座位视角

    def view_id(self, seat, i):
        g, b = self.gb[i]
        if g is None:
            return i
        return self.gid((g - seat) % self.n, b)

    def global_id(self, seat, v):
        g, b = self.gb[v]
        if g is None:
            return v
        return self.gid((g + seat) % self.n, b)

    def view_owner(self, seat, q):
        return 0 if q == 0 else (q - 1 - seat) % self.n + 1


def load_map(path):
    with open(path, encoding="utf-8") as f:
        return GameMap(json.load(f))


# ---------------------------------------------------------------- 规则

class Game:
    def __init__(self, gmap, rules, seed=0):
        self.map = gmap
        self.rules = rules
        self.seed = seed
        self.rng = SplitMix64(seed)
        self.n = gmap.n
        self.turn = 1
        self.owner = list(gmap.init_owner)
        self.ships = list(gmap.init_ships)
        # 舰队：[主人, 出发星, 目标星, 出发兵力, 到达兵力, 速度, 总回合, 剩余回合]
        self.fleets = []
        self.alive = [True] * self.n
        self.elim_turn = [None] * self.n
        self.forfeit_turn = [None] * self.n   # 超时或进程退出判负的回合
        self.over = False
        self.end_reason = None

    # ---- 发给选手的文本

    def init_text(self, seat):
        m, r = self.map, self.rules
        lines = ["init %d %d %d %d" % (self.n, m.N, r["max_turns"], self.seed)]
        lines.append("rules %s %d %s" % (r["decay"], r["decay_k"], " ".join(map(str, r["speeds"]))))
        lines.append("growth %s %d" % (r.get("growth", "linear"), r.get("capacity", 0)))
        order = sorted(range(m.N), key=lambda i: m.view_id(seat, i))
        for i in order:
            x, y = m.coords(i, rot=seat)
            lines.append("planet %d %s %s %d" % (m.view_id(seat, i), _num(x), _num(y), m.growth[i]))
        for i in order:
            row = [m.dist[i][j] for j in order]
            lines.append("dist %d %s" % (m.view_id(seat, i), " ".join(map(str, row))))
        lines.append("end")
        return "\n".join(lines) + "\n"

    def turn_text(self, seat):
        m = self.map
        lines = ["turn %d" % self.turn]
        for i in sorted(range(m.N), key=lambda i: m.view_id(seat, i)):
            lines.append("p %d %d %d" % (m.view_id(seat, i), m.view_owner(seat, self.owner[i]), self.ships[i]))
        fl = []
        for q, s, d, sent, arr, v, total, left in self.fleets:
            fl.append((m.view_owner(seat, q), m.view_id(seat, s), m.view_id(seat, d), sent, arr, v, left))
        for f in sorted(fl):
            lines.append("f %d %d %d %d %d %d %d" % f)
        lines.append("go")
        return "\n".join(lines) + "\n"

    # ---- 结算

    def step(self, orders):
        """orders[seat] = [(出发星, 目标星, 兵力, 速度), ...]，用全局编号。
        返回本回合事件列表。"""
        m, r = self.map, self.rules
        events = []

        # 1. 出发
        for seat in range(self.n):
            if not self.alive[seat]:
                continue
            q = seat + 1
            for order in orders[seat]:
                s, d, c, v = order
                why = None
                if not (0 <= s < m.N and 0 <= d < m.N):
                    why = "星球编号越界"
                elif s == d:
                    why = "出发星和目标星相同"
                elif self.owner[s] != q:
                    why = "出发星不归你"
                elif v not in r["speeds"]:
                    why = "没有这档速度"
                elif c < 1:
                    why = "兵力至少为 1"
                elif c > self.ships[s]:
                    why = "出发星上的兵不够"
                if why:
                    events.append({"type": "invalid", "seat": seat, "order": list(order), "why": why})
                    continue
                self.ships[s] -= c
                dist = m.dist[s][d]
                t = flight_turns(v, dist)
                self.fleets.append([q, s, d, c, arrive_ships(c, v, dist, r), v, t, t])

        # 2. 产兵
        for i in range(m.N):
            if self.owner[i] != 0:
                self.ships[i] += grow(self.ships[i], m.growth[i], r)

        # 3. 飞行
        arrivals = defaultdict(list)
        flying = []
        for f in self.fleets:
            f[7] -= 1
            (arrivals[f[2]] if f[7] == 0 else flying).append(f)
        self.fleets = flying

        # 4. 战斗
        for i in sorted(arrivals):
            forces = defaultdict(int)
            forces[self.owner[i]] += self.ships[i]
            for f in arrivals[i]:
                forces[f[0]] += f[4]
            values = sorted(forces.values(), reverse=True)
            top = values[0]
            second = values[1] if len(values) > 1 else 0
            tied = sorted(q for q, v in forces.items() if v == top)
            old = self.owner[i]
            if len(tied) == 1:
                new, left = tied[0], top - second
            elif old in tied:
                new, left = old, 0
            else:
                new, left = self.rng.choice(tied), 0
                events.append({"type": "tie_random", "planet": i, "tied": tied, "winner": new})
            if len(forces) > 1:
                events.append({"type": "battle", "planet": i, "forces": dict(forces),
                               "owner_before": old, "owner_after": new, "ships_after": left})
            self.owner[i], self.ships[i] = new, left

        # 5. 出局和结束
        for seat in range(self.n):
            if self.alive[seat] and not self._has_anything(seat + 1):
                self.alive[seat] = False
                self.elim_turn[seat] = self.turn
                events.append({"type": "eliminated", "seat": seat})
        if sum(self.alive) <= 1:
            self.over, self.end_reason = True, "elimination"
        elif self.turn >= r["max_turns"]:
            self.over, self.end_reason = True, "max_turns"
        self.turn += 1
        return events

    def forfeit(self, seat, why):
        """判负：立即出局，名次排在所有正常出局的人后面。星球变回中立、驻军留下，在飞舰队消失。"""
        q = seat + 1
        self.alive[seat] = False
        self.forfeit_turn[seat] = self.turn
        for i in range(self.map.N):
            if self.owner[i] == q:
                self.owner[i] = 0
        self.fleets = [f for f in self.fleets if f[0] != q]
        if sum(self.alive) <= 1:
            self.over, self.end_reason = True, "forfeit"
        return {"type": "forfeit", "seat": seat, "why": why}

    def _has_anything(self, q):
        return q in self.owner or any(f[0] == q for f in self.fleets)

    def total_ships(self, seat):
        q = seat + 1
        return (sum(s for o, s in zip(self.owner, self.ships) if o == q)
                + sum(f[4] for f in self.fleets if f[0] == q))

    def production(self, seat):
        q = seat + 1
        return sum(g for o, g in zip(self.owner, self.map.growth) if o == q)

    def ranks(self):
        """名次，1 最好，相同的并列。活到最后的按占领星球的产量之和（不看兵力，免得屯兵占便宜）；
        出局的按出局回合，越晚越好；判负的排在最后，也是越晚越好。"""
        keys = []
        for seat in range(self.n):
            if self.alive[seat]:
                keys.append((2, self.production(seat)))
            elif self.forfeit_turn[seat] is None:
                keys.append((1, self.elim_turn[seat]))
            else:
                keys.append((0, self.forfeit_turn[seat]))
        return [1 + sum(1 for k in keys if k > keys[s]) for s in range(self.n)]

    def pair_scores(self):
        """两两得分：scores[i][j] 是座位 i 对座位 j 得几分，两人合计 1 分。
        名次相同各 0.5；名次低的一方出局或判负了，是真打赢，1 比 0；
        两人都活到回合上限、按产量分出高低，是小胜，0.75 比 0.25。"""
        r = self.ranks()
        s = [[0.0] * self.n for _ in range(self.n)]
        for i in range(self.n):
            for j in range(self.n):
                if i == j:
                    continue
                if r[i] == r[j]:
                    s[i][j] = 0.5
                else:
                    loser = j if r[i] < r[j] else i
                    win = 1.0 if not self.alive[loser] else 0.75
                    s[i][j] = win if r[i] < r[j] else 1 - win
        return s

    def snapshot(self):
        return {"t": self.turn, "owner": list(self.owner), "ships": list(self.ships),
                "fleets": [list(f) for f in self.fleets]}


def _num(x):
    return str(int(x)) if float(x).is_integer() else ("%.6f" % x).rstrip("0")


def parse_orders(lines):
    """选手输出的每行：出发星 目标星 兵力 速度（视角编号）。返回 (指令, 解析不了的行)。"""
    orders, bad = [], []
    for line in lines:
        parts = line.split()
        if len(parts) == 4 and all(_INT.fullmatch(p) for p in parts):
            orders.append(tuple(int(p) for p in parts))
        else:
            bad.append(line)
    return orders, bad


_INT = re.compile(r"[+-]?[0-9]+")   # 只认 ASCII 数字，和 C++ 版一致（int() 还认下划线和全角数字）


# ---------------------------------------------------------------- 进程

class Bot:
    """一个选手进程。另起一个线程逐行读它的标准输出，读到的行连同到达时刻放进本局共用的收件箱；
    不用 select、非阻塞管道这些 Windows 上没有的东西，Windows、Linux、macOS 都能跑。"""

    def __init__(self, cmd, log_path=None, inbox=None, seat=0):
        self.cmd = cmd
        self.seat = seat
        self.inbox = inbox
        self.log = open(log_path, "wb") if log_path else subprocess.DEVNULL
        # Windows 上命令行交给系统自己拆，免得 shlex 把路径里的反斜杠当成转义
        args = cmd if os.name == "nt" else shlex.split(cmd)
        self.proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log)
        self.cur = []                    # 本回合已读到、还没等到 go 的行
        self.ready = collections.deque() # 已经读完整的回合：(行列表, go 到达的时刻)
        self.dead = False
        self.owed = 0                    # 超时的回合还没收到的 go 个数；之后收到的先抵掉，晚到的指令作废
        self.sent_at = 0.0               # 最近一次发完局面的时刻，计时从这里开始
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        try:
            for raw in iter(self.proc.stdout.readline, b""):
                self.inbox.put((self.seat, raw, time.perf_counter()))
        except (OSError, ValueError):
            pass
        self.inbox.put((self.seat, None, time.perf_counter()))

    def absorb(self, raw, t):
        """收下读线程送来的一行（None 表示输出结束）。"""
        if raw is None:
            self.dead = True
            return
        line = raw.decode("utf-8", "replace").strip()
        if line == "go":
            self.ready.append((self.cur, t))
            self.cur = []
        elif line:
            self.cur.append(line)

    def send(self, text):
        if self.dead:
            return
        try:
            self.proc.stdin.write(text.encode())
            self.proc.stdin.flush()
        except (BrokenPipeError, OSError):
            self.dead = True
        self.sent_at = time.perf_counter()

    def close(self, now=False):
        if self.proc.stdout.closed:
            return
        try:
            self.proc.stdin.close()
        except OSError:
            pass
        try:
            self.proc.wait(timeout=0 if now else 1)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        self.reader.join(timeout=1)
        self.proc.stdout.close()
        if self.log is not subprocess.DEVNULL:
            self.log.close()


def collect(bots, seats, limit, inbox):
    """所有选手同时思考：一起等，每个人从发完他的局面起各自计时，按 go 到达的时刻判超时。
    返回 {seat: (行列表, 状态, 毫秒)}，状态是 ok / timeout / exited。"""
    pending = set(seats)
    out = {}
    while True:
        now = time.perf_counter()
        for seat in sorted(pending):
            bot = bots[seat]
            deadline = bot.sent_at + limit
            while bot.ready and bot.owed:        # 前面超时回合晚到的输出，丢掉
                bot.ready.popleft()
                bot.owed -= 1
            if bot.ready:
                lines, t = bot.ready.popleft()
                if t <= deadline:
                    out[seat] = (lines, "ok", (t - bot.sent_at) * 1000)
                else:
                    out[seat] = ([], "timeout", limit * 1000)
                pending.discard(seat)
            elif bot.dead:
                out[seat] = ([], "exited", 0.0)
                pending.discard(seat)
            elif now >= deadline:
                out[seat] = ([], "timeout", limit * 1000)
                bot.owed += 1
                pending.discard(seat)
        if not pending:
            return out
        remaining = min(bots[s].sent_at for s in pending) + limit - time.perf_counter()
        try:
            item = inbox.get(timeout=max(0.0, remaining))
        except queue.Empty:
            continue
        while True:
            seat, raw, t = item
            bots[seat].absorb(raw, t)
            try:
                item = inbox.get_nowait()
            except queue.Empty:
                break


def play(gmap, rules, cmds, seed=0, log_dir=None, record=True, observer=None):
    """跑一局。cmds[seat] 是座位 seat 的启动命令。返回录像（dict）。
    observer(game) 在每回合发局面前调用，测试用。"""
    if len(cmds) != gmap.n:
        raise ValueError("这张图要 %d 个选手，给了 %d 个" % (gmap.n, len(cmds)))
    game = Game(gmap, rules, seed)
    inbox = queue.Queue()
    bots = []
    for seat, cmd in enumerate(cmds):
        log = os.path.join(log_dir, "seat%d.stderr.txt" % seat) if log_dir else None
        bots.append(Bot(cmd, log, inbox, seat))
    replay = {
        "map": gmap.name, "players": cmds, "seed": seed, "rules": rules,
        "planets": [{"x": gmap.coords(i)[0], "y": gmap.coords(i)[1], "growth": gmap.growth[i]}
                    for i in range(gmap.N)],
        "turns": [],
    }
    stats = [{"timeouts": 0, "invalid": 0, "unparsed": 0, "max_ms": 0.0, "status": "ok"} for _ in cmds]
    max_timeouts = rules.get("max_timeouts", 20)
    try:
        for seat, bot in enumerate(bots):
            bot.send(game.init_text(seat))
        first = True
        while not game.over:
            if observer:
                observer(game)
            before = game.snapshot()
            orders = [[] for _ in cmds]
            for seat, bot in enumerate(bots):
                if game.alive[seat]:
                    bot.send(game.turn_text(seat))
            limit = (rules["turn_ms"] + (rules["init_ms"] if first else 0)) / 1000
            got = collect(bots, [s for s in range(gmap.n) if game.alive[s]], limit, inbox)
            forfeits = []
            for seat, (lines, status, ms) in sorted(got.items()):
                st = stats[seat]
                if status == "timeout":
                    # 超时：这回合空过；累计到 max_timeouts 次判负
                    st["timeouts"] += 1
                    forfeits.append({"type": "timeout", "seat": seat, "count": st["timeouts"]})
                    if st["timeouts"] < max_timeouts:
                        continue
                if status != "ok":
                    st["status"] = status
                    forfeits.append(game.forfeit(seat, status))
                    bots[seat].close(now=True)
                    continue
                st["max_ms"] = max(st["max_ms"], round(ms, 1))
                parsed, bad = parse_orders(lines)
                st["unparsed"] += len(bad)
                orders[seat] = [(gmap.global_id(seat, s) if 0 <= s < gmap.N else -1,
                                 gmap.global_id(seat, d) if 0 <= d < gmap.N else -1, c, v)
                                for s, d, c, v in parsed]
            first = False
            events = forfeits + ([] if game.over else game.step(orders))
            for e in (e for e in events if e["type"] == "invalid"):
                stats[e["seat"]]["invalid"] += 1
            if record:
                before["orders"] = [[list(o) for o in os_] for os_ in orders]
                before["events"] = events
                replay["turns"].append(before)
    finally:
        for bot in bots:
            bot.close()
    replay["final"] = game.snapshot()
    replay["result"] = {"ranks": game.ranks(), "scores": game.pair_scores(), "turns": game.turn - 1,
                        "reason": game.end_reason, "alive": list(game.alive),
                        "production": [game.production(s) for s in range(gmap.n)],
                        "ships": [game.total_ships(s) for s in range(gmap.n)], "stats": stats}
    return replay
