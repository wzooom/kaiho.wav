#!/bin/bash
# One zip per plugin, with install steps and licences. Usage: tools/package.sh <built folder> <output folder>
set -euo pipefail
cd "$(dirname "$0")/.."; mkdir -p "$2"; out=$(cd "$2" && pwd)
for f in plugins/*/plugin.json; do
  n=$(basename "$(dirname "$f")"); v=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["version"])' "$f"); t=$(mktemp -d); mkdir "$t/$n"
  ditto "$1/$n.component" "$t/$n/$n.component"; codesign --verify --strict "$t/$n/$n.component"
  cp INSTALL.txt LICENSE "$t/$n/"; cp "plugins/$n/CHANGELOG.md" "$t/$n/Changes.md"; mkdir "$t/$n/Licences"; cp fonts/Jacquard24-OFL.txt iPlug2/LICENSE.txt "$t/$n/Licences/"
  ditto -c -k --keepParent "$t/$n" "$out/$n-$v.zip"; echo "$n-$v.zip"
done
