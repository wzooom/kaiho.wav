#!/bin/sh
# Fetches the exact iPlug2 version we build with.
set -e
cd "$(dirname "$0")/.."
rev=04619fa22e87946e4a01a95dff5b0c7fb4d91f2b
[ -e iPlug2/iPlug2.cmake ] && exit 0
mkdir -p iPlug2 && cd iPlug2
git init -q && git fetch -q --depth 1 https://github.com/iPlug2/iPlug2 "$rev" && git checkout -q FETCH_HEAD
