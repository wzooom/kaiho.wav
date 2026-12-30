#!/bin/bash
# Checks code formatting. Usage: tools/lint.sh, or tools/lint.sh --fix to correct it.
# Needs clang-format 18, ruff and prettier 3.
set -uo pipefail
cd "$(dirname "$0")/.."

mapfile -t cpp_files < <(git ls-files --cached --others --exclude-standard '*.h' '*.cpp')
failed=0

if [ "${1:-}" = "--fix" ]; then
  clang-format -i "${cpp_files[@]}" || failed=1
  ruff check --fix . || failed=1
  ruff format . || failed=1
  prettier --write --log-level warn . || failed=1
else
  clang-format --dry-run -Werror "${cpp_files[@]}" || failed=1
  ruff check . || failed=1
  ruff format --check . || failed=1
  prettier --check . || failed=1
fi
exit $failed
