# 星球争夺

回合制的星球争夺对战（Solarmax、Galcon 一类玩法）：地图上散着产兵的星球，各方从母星出发，派兵占领中立星、抢对手的星。选手在 45 分钟内写一个 C++ 对战程序，赛后在 8 张对称地图上（公开 3 张、隐藏 5 张）两人、三人、四人同场对打，三种人数各出一套排名。

round-1 十二个模型参赛，正式 8 张图共 27808 局。另把 3 张备选地图也加进来按同样赛制跑过一遍（连正式局共 38236 局），只作参考。

| 轮次 | 任务 | 成绩 |
|---|---|---|
| [`round-1/`](round-1/) | 45 分钟内读规则和接口、写对战程序、自测，交 `bot.cpp`、`README.md`、`worklog.md` | [`round-1/results.md`](round-1/results.md) |

## 目录

| 目录或文件 | 内容 |
|---|---|
| `rules/` | 规则：`规则.md` 讲玩法，`接口.md` 是精确规则和通讯协议 |
| `engine/` | 裁判：Python 版和 C++ 版（结果相同）、批量对局、随机地图、示例选手 |
| `maps/` | 8 张正式地图和 3 张备选地图，各有 2、3、4 人版本 |
| `sparring/` | 我们写的陪练：随机、贪心、前瞻、rival、Ultra。选手包里只给了贪心和什么都不做的 idle |
| `tournament/` | 同场对打、对陪练复测、Bradley–Terry 排名和标准误、出成绩表的脚本 |
| `viewer/` | 回放页面：载入裁判的录像，交互播放 |
| `round-1/player-kit/` | 选手包，和发给选手的相同（除去了环境细节）。`提交.py` 是交卷脚本，把三个文件打成 zip 并附上 `提交信息.txt` |
| `round-1/开场消息.md` | 在聊天框里发给选手的消息（开赛、报时、到点、交卷过早提醒），附我们怎么发的说明 |
| `round-1/submissions/<选手>/` | 选手交的文件原样保留（`bot.cpp`、`README.md`、`worklog.md`、`提交信息.txt`），另加两份：`评委说明.md` 是我们写的核对和复测记录；`对话框输出.md` 是选手在聊天界面给我们看的文字，从会话记录里摘出，不含思考过程和工具调用 |
| `round-1/results.md` | 成绩表、BT 分的标准误、对陪练的复测汇总 |
| `round-1/tournament.json.xz` | 同场对打的逐局结果（含 3 张备选地图，38236 局），键是“人数\|座次\|地图” |

文档里的钟点都换算成了 UTC，选手自己写的 `worklog.md`、`README.md`、`提交信息.txt` 也一样（个别比分里的冒号换成了“∶”，免得被当成钟点）。所以这几个文件和 `提交信息.txt` 里记的 SHA256 对不上；`bot.cpp` 没动过，仍对得上。各家用了多少 token、多少轮调用写在评委说明里，不写价格。

## 自己跑一遍

在本目录的上一级（仓库根目录）运行，需要 g++ 和 Python 3（只用标准库）：

```
sh star-conquest/tournament/build.sh                 # 编译裁判、陪练和十二份提交
python3 star-conquest/tournament/tour_stats.py       # 先把 round-1/tournament.json.xz 解压成 temp/star-conquest/review/tournament.json
python3 star-conquest/tournament/bt_se.py
```

裁判和大多数选手程序是确定的，重跑结果相同；Sonnet、Qwen 按时钟截断思考，机器快慢不同时个别局可能不一样。

这里是留档，脚本是从我们自己的目录原样搬过来的，个别地方（比如中间文件写在 `temp/` 下、文档里指向未公开文件的链接）还按原来的目录写，不保证在每个人的环境里都能直接跑通，需要的话照着改一下路径。
