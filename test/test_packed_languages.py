#!/usr/bin/env python3
"""Every UI string reads the same from compressed languages (custom_i18n_compress) as from plain tables."""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CXX = os.environ.get("CXX", "c++")
CC = os.environ.get("CC", "cc")

DUMP = r"""
#include <cstdio>
#include <vector>
#include "I18n.h"
int main() {
  std::vector<const char*> kept;
  for (int pass = 0; pass < 2; ++pass) {
    for (int l = 0; l < getLanguageCount(); ++l) {
      I18N.setLanguage(static_cast<Language>(l));
      for (int s = 0; s < static_cast<int>(StrId::_COUNT); ++s) {
        const char* text = I18N.get(static_cast<StrId>(s));
        if (pass == 0) kept.push_back(text);
        // A pointer taken before later language changes must still be the same text.
        else if (kept[static_cast<size_t>(l) * static_cast<size_t>(StrId::_COUNT) + s] != text) return 1;
        printf("%d %d %s%c", l, s, text, 0);
      }
    }
  }
}
"""


def dump(tmp: Path, name: str, *flags: str) -> bytes:
    out = tmp / name
    out.mkdir()
    # I18n.h includes the generated headers from its own folder.
    for f in ("I18n.h", "I18n.cpp"):
        shutil.copy(ROOT / "lib/I18n" / f, out)
    subprocess.run(
        [sys.executable, ROOT / "scripts/gen_i18n.py", ROOT / "lib/I18n/translations", out, "--strip-unused",
         "--src-dirs", ROOT / "src", ROOT / "lib", *flags],
        check=True, stdout=subprocess.DEVNULL,
    )
    (out / "dump.cpp").write_text(DUMP)
    includes = [f"-I{ROOT / d}" for d in ("test/inflate_stream/stubs", "lib/Memory", "lib/hal", "lib/miniz/src")]
    subprocess.run([CC, "-c", *includes, ROOT / "lib/miniz/src/miniz_impl.c", "-o", out / "miniz.o"], check=True)
    subprocess.run(
        [CXX, "-std=gnu++20", f"-I{out}", *includes, out / "dump.cpp", out / "I18n.cpp", out / "I18nStrings.cpp",
         ROOT / "lib/miniz/src/InflateStream.cpp", ROOT / "lib/Memory/BuildScratch.cpp", ROOT / "lib/hal/HalMemory.cpp",
         out / "miniz.o", "-o", out / "dump"],
        check=True,
    )
    return subprocess.run([out / "dump"], check=True, stdout=subprocess.PIPE).stdout


with tempfile.TemporaryDirectory() as tmp:
    plain = dump(Path(tmp), "plain")
    packed = dump(Path(tmp), "packed", "--compress")
    assert b"\0" in plain
    assert plain == packed
    print(f"{plain.count(0) // 2} strings identical")
