#!/bin/bash
# Adds the licence texts to each built plugin and signs it, without an Apple account.
# Usage: tools/sign.sh <folder with .component files>
set -euo pipefail
cd "$(dirname "$0")/.."

for component in "$1"/*.component; do
  licences="$component/Contents/Resources/Licences"
  mkdir -p "$licences"
  cp LICENSE "$licences/kaiho.wav.txt"
  cp iPlug2/LICENSE.txt "$licences/iPlug2.txt"
  cp fonts/Jacquard24-OFL.txt fonts/HostGrotesk-OFL.txt "$licences/"
  codesign --force --sign - "$component"
  codesign --verify --strict "$component"
done
