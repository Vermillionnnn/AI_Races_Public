"""随机生成旋转对称的测试地图。只用来测试和调参，不是正式地图。

例：python3 star-conquest/engine/genmap.py --players 2 --seed 7 > temp/star-conquest/m7.json
"""
import argparse
import json
import math
import random
import sys


def generate(players=2, seed=0, planets=None):
    rng = random.Random(seed)
    m = planets or rng.randint(5, 9)        # 每个扇区几颗星（含母星）
    radius = rng.randint(18, 28)
    half = math.pi / players                # 扇区半角
    sector = []
    pts = []

    def rotations(x, y):
        for k in range(players):
            a = 2 * math.pi * k / players
            yield x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)

    def ok(x, y):
        if math.hypot(x, y) < 5 and center:
            return False
        return all(math.hypot(x - px, y - py) >= 4 for qx, qy in pts for px, py in rotations(qx, qy)) \
            and all(math.hypot(x - px, y - py) >= 4 for px, py in list(rotations(x, y))[1:])

    center = None
    if rng.random() < 0.5:
        g = rng.randint(3, 7)
        center = {"x": 0, "y": 0, "growth": g, "ships": g * rng.randint(5, 12)}

    # 母星放在扇区中线附近、外圈
    a = math.pi + rng.uniform(-half / 3, half / 3)
    r = radius * rng.uniform(0.65, 0.85)
    hx, hy = round(r * math.cos(a)), round(r * math.sin(a))
    pts.append((hx, hy))
    sector.append({"x": hx, "y": hy, "growth": 5, "ships": 100, "home": True})
    tries = 0
    while len(sector) < m and tries < 5000:
        tries += 1
        a = math.pi + rng.uniform(-half, half)
        r = radius * math.sqrt(rng.uniform(0.02, 1))
        x, y = round(r * math.cos(a)), round(r * math.sin(a))
        if not ok(x, y):
            continue
        pts.append((x, y))
        g = rng.randint(1, 5)
        sector.append({"x": x, "y": y, "growth": g, "ships": g * rng.randint(2, 10)})
    data = {"name": "随机图 %d人 种子%d" % (players, seed), "players": players, "sector": sector}
    if center:
        data["center"] = center
    return data


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--players", type=int, default=2)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--planets", type=int, help="每个扇区几颗星，默认随机 5–9")
    args = ap.parse_args()
    json.dump(generate(args.players, args.seed, args.planets), sys.stdout, ensure_ascii=False, indent=1)
    sys.stdout.write("\n")


if __name__ == "__main__":
    main()
