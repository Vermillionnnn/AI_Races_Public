# C++ 版裁判

| 文件 | 说明 |
|---|---|
| [`judge.cpp`](judge.cpp) | 单文件裁判，只用标准库和 POSIX。读地图和规则、起选手进程、限时、结算、写录像；`--json` 时只往标准输出写一行结果 JSON，供 `../bench.py --judge` 调用 |

编译和用法见 [`../README.md`](../README.md)。和 Python 版（[`../py/`](../py/)）结果相同，由 [`../test_engine.py`](../test_engine.py) 对拍。
