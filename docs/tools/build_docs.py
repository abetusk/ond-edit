#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Expand source references in docs/src/*.md into docs/*.md:
#
#   {{c:NAME}}             [`NAME`](../c/ondedit.c#La-Lb), the definition of
#                          function or type NAME in c/ondedit.c
#   {{c:NAME:"text"}}      [`text`](../c/ondedit.c#Lk), the first line of
#                          NAME's definition that contains text
#   {{h:NAME}}             the declaration of NAME in c/ondedit.h
#   {{py:NAME}}            the definition of NAME in python/ondedit.py
#   {{js:NAME}}            the definition of NAME in js/ondedit.js
#   {{include:PATH}}       the file docs/PATH, without its license header
#
# Line ranges are found from the current sources, so the links follow the
# code; test/check_docs.py checks that each link still names its target.
#
#   python3 docs/tools/build_docs.py
#

import os
import re
import sys

DOCS = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
ROOT = os.path.dirname(DOCS)
SRC  = { "c": "c/ondedit.c", "h": "c/ondedit.h", "py": "python/ondedit.py", "js": "js/ondedit.js" }


def lines_of(lang):
  return open(os.path.join(ROOT, SRC[lang])).read().split("\n")


# Definition range (1-based, inclusive) of NAME.
#
def find_def(lang, name):
  L = lines_of(lang)
  if lang == "c":
    pat = re.compile(r"^(static |int |char |ond_i64 |void |const char |typedef ).*\b" + re.escape(name) + r"\b")
    for i, l in enumerate(L):
      if pat.match(l) and ("(" in l):

        # Skip forward declarations: the signature ends in ';', not '{'.
        #
        j = i
        while not L[j].rstrip().endswith(("{", ";")):
          j += 1
        if L[j].rstrip().endswith(";"):
          continue
        for j in range(i, len(L)):
          if L[j] == "}":
            return i + 1, j + 1
      if l.startswith("} " + name + ";"):
        for j in range(i, -1, -1):
          if L[j].startswith("typedef"):
            return j + 1, i + 1
  elif lang == "h":
    for i, l in enumerate(L):
      if re.search(r"\b" + re.escape(name) + r"\(", l) or l.startswith("} " + name + ";"):
        if l.startswith("} "):
          for j in range(i, -1, -1):
            if L[j].startswith("typedef"):
              return j + 1, i + 1
        for j in range(i, len(L)):
          if L[j].rstrip().endswith(";"):
            return i + 1, j + 1
  elif lang == "py":
    pat = re.compile(r"^(\s*)(def|class) " + re.escape(name) + r"\b")
    for i, l in enumerate(L):
      mt = pat.match(l)
      if mt:
        ind = len(mt.group(1))
        end = i
        for j in range(i + 1, len(L)):
          if L[j].strip() == "":
            continue
          if (len(L[j]) - len(L[j].lstrip())) <= ind:
            break
          end = j
        return i + 1, end + 1
  elif lang == "js":
    pat = re.compile(r"^(\s*)(export )?(function|class) " + re.escape(name) + r"\b")
    for i, l in enumerate(L):
      mt = pat.match(l)
      if mt:
        close = mt.group(1) + "}"
        for j in range(i + 1, len(L)):
          if L[j] == close:
            return i + 1, j + 1
  sys.exit("build_docs: no definition of %s in %s" % (name, SRC[lang]))


def expand(m):
  kind, rest = m.group(1), m.group(2)
  if kind == "include":
    text = open(os.path.join(DOCS, rest)).read()
    text = re.sub(r"^<!--.*?-->\n", "", text)

    # Drop a leading license comment block (after any #! line) from code.
    #
    L = text.split("\n")
    head = ( [ L.pop(0) ] if (L and L[0].startswith("#!")) else [] )
    if L and ("SPDX-License-Identifier" in L[0]):
      while L and L[0].strip():
        L.pop(0)
      while L and (not L[0].strip()):
        L.pop(0)
    return "\n".join(head + L).rstrip("\n")
  name, _sep, snippet = rest.partition(":")
  lo, hi = find_def(kind, name)
  path = "../" + SRC[kind]
  if snippet:
    snippet = snippet.strip('"')
    L = lines_of(kind)
    for k in range(lo - 1, hi):
      if snippet in L[k]:
        return "[`%s`](%s#L%d)" % (snippet, path, k + 1)
    sys.exit("build_docs: %s not found in %s" % (snippet, name))
  return "[`%s`](%s#L%d-L%d)" % (name, path, lo, hi)


def main():
  srcdir = os.path.join(DOCS, "src")
  for f in sorted(os.listdir(srcdir)):
    if not f.endswith(".md"):
      continue
    text = open(os.path.join(srcdir, f)).read()
    out  = re.sub(r"\{\{(c|h|py|js|include):([^}]+)\}\}", expand, text)
    out  = out.replace("<!-- SPDX-License-Identifier: CC0-1.0 (see LICENSE) -->",
                       "<!-- SPDX-License-Identifier: CC0-1.0 (see LICENSE).  Generated from docs/src/%s by "
                       "docs/tools/build_docs.py; edit that file instead. -->" % f, 1)
    open(os.path.join(DOCS, f), "w").write(out)
    print("wrote docs/" + f)


if __name__ == "__main__":
  main()
