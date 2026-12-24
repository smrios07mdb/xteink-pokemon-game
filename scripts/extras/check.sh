#!/usr/bin/env bash
# Runs the host tests the way the extras-tests job in .github/workflows/extras-checks.yml does:
# i18n headers, CMake, every Pokemon test program, then the Pokemon tests that only ctest knows.
# Keep the two in step. Runs on macOS (bash 3.2) and Linux.
#
# Usage: scripts/extras/check.sh [build-dir]     (default: build/extras-tests, ignored by git)
set -euo pipefail

cd "$(dirname "$0")/../.."
build=${1:-build/extras-tests}
jobs=$(getconf _NPROCESSORS_ONLN)
list="$build/pokemon-targets.txt"

python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n/
cmake -S test -B "$build" -DCMAKE_BUILD_TYPE=Release

# Asks CMake for the targets, so a new Pokemon test runs without an edit here.
cmake --build "$build" --target help \
  | sed -E 's/^\.\.\. //; s/[: ].*$//' \
  | grep -E '^(Pokemon[A-Za-z0-9_]*|ReaderDrawerModelTest)$' \
  | sort -u > "$list"
grep -qx PokemonDrawerButtonTest "$list"
grep -qx ReaderDrawerModelTest "$list"
echo "$(wc -l < "$list" | tr -d ' ') targets"
# shellcheck disable=SC2046 # one word per target name
cmake --build "$build" -j "$jobs" --target $(cat "$list")

# Skipped by name, as in CI:
#   PokemonArtPackTest    packages the art pack, which is not in git
#   PokemonEffectArtTest  draws art with PIL
skip='PokemonArtPackTest|PokemonEffectArtTest'
failed=""
count=0
# Every built target except helpers that are not tests (PokemonExtrasGateDump).
while read -r name; do
  program=$(find "$build" -type f -name "$name" -perm -u+x -print -quit)
  count=$((count + 1))
  echo "== $name"
  if [ -z "$program" ] || ! (cd "$(dirname "$program")" && "./$name" < /dev/null); then
    failed="$failed $name"
  fi
  skip="$skip|$name"
done < <(grep -E 'Test$' "$list")
# What is left in ctest under the same prefix: the Python tests, which have no target.
ctest --test-dir "$build" -R '^Pokemon' -E "^($skip)\$" \
  --output-on-failure --no-tests=error || failed="$failed ctest(see-above)"

if [ -n "$failed" ]; then
  echo "Failed:$failed" >&2
  exit 1
fi
echo "All $count test programs and the ctest scripts passed."
