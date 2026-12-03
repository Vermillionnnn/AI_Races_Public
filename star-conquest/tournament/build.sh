#!/bin/sh
# 编译裁判、陪练和 round-1 的十二份提交，输出到忽略的 temp/ 下。在仓库根目录跑：sh star-conquest/tournament/build.sh
# 注意：不要把编译器输出接到 head 之类会提前关管道的命令，警告多时 g++ 会被 SIGPIPE 杀掉、不生成可执行文件。
set -e
B=temp/star-conquest/bin; R=temp/star-conquest/review; S=star-conquest/round-1/submissions
mkdir -p $B $R
CXX="g++ -O2 -std=c++17"
$CXX -o $B/judge star-conquest/engine/cpp/judge.cpp
$CXX -o $B/sample star-conquest/engine/bots/sample.cpp
for p in random greedy lookahead rival ultra; do $CXX -o $B/$p star-conquest/sparring/$p/bot.cpp; done
# 可执行文件名沿用对局缓存 tournament.json 里用的名字
for pair in bot:claude-sonnet-5-5 fable:claude-fable-5-2 carbon:gemini-4-carbon astra:gpt-6-2-astra neon:gemini-4-neon \
            sol:gpt-6-2-sol qwen:qwen4-max deepseek:deepseek-v4-1-flash kimi:kimi-k3-1-pro mistral:mistral-large-4 hy4:hy4 step:step-5; do
  $CXX -o $R/${pair%%:*} $S/${pair#*:}/bot.cpp 2>/dev/null
done
echo "编译完成：$B、$R"
