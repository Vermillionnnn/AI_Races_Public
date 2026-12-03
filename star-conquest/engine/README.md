# 引擎原型

规则和协议见 [`../接口.md`](../rules/接口.md)。裁判有 Python 和 C++ 两版，同样的地图、规则、种子和选手，打出来每回合的局面、指令、事件和结果都相同（自测里对拍）。选手和陪练用 C++。下面的命令都在仓库根目录跑。

| 文件 | 说明 |
|---|---|
| [`py/`](py/) | Python 版裁判：引擎库和跑一局的脚本，批量对局和自测也用它。只用标准库和线程，Windows、Linux、macOS 都能跑，选手包里带这一版 |
| [`cpp/`](cpp/) | C++ 版裁判：单文件，跑一局，可选写录像或输出一行结果 JSON。用 POSIX 接口，只能在 Linux、macOS 上跑，正式判分用它 |
| [`rules.json`](rules.json) | 默认规则参数：回合上限、速度档、损耗形式和 k、时限、增长形式（`linear` / `logistic`）和 logistic 的上限倍数、一局最多超时几次 |
| [`bench.py`](bench.py) | 同一组选手在一批地图（正式图和随机图）上各打一局，统计名次分布、平均得分和各对结果（真打赢、小胜、平）；默认用 Python 版裁判，`--judge` 换成 C++ 版；默认同时跑 核数 ÷ 人数 局，每个选手独占一个核，免得互相抢 CPU 被误判超时 |
| [`genmap.py`](genmap.py) | 随机生成旋转对称的测试地图，2–4 人，只用来测试和调参 |
| [`test_engine.py`](test_engine.py) | 自测：损耗、战斗和并列、无效指令、各座位输入逐字相同（2–4 人）、超时空过并丢掉晚到的输出、超时累计到上限和崩溃判负（两版裁判都测）、判负的名次，以及两版裁判逐回合对拍 |
| [`bots/`](bots/) | `sample.cpp` 示例选手，演示协议读写，策略很弱，不是陪练；`idle.py` 什么都不做；`fuzz.py` 乱发指令（夹杂不合法的），测裁判用 |

## 用法

```bash
# 编译示例选手和 C++ 版裁判，可执行文件放进忽略的 temp/
mkdir -p temp/star-conquest/bin
g++ -O2 -std=c++17 -o temp/star-conquest/bin/sample star-conquest/engine/bots/sample.cpp
g++ -O2 -std=c++17 -o temp/star-conquest/bin/judge star-conquest/engine/cpp/judge.cpp

# 跑一局，录像写进忽略的 temp/；两版裁判参数相同
temp/star-conquest/bin/judge --map star-conquest/maps/center-giant-2p.json \
    --out temp/star-conquest/replay.json \
    temp/star-conquest/bin/sample "python3 star-conquest/engine/bots/idle.py"
python3 star-conquest/engine/py/run_match.py --map star-conquest/maps/center-giant-2p.json \
    temp/star-conquest/bin/sample "python3 star-conquest/engine/bots/idle.py"

# 30 张随机两人图 + 正式图，用 C++ 版裁判；临时换损耗参数
python3 star-conquest/engine/bench.py --judge temp/star-conquest/bin/judge --random 30 --map star-conquest/maps/center-giant-2p.json \
    --decay exp --k 15 --growth linear \
    temp/star-conquest/bin/sample "python3 star-conquest/engine/bots/idle.py"

# 自测（会自己把示例选手和 C++ 版裁判编译到临时目录）
python3 -m unittest discover -s star-conquest/engine
```

选手命令的个数就是人数，`bench.py` 的随机图按这个人数生成。三个、四个命令就是三人、四人混战。

## 录像

`--out` 写一个 JSON：

- `planets`：每颗星的全局坐标和产量（全局编号，座位 0 的视角）；
- `turns`：每回合结算前的局面（`owner`、`ships`、`fleets`），加上各座位本回合的指令（已换成全局编号）和结算事件（战斗、随机并列、无效指令、出局）；
- `final`、`result`：终局局面、名次、两两得分 `scores`（`scores[i][j]` 是座位 i 对座位 j 得的分）、是否活到最后、产量、总兵力、各选手的统计。

舰队格式 `[主人, 出发星, 目标星, 出发兵力, 到达兵力, 速度, 总回合, 剩余回合]`，主人按全局座位编号（座位 0 是 1）。回放页面见 [`../viewer/`](../viewer/)。

## 实现要点

- **对称**：地图文件只写中心星和座位 0 的扇区，其余扇区由引擎转出来。两星的距离只取决于它们在扇区内的编号和扇区差，引擎按规范形式计算，所以转一个扇区、交换两颗星，浮点运算完全相同，距离表严格对称。自测里逐回合检查各座位收到的文本完全相同，直到出现随机并列为止。
- **同时思考**：每回合先把局面发给所有人，再一起等，每个人从发完他的局面起各自计时（2026-11-29 改，原来是发完所有人才开始计时，先收到的座位能多算一点）。C++ 版只用 `pipe` 和 `poll`，macOS 也能编译。Python 版每个选手一个读线程，按 `go` 到达的时刻（`perf_counter`）判超时，所以 Windows 上线程唤醒慢几毫秒也不会误判。超时的回合空过，记下欠一个 `go`，之后先抵掉晚到的输出；累计超时到 `rules.json` 的 `max_timeouts`（20）判负，进程退出当场判负，判负的进程被杀掉。
- **随机**：只有兵力并列时的归属用随机，由对局种子决定，和玩家编号无关。随机数用 splitmix64，两版裁判逐位相同。
- **两版逐位相同**：坐标旋转的舍入用 floor 而不是十进制舍入，距离用 sqrt 而不是 hypot，衰减型损耗两边都调 C 库的 pow，指令只认 ASCII 数字。选手命令 Python 版按 shlex 拆分，C++ 版交给 `/bin/sh`，普通命令两边一样。
