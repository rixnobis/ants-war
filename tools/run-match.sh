#!/bin/sh
# usage: tools/run-match.sh --redux <pcsx-redux> --seed <s> --out <replay.jsonl> [--max-ticks N] <a.ps-exe> <b.ps-exe> [...]
# Builds the Lua config, then runs the engine inside Redux. The config goes in a temporary file that
# is loaded with -dofile before the engine, because Redux runs -dofile files before -exec snippets.
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
redux=
seed=
out=
max_ticks=
while [ $# -gt 0 ]; do
  case "$1" in
    --redux) redux=$2; shift 2 ;;
    --seed) seed=$2; shift 2 ;;
    --out) out=$2; shift 2 ;;
    --max-ticks) max_ticks=$2; shift 2 ;;
    --) shift; break ;;
    -*) echo "unknown option $1" >&2; exit 2 ;;
    *) break ;;
  esac
done
if [ -z "$redux" ] || [ -z "$seed" ] || [ -z "$out" ] || [ $# -lt 1 ]; then
  echo "usage: $0 --redux <pcsx-redux> --seed <s> --out <replay.jsonl> [--max-ticks N] <a.ps-exe> <b.ps-exe> [...]" >&2
  exit 2
fi

# Lua long-string literal that survives any content.
lq() { printf '[==[%s]==]' "$1"; }

cfg=$(mktemp)
trap 'rm -f "$cfg"' EXIT
{
  printf 'ANTS_CONFIG = {\n  seed = %s,\n  out = %s,\n  engine_dir = %s,\n' "$(lq "$seed")" "$(lq "$out")" "$(lq "$root/engine")"
  [ -n "$max_ticks" ] && printf '  max_ticks = %s,\n' "$max_ticks"
  printf '  colonies = {\n'
  for exe in "$@"; do
    sum=$(sha256sum "$exe" | cut -d' ' -f1)
    name=$(basename "$exe" .ps-exe)
    printf '    { name = %s, exe_path = %s, sha256 = "%s" },\n' "$(lq "$name")" "$(lq "$exe")" "$sum"
  done
  printf '  },\n}\n'
} > "$cfg"

"$redux" -no-ui -interpreter -stdout -dofile "$cfg" -dofile "$root/engine/main.lua"
