#!/bin/sh
# usage: tools/run-match.sh --redux <pcsx-redux> --seed <s> [--out <replay.jsonl[.gz]>] [--log-dir <dir>]
#                           [--max-ticks N] <a.ps-exe> <b.ps-exe> [...]
# Plays one match and prints its result, its score line and the sha256 of the replay.
# --redux defaults to $REDUX. With --log-dir, what each colony wrote with ants_log or ants_printf goes
# in <dir>/colony1.log, <dir>/colony2.log and so on, in the order of the command line.
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
redux=${REDUX:-}
seed=
out=
log_dir=
max_ticks=
swap=
usage() {
  sed -n '2,3s/^# *//p' "$0" >&2
  exit 2
}
while [ $# -gt 0 ]; do
  case "$1" in
    --redux) redux=$2; shift 2 ;;
    --seed) seed=$2; shift 2 ;;
    --out) out=$2; shift 2 ;;
    --log-dir) log_dir=$2; shift 2 ;;
    --max-ticks) max_ticks=$2; shift 2 ;;
    --swap) swap=$2; shift 2 ;;       # "map" or "copy", see engine/antmem.lua; for tests
    --) shift; break ;;
    -*) echo "unknown option $1" >&2; usage ;;
    *) break ;;
  esac
done
[ -n "$redux" ] && [ -n "$seed" ] && [ $# -ge 1 ] || usage
case "$max_ticks" in
  *[!0-9]*) echo "--max-ticks must be a number" >&2; exit 2 ;;
esac

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM

# No string from the command line or from a file name is ever spliced into Lua source. Every value is
# hex-encoded; engine/config.lua decodes it with a strict parser. The only text placed in Lua source
# is the hex/key text itself, which cannot contain a quote or a bracket.
hex() { printf '%s' "$1" | od -An -v -tx1 | tr -d ' \n'; }

replay=$tmp/replay.jsonl
[ -n "$log_dir" ] && mkdir -p "$log_dir"
{
  printf 'ANTS_CONFIG_TEXT = [==[\n'
  printf 'seed=%s\nout=%s\nengine_dir=%s\n' "$(hex "$seed")" "$(hex "$replay")" "$(hex "$root/engine")"
  [ -n "$max_ticks" ] && printf 'max_ticks=%s\n' "$(hex "$max_ticks")"
  [ -n "$log_dir" ] && printf 'log_dir=%s\n' "$(hex "$log_dir")"
  [ -n "$swap" ] && printf 'swap=%s\n' "$(hex "$swap")"
  for exe in "$@"; do
    [ -r "$exe" ] || { echo "cannot read $exe" >&2; exit 2; }
    sum=$(sha256sum < "$exe" | cut -d' ' -f1)
    name=$(basename -- "$exe" .ps-exe; echo x)   # sentinel keeps a trailing newline of the name
    name=${name%x}; name=${name%?}
    printf 'colony=%s:%s:%s\n' "$(hex "$name")" "$(hex "$exe")" "$(hex "$sum")"
  done
  printf ']==]\n'
} > "$tmp/config.lua"

# Redux runs -dofile files in order. The portable directory keeps the run away from the user's own
# Redux settings, which it would otherwise read at the start and write at the end.
mkdir "$tmp/redux"
status=0
"$redux" -no-ui -interpreter -stdout -portable "$tmp/redux" -dofile "$tmp/config.lua" \
  -dofile "$root/engine/main.lua" > "$tmp/stdout" 2>&1 < /dev/null || status=$?
if [ "$status" -ne 0 ] || ! grep -aq '^result ' "$tmp/stdout"; then
  grep -a 'ants engine error' "$tmp/stdout" >&2 || cat "$tmp/stdout" >&2
  exit 1
fi
if [ -f "$replay" ] && [ -n "$out" ]; then
  case "$out" in
    *.gz) gzip -9n < "$replay" > "$out" ;;
    *) cp "$replay" "$out" ;;
  esac
fi
grep -aE '^(result|score) ' "$tmp/stdout"
if [ -f "$replay" ]; then
  echo "replay sha256=$(sha256sum < "$replay" | cut -d' ' -f1)"
fi
