#!/usr/bin/env bash
# File: tests/corpus/dl_module/build.sh
# Purpose: Build the dl_module host and its two extension modules, which live in modules/ beside it and are not linked into it
# Author: Akilesh
# Date: 2026-12-01
#
# Usage: build.sh <output-dir>
# The host exports host_register to the modules (-rdynamic) and finds them from /proc/self/exe, as Ruby finds its extensions.

set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "usage: $0 <output-dir>" >&2
  exit 2
fi

out="$1"
src="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
common=(-O2 -Wall -Wextra -Werror -fstack-protector-all -mno-red-zone -fcf-protection=none
  -fno-builtin -fno-tree-loop-distribute-patterns)

mkdir -p "$out/modules"
for module in alpha beta; do
  gcc "${common[@]}" -fPIC -shared -Wl,-z,now -o "$out/modules/ext_$module.so" "$src/ext_$module.c"
done
gcc "${common[@]}" -fPIE -pie -rdynamic -o "$out/dl_module" "$src/main.c" -ldl
