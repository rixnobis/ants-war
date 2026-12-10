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

# No string from the command line or from a file name is ever spliced into Lua source. Every value is
# hex-encoded; engine/config.lua decodes it with a strict parser. The only text placed in Lua source
# is the hex/key text itself, which cannot contain a quote or a bracket.
hex() { printf '%s' "$1" | od -An -v -tx1 | tr -d ' \n'; }

case "$max_ticks" in
  *[!0-9]*) echo "--max-ticks must be a number" >&2; exit 2 ;;
esac

cfg=$(mktemp)
trap 'rm -f "$cfg"' EXIT
{
  printf 'ANTS_CONFIG_TEXT = [==[\n'
  printf 'seed=%s\nout=%s\nengine_dir=%s\n' "$(hex "$seed")" "$(hex "$out")" "$(hex "$root/engine")"
  [ -n "$max_ticks" ] && printf 'max_ticks=%s\n' "$(hex "$max_ticks")"
  for exe in "$@"; do
    sum=$(sha256sum < "$exe" | cut -d' ' -f1)
    name=$(basename -- "$exe" .ps-exe; echo x)   # sentinel keeps a trailing newline of the name
    name=${name%x}; name=${name%?}
    printf 'colony=%s:%s:%s\n' "$(hex "$name")" "$(hex "$exe")" "$(hex "$sum")"
  done
  printf ']==]\n'
} > "$cfg"

"$redux" -no-ui -interpreter -stdout -dofile "$cfg" -dofile "$root/engine/main.lua"
