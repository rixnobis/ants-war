#!/bin/sh
# usage: tools/beacon-seed.sh <round> <match-index>
#        tools/beacon-seed.sh --round-at <ISO time>
# Derives a match seed from the drand mainnet beacon (League of Entropy, chained default chain):
#   seed = lowercase hex sha256 of "ants-war/v0/" + randomness + "/" + match-index
# The round and its randomness go to stderr so the derivation can be audited. Any network or
# format error is fatal: there is no local fallback.
# ANTS_DRAND_BASE overrides the endpoint (the test suite points it at file:// fixtures).
set -eu

base=${ANTS_DRAND_BASE:-https://api.drand.sh}
chain_hash=8990e7a9aaed2ffed73dbd7092123d6f289930540d7651336225dc172e51b2ce

die() { echo "beacon-seed: $*" >&2; exit 1; }

fetch() {
  out=$(curl -fsS --max-time 20 "$1") || die "cannot fetch $1"
  [ -n "$out" ] || die "empty response from $1"
  printf '%s' "$out"
}

# jget <json> <key> prints a top-level string or number value, nothing if absent.
jget() {
  printf '%s' "$1" | tr -d '\n' | sed -n 's/.*"'"$2"'" *: *"\{0,1\}\([A-Za-z0-9]*\)"\{0,1\}[,}].*/\1/p'
}

is_uint() { case "$1" in ''|*[!0-9]*) return 1 ;; esac; }

usage() {
  echo "usage: $0 <round> <match-index>" >&2
  echo "       $0 --round-at <ISO time>" >&2
  exit 2
}

[ $# -ge 1 ] || usage

if [ "$1" = "--round-at" ]; then
  [ $# -eq 2 ] || usage
  t=$(date -u -d "$2" +%s 2>/dev/null) || die "cannot parse time: $2"
  info=$(fetch "$base/info")
  hash=$(jget "$info" hash)
  genesis=$(jget "$info" genesis_time)
  period=$(jget "$info" period)
  [ "$hash" = "$chain_hash" ] || die "unexpected chain hash '$hash' (expected $chain_hash)"
  is_uint "$genesis" && is_uint "$period" && [ "$period" -gt 0 ] || die "bad chain info"
  if [ "$t" -le "$genesis" ]; then
    round=1
  else
    # round r is published at genesis + (r - 1) * period; take the first with that time >= t
    round=$(( (t - genesis + period - 1) / period + 1 ))
  fi
  echo "beacon-seed: genesis_time=$genesis period=$period time=$t" >&2
  echo "$round"
  exit 0
fi

[ $# -eq 2 ] || usage
round=$1
idx=$2
is_uint "$round" && [ "$round" -ge 1 ] || die "round must be a positive integer"
is_uint "$idx" || die "match-index must be a non-negative integer"
round=$((round + 0))
idx=$((idx + 0))

body=$(fetch "$base/$chain_hash/public/$round")
got=$(jget "$body" round)
rand=$(jget "$body" randomness)
[ "$got" = "$round" ] || die "asked for round $round, got '$got'"
case "$rand" in
  *[!0-9a-f]*|'') die "randomness is not lowercase hex" ;;
esac
[ ${#rand} -eq 64 ] || die "randomness is not 32 bytes"

echo "beacon-seed: round=$got randomness=$rand match-index=$idx" >&2
printf '%s' "ants-war/v0/$rand/$idx" | sha256sum | cut -d' ' -f1
