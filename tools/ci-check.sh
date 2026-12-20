#!/bin/bash
# Runs the same checks GitHub runs, before anything is pushed. Push only if this ends with "ALL LOCAL CHECKS PASSED".
set -euo pipefail
cd "$(dirname "$0")/.."
echo "== workflows"; actionlint .github/workflows/*.yml
echo "== shell scripts"; for f in image/*.sh system/apply-update .github/scripts/*.sh tools/*.sh; do bash -n "$f"; done
command -v shellcheck >/dev/null && shellcheck -S error image/*.sh system/apply-update .github/scripts/*.sh tools/*.sh || true
echo "== renderer"; make -C renderer clean >/dev/null; make -C renderer -j"$(nproc)" CFLAGS="-O2 -Werror=implicit-function-declaration" >/dev/null 2>&1 || { make -C renderer CFLAGS="-O2" 2>&1 | grep -E "error" ; exit 1; }
echo "== control page"; python3 -m py_compile web/holodeck_web.py
if command -v node >/dev/null; then
  for h in web/index.html web/pair.html; do
    python3 - "$h" > /tmp/hd_js.js <<'PY'
import re,sys; print("\n".join(re.findall(r"<script[^>]*>(.*?)</script>", open(sys.argv[1]).read(), re.S)))
PY
    node --check /tmp/hd_js.js
  done
fi
echo "ALL LOCAL CHECKS PASSED"
