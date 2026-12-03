"""什么都不做的选手：每回合只回 go。用来测引擎和超时以外的最低基线。"""
import sys

for line in sys.stdin:
    if line.strip() == "go":
        sys.stdout.write("go\n")
        sys.stdout.flush()
