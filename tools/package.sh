#!/bin/bash
# Makes one installer part and one zip per plugin, then one installer that holds them all.
# The website joins the same installer parts, so visitors can pick any mix.
# Usage: tools/package.sh <folder with signed .component files> <output folder>
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p "$2"
out=$(cd "$2" && pwd)
built=$(cd "$1" && pwd)
identifier=$(python3 -c 'import json; print(json.load(open("brand.json"))["identifier"])')

make_installer_part() {
  local name=$1 version=$2 work
  work=$(mktemp -d)
  mkdir "$work/root"
  ditto "$built/$name.component" "$work/root/$name.component"

  # Without this, Installer puts the update wherever it last saw a copy, such as the Downloads folder.
  pkgbuild --analyze --root "$work/root" "$work/bundles.plist"
  plutil -replace 0.BundleIsRelocatable -bool NO "$work/bundles.plist"

  pkgbuild --root "$work/root" --component-plist "$work/bundles.plist" \
    --identifier "com.$identifier.installer.$name" --version "$version" \
    --install-location /Library/Audio/Plug-Ins/Components "$out/$name-$version.pkg"
}

make_zip() {
  local name=$1 version=$2 work
  work=$(mktemp -d)
  mkdir "$work/$name"
  ditto "$built/$name.component" "$work/$name/$name.component"
  cp INSTALL.txt "$work/$name/"
  cp "plugins/$name/CHANGELOG.md" "$work/$name/Changes.md"
  ditto -c -k --keepParent "$work/$name" "$out/$name-$version.zip"
}

parts=()
for info in plugins/*/plugin.json; do
  name=$(basename "$(dirname "$info")")
  version=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["version"])' "$info")
  make_installer_part "$name" "$version"
  make_zip "$name" "$version"
  parts+=("$out/$name-$version.pkg")
done

node website/pkg.js "$out/all-plugins.pkg" "${parts[@]}"
ls -l "$out"
