# 陪练

各程序都可独立用 C++17 编译。

| 文件 | 说明 |
|---|---|
| [`random/`](random/) | 从有兵的己方星球随机派兵 |
| [`greedy/`](greedy/) | 预留守军和增援，逐条选择单星能完成的进攻 |
| [`lookahead/`](lookahead/) | 同回合协调抵达，根据已知舰队和可能的反击选择目标 |
| [`ultra/`](ultra/) | 两人及混战对战程序，试走多种开局，并比较成组出兵后的产量和驻军 |
| [`rival/`](rival/) | 独立编写的模拟选手（初版按 k = 15 实现，未参考其他陪练源码）：所有行动统一成“目标星 + 最晚到达回合”，每颗星用赶得上的最慢速度凑兵，富余兵慢档送往前线；用来检验规则参数是否只对现有陪练成立；之后改成按输入的增长形式推演（线性或 logistic）；加了 `--invest` 开关（默认关，关时行为和原来逐局相同）：优先一批批磨掉高产中立大星的守军，打下后养到一半上限再打下一颗，进攻时不把出发星抽空 |

在仓库根目录构建 Ultra 后，可以把 `temp/star-conquest/bin/ultra` 作为裁判的选手命令。

```sh
mkdir -p temp/star-conquest/bin
c++ -std=c++17 -O2 -o temp/star-conquest/bin/ultra star-conquest/sparring/ultra/bot.cpp
```
