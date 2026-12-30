#!/bin/bash
# Installs the built plugins for this user and runs Apple's auval on each.
# Usage: tools/validate.sh <folder with .component files>. Only runs on a Mac.
set -uo pipefail
cd "$(dirname "$0")/.."
built=$1
installed="$HOME/Library/Audio/Plug-Ins/Components"
maker=$(python3 -c 'import json; print(json.load(open("brand.json"))["code"])')
failed=0

has_architecture() {
  lipo -archs "$1" | grep -q "$2"
}

install_component() {
  local component=$1
  local name
  name=$(basename "$component" .component)
  local binary="$component/Contents/MacOS/$name"
  if ! has_architecture "$binary" x86_64 || ! has_architecture "$binary" arm64; then
    echo "FAIL $name is not universal"
    failed=1
  fi
  codesign --force --sign - "$component" && ditto "$component" "$installed/$name.component"
}

# Prints the type and id that auval knows a plugin by.
auval_identity() {
  python3 - "$1" <<'PYTHON'
import json
import sys

plugin = json.load(open(sys.argv[1]))
types = {"effect": "aufx", "instrument": "aumu"}
print(types[plugin["type"]], plugin["id"])
PYTHON
}

validate() {
  local info=$1
  local name
  name=$(basename "$(dirname "$info")")
  local log="/tmp/auval-$name.log"
  local type id
  read -r type id <<<"$(auval_identity "$info")"
  if auval -strict -v "$type" "$id" "$maker" >"$log" 2>&1; then
    echo "ok   $name"
  else
    echo "FAIL $name"
    tail -60 "$log"
    failed=1
  fi
}

mkdir -p "$installed"
for component in "$built"/*.component; do
  install_component "$component"
done

# macOS keeps a list of installed plugins. Restarting its registrar makes it notice the new ones.
killall -9 AudioComponentRegistrar 2>/dev/null
sleep 3

count=0
for info in plugins/*/plugin.json; do
  validate "$info"
  count=$((count + 1))
done
if [ "$count" -eq 0 ]; then
  echo "FAIL nothing to test"
  exit 1
fi
exit $failed
