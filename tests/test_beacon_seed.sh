#!/bin/sh
# Offline test of tools/beacon-seed.sh against file:// fixtures. Run: sh tests/test_beacon_seed.sh
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
chain=8990e7a9aaed2ffed73dbd7092123d6f289930540d7651336225dc172e51b2ce
rand=a40d3e0e7e3c71f28b7da2fd339f47f0bcf10910309f5253d7c323ec8cea3212
mkdir -p "$tmp/$chain/public"
printf '{"public_key":"00","period":30,"genesis_time":1595431050,"hash":"%s","groupHash":"00"}' "$chain" > "$tmp/info"
printf '{"round":1000,"randomness":"%s","signature":"00"}' "$rand" > "$tmp/$chain/public/1000"
printf '{"round":999,"randomness":"%s","signature":"00"}' "$rand" > "$tmp/$chain/public/1001"
export ANTS_DRAND_BASE="file://$tmp"
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: expected '$3', got '$2'"; fail=1; fi; }

want=$(printf '%s' "ants-war/v0/$rand/7" | sha256sum | cut -d' ' -f1)
check seed "$("$root/tools/beacon-seed.sh" 1000 7 2>/dev/null)" "$want"
check seed-stderr "$("$root/tools/beacon-seed.sh" 1000 7 2>&1 >/dev/null)" "beacon-seed: round=1000 randomness=$rand match-index=7"
check round-at-genesis "$("$root/tools/beacon-seed.sh" --round-at @1595431050 2>/dev/null)" 1
check round-at-exact "$("$root/tools/beacon-seed.sh" --round-at @1595431080 2>/dev/null)" 2
check round-at-after "$("$root/tools/beacon-seed.sh" --round-at @1595431081 2>/dev/null)" 3

"$root/tools/beacon-seed.sh" 1001 0 >/dev/null 2>&1; check wrong-round-fails $? 1
"$root/tools/beacon-seed.sh" 1002 0 >/dev/null 2>&1; check missing-round-fails $? 1
"$root/tools/beacon-seed.sh" 1000 x >/dev/null 2>&1; check bad-index-fails $? 1
"$root/tools/beacon-seed.sh" 1000 >/dev/null 2>&1; check usage-fails $? 2
ANTS_DRAND_BASE=file:///nonexistent "$root/tools/beacon-seed.sh" 1000 0 >/dev/null 2>&1; check network-fails $? 1
exit $fail
