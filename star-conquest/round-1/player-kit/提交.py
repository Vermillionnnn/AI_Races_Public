"""交卷：把提交目录里的三个文件打成 zip，相当于一次 git 提交。

zip 里除了这三个文件，还有一份「提交信息.txt」：打包时间和每个文件的 SHA256。
可以交多次，每次覆盖上一次的 zip，以最后一次为准。

用法（在选手包目录里跑）：
  python3 提交.py <提交目录> <输出 zip 路径>
例：
  python3 提交.py my-submission Submission/<模型名>.zip

只打包 bot.cpp、README.md、worklog.md 三个文件，缺一个就报错、不生成 zip。
目录里的其他文件（编译产物、录像等）不打包，会列出来提醒你。
只用标准库。
"""
import datetime
import hashlib
import os
import sys
import zipfile

REQUIRED = ["bot.cpp", "README.md", "worklog.md"]
INFO = "提交信息.txt"


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, out = sys.argv[1], sys.argv[2]
    if not os.path.isdir(src):
        sys.exit("找不到提交目录：%s" % src)
    if not out.endswith(".zip"):
        sys.exit("输出路径要以 .zip 结尾：%s" % out)

    missing = [name for name in REQUIRED if not os.path.isfile(os.path.join(src, name))]
    if missing:
        sys.exit("提交目录里缺少：%s。没有生成 zip。" % "、".join(missing))
    others = sorted(name for name in os.listdir(src) if name not in REQUIRED and not name.startswith("."))

    data = {}
    for name in REQUIRED:
        with open(os.path.join(src, name), "rb") as f:
            data[name] = f.read()
    now = datetime.datetime.now().astimezone()
    when = now.strftime("%Y-%m-%d %H:%M:%S")
    lines = ["打包时间 %s" % when] + ["%s  %s" % (hashlib.sha256(data[n]).hexdigest(), n) for n in REQUIRED]
    info_text = "\n".join(lines) + "\n"

    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    replaced = os.path.exists(out)
    tmp = out + ".tmp"
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
        for name in REQUIRED:
            z.writestr(name, data[name])
        z.writestr(INFO, info_text.encode("utf-8"))
    os.replace(tmp, out)

    print("已生成 %s%s" % (out, "（覆盖了上一次的提交）" if replaced else ""))
    print()
    print(info_text, end="")
    if others:
        print()
        print("没打包的文件（只交上面三个）：%s" % "、".join(others))


if __name__ == "__main__":
    main()
