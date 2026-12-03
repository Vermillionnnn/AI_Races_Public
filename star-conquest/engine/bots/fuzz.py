"""乱发指令的选手，测裁判用：随机派兵，夹杂不合法的指令和解析不了的行。
随机数由开局种子和回合数决定，同样的输入有同样的输出。"""
import random
import sys

seed = n = 0
mine = []
for line in sys.stdin:
    p = line.split()
    if not p:
        continue
    if p[0] == "init":
        n, seed = int(p[2]), int(p[4])
    elif p[0] == "turn":
        turn = int(p[1])
        mine = []
    elif p[0] == "p" and p[2] == "1":
        mine.append((int(p[1]), int(p[3])))
    elif p[0] == "go":
        rng = random.Random(seed * 1000003 + turn)
        out = []
        for src, ships in mine:
            if rng.random() < 0.3:
                out.append("%d %d %d %d" % (src, rng.randrange(-1, n + 1), rng.randint(0, ships + 3), rng.randint(0, 4)))
        if mine and rng.random() < 0.3:          # 合法的大部队，制造战斗和兵力相同
            src, ships = rng.choice(mine)
            out.append("%d %d %d %d" % (src, rng.randrange(n), ships // 2, rng.randint(1, 3)))
        if rng.random() < 0.05:
            out.append(rng.choice(["hello", "1 2 3", "1 2 x 1", "1_0 2 3 1"]))
        out.append("go")
        sys.stdout.write("\n".join(out) + "\n")
        sys.stdout.flush()
