#!/usr/bin/env python3
"""
画面に入っている PocketJS・SolidJS・Rust のクレートの使用許諾を licenses/pocketjs.txt に書き出す。

    python licenses/gen_pocketjs.py <PocketJS の checkout> <SDK の sdk-manifest.json>

PocketJS の版を上げたら実行して、結果を一緒にコミットする。cargo と、libs/gui/ui/node_modules
(external/kzpocket/tools/build_ui.sh が作る) が要る。クレートの一覧は Windows / Linux / macOS で同じ。
"""

import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BAR = "=" * 78
# ソースに本文が入っていないクレート。配布元の本文をここに置いておく
MISSING = {"taffy": "taffy.txt"}
NO_FILE = "(no license file in the crate; see the license expression above)"


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read().strip()


def main():
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    pocketjs, manifest = sys.argv[1:]
    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, "rust.txt")
        subprocess.run([sys.executable, os.path.join(ROOT, "external/kzpocket/tools/rust_licenses.py"),
                        pocketjs, manifest, out], check=True)
        rust = read(out)
    rust = re.sub(r"^target: [^,]+, ", "", rust, count=1, flags=re.M)
    for crate, name in MISSING.items():
        pat = re.compile(r"(\n" + re.escape(crate) + r" [^\n]*\n[^\n]*\n" + BAR + r"\n\s*)" + re.escape(NO_FILE))
        rust, n = pat.subn(lambda m: m.group(1) + read(os.path.join(HERE, name)), rust)
        if n != 1:
            sys.exit(f"{crate}: 本文を入れる所が見つかりません")
    if NO_FILE in rust:
        sys.exit("本文の無いクレートがあります。配布元の本文を licenses/ に置き、MISSING に足してください")

    parts = [
        ("PocketJS  (MIT)", "https://github.com/pocket-nexus/pocketjs", read(os.path.join(pocketjs, "LICENSE"))),
        ("SolidJS  (MIT)", "https://github.com/solidjs/solid",
         read(os.path.join(ROOT, "libs/gui/ui/node_modules/solid-js/LICENSE"))),
        ("Rust core / alloc / compiler_builtins  (MIT OR Apache-2.0)", "https://github.com/rust-lang/rust",
         "Copyright (c) The Rust Project Contributors\n"
         "Used under the Apache License, Version 2.0 (see the full text below)."),
    ]
    with open(os.path.join(HERE, "pocketjs.txt"), "w", encoding="utf-8", newline="\n") as f:
        for name, url, text in parts:
            f.write(f"{BAR}\n{name}\n{url}\n{BAR}\n\n{text}\n\n")
        f.write(rust + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
