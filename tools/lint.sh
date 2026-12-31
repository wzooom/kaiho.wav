#!/bin/bash
# Checks code formatting. Usage: tools/lint.sh, or tools/lint.sh --fix to correct it.
# Needs clang-format 18, ruff and prettier 3.
set -uo pipefail
cd "$(dirname "$0")/.."

failed=0

format_cpp() {
  git ls-files -z --cached --others --exclude-standard '*.h' '*.cpp' | xargs -0 clang-format "$@"
}

if [ "${1:-}" = "--fix" ]; then
  format_cpp -i || failed=1
  ruff check --fix . || failed=1
  ruff format . || failed=1
  prettier --write --log-level warn . || failed=1
else
  format_cpp --dry-run -Werror || failed=1
  ruff check . || failed=1
  ruff format --check . || failed=1
  prettier --check . || failed=1
fi
exit $failed
