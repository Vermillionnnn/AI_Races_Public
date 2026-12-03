# 对局和统计

round-1 选手同场对打、对陪练复测和出表用的脚本。全部在仓库根目录跑；编译出的程序、对局缓存、统计结果和表格都写在被忽略的 `temp/star-conquest/` 下，不进仓库。结果见 [`../round-1/results.md`](../round-1/results.md)。

| 文件 | 说明 |
|---|---|
| [`build.sh`](build.sh) | 编译 C++ 裁判、示例选手、五个陪练和 round-1 的十二份提交 |
| [`tournament.py`](tournament.py) | 正式赛制的同场对打：两人每对每图一局，三人每组 2 种座次，四人每组 6 种座次。逐局缓存，加人时只跑含新选手的组合；`EXTRA=1` 连三张备选地图一起跑 |
| [`tour_stats.py`](tour_stats.py) | 按人数统计两两得分、名次、超时，拟合 Bradley–Terry（MM 迭代） |
| [`bt_se.py`](bt_se.py) | BT 分的标准误：模型（Fisher 信息）、按局重抽样、按地图重抽样，以及相邻两名先后保持的比例 |
| [`table_mode.py`](table_mode.py) | 画成绩表（两人、三人、四人分图得分表和汇总表，HTML），分割线按 `bt_se.py` 的结果画 |
| [`run_review.py`](run_review.py) | 对陪练复测（各份 `评委说明.md` 的“复测”一节）：两人对五个陪练 80 局、三人 48 局、四人 48 局 |
| [`speeds.py`](speeds.py) | 速度选择统计（[`../tuning/损耗参数.md`](../tuning/损耗参数.md) 最后一节） |
| [`extramaps.py`](extramaps.py)、[`extramaps_stats.py`](extramaps_stats.py) | 三张备选地图刚做好时七家试打和统计（[`../maps/README.md`](../maps/README.md) 里那张表） |

## 复现成绩表

```sh
sh star-conquest/tournament/build.sh
python3 star-conquest/tournament/tournament.py          # 正式 8 张图；EXTRA=1 再加三张备选图
python3 star-conquest/tournament/tour_stats.py
B=300 python3 star-conquest/tournament/bt_se.py
python3 star-conquest/tournament/table_mode.py          # 表格在 temp/star-conquest/deliver/
tools/render.sh temp/star-conquest/deliver/table-4p.html --out temp/star-conquest/deliver/png-4p --size 1600x1310
```

- 统计脚本带 `EXTRA=1` 时算 11 张图，输出文件名带 `_all` / `-all`；不带时只算正式 8 张。
- 全部跑完（38236 局）在 4 核机器上一个多小时。逐局结果是 [`../round-1/tournament.json.xz`](../round-1/tournament.json.xz)，解压成 `temp/star-conquest/review/tournament.json`，统计脚本就能直接用，`tournament.py` 也只跑缺的局。
- 裁判和大多数程序是确定的，重跑结果相同。Sonnet、Qwen 按时钟截断思考，机器忙或慢时个别局可能不一样；机器负载高时偶尔有单次超时，统计时先把带超时的局从缓存里删掉，等机器空下来重跑。
- 编译时不要把编译器输出接到 `head` 之类会提前关管道的命令：警告多时 g++ 会被 SIGPIPE 杀掉、不生成可执行文件，对局里就全是开局判负。
