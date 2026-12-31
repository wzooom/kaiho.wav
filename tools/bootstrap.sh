#!/bin/sh
# Fetches the exact iPlug2 version we build with, unless it is already here.
set -e
cd "$(dirname "$0")/.."
revision=04619fa22e87946e4a01a95dff5b0c7fb4d91f2b

if [ -e iPlug2/iPlug2.cmake ]; then
  exit 0
fi

mkdir -p iPlug2
cd iPlug2
git init -q
git fetch -q --depth 1 https://github.com/iPlug2/iPlug2 "$revision"
git checkout -q FETCH_HEAD
