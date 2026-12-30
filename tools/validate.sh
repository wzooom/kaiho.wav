#!/bin/bash
# Installs the built plugins for this user and runs Apple's auval on each. Usage: tools/validate.sh <folder with .component files>
set -uo pipefail
cd "$(dirname "$0")/.."
dest="$HOME/Library/Audio/Plug-Ins/Components"; mkdir -p "$dest"; bad=0; seen=0
maker=$(python3 -c 'import json; print(json.load(open("brand.json"))["code"])')
for c in "$1"/*.component; do
  n=$(basename "$c" .component); lipo -archs "$c/Contents/MacOS/$n" | grep -q x86_64 && lipo -archs "$c/Contents/MacOS/$n" | grep -q arm64 || { echo "FAIL $n is not universal"; bad=1; }
  codesign --force --sign - "$c" && ditto "$c" "$dest/$n.component"
done
killall -9 AudioComponentRegistrar 2>/dev/null; sleep 3
for f in plugins/*/plugin.json; do
  n=$(basename "$(dirname "$f")"); seen=$((seen + 1))
  read -r type id <<< "$(python3 -c 'import json,sys; p=json.load(open(sys.argv[1])); print({"effect":"aufx","instrument":"aumu"}[p["type"]], p["id"])' "$f")"
  if auval -strict -v "$type" "$id" "$maker" > "/tmp/auval-$n.log" 2>&1; then echo "ok   $n"; else echo "FAIL $n"; tail -60 "/tmp/auval-$n.log"; bad=1; fi
done
[ "$seen" -gt 0 ] || { echo "FAIL nothing to test"; exit 1; }
exit $bad
