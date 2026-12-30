#!/bin/bash
# Makes one zip per plugin, with install steps and licences.
# Usage: tools/package.sh <built folder> <output folder>. Only runs on a Mac.
set -euo pipefail
cd "$(dirname "$0")/.."
built=$1
mkdir -p "$2"
out=$(cd "$2" && pwd)

version_of() {
  python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["version"])' "$1"
}

package() {
  local name=$1
  local version
  version=$(version_of "plugins/$name/plugin.json")
  local work
  work=$(mktemp -d)
  local folder="$work/$name"

  mkdir "$folder"
  ditto "$built/$name.component" "$folder/$name.component"
  codesign --verify --strict "$folder/$name.component"
  cp INSTALL.txt LICENSE "$folder/"
  cp "plugins/$name/CHANGELOG.md" "$folder/Changes.md"
  mkdir "$folder/Licences"
  cp fonts/Jacquard24-OFL.txt iPlug2/LICENSE.txt "$folder/Licences/"

  ditto -c -k --keepParent "$folder" "$out/$name-$version.zip"
  echo "$name-$version.zip"
}

for info in plugins/*/plugin.json; do
  package "$(basename "$(dirname "$info")")"
done
