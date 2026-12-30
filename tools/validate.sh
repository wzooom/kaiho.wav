#!/bin/bash
# Installs an installer the way a visitor would, then runs Apple's auval on every plugin.
# Usage: tools/validate.sh <installer.pkg>
set -uo pipefail
cd "$(dirname "$0")/.."
installed="$HOME/Library/Audio/Plug-Ins/Components"
maker=$(python3 -c 'import json; print(json.load(open("brand.json"))["code"])')
failed=0

fail() {
  echo "FAIL $1"
  failed=1
}

# Browsers mark downloads as quarantined. If installed plugins kept the mark, macOS would ask about each one.
xattr -w com.apple.quarantine "0081;00000000;Safari;" "$1" || fail "could not mark the installer as downloaded"
pkgutil --expand "$1" "$(mktemp -d)/contents" || fail "macOS cannot read the installer"
installer -pkg "$1" -target CurrentUserHomeDirectory || fail "the installer did not run"
xattr -lr "$installed" | grep quarantine && fail "installed plugins are still quarantined"

killall -9 AudioComponentRegistrar 2>/dev/null
sleep 3

for info in plugins/*/plugin.json; do
  name=$(basename "$(dirname "$info")")
  read -r type id <<< "$(python3 -c '
import json, sys
plugin = json.load(open(sys.argv[1]))
print({"effect": "aufx", "instrument": "aumu"}[plugin["type"]], plugin["id"])' "$info")"

  binary="$installed/$name.component/Contents/MacOS/$name"
  lipo "$binary" -verify_arch x86_64 arm64 || fail "$name does not support both kinds of Mac"

  log="/tmp/auval-$name.log"
  if auval -strict -v "$type" "$id" "$maker" > "$log" 2>&1; then
    echo "ok   $name"
  else
    fail "$name"
    tail -60 "$log"
  fi
done
exit $failed
