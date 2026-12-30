#!/usr/bin/env bash
# Build from an isolated copy. Blood links the native frontend via its C ABI.
set -euo pipefail
export BLOOD_CPU=generic TILEWOOD_EPHEMERAL=1
cd "$(dirname "$0")/.."
root=$PWD
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/native" "$work/dist"
cp ./*.blood "$work/"
cp native/{posix.h,fixture.py} "$work/native/"
tool=$(dirname "$(command -v blood)")
if [ ! -f "$tool/LICENSE" ]; then tool=$(cd "$tool/.." && pwd); fi
mkdir "$work/dist/docs"
cp docs/compare.png "$work/dist/docs/"
cp LICENSE README.md README.ru.md preview.png "$tool"/{UNICODE-LICENSE.txt,THIRD-PARTY-NOTICES.md} "$work/dist/"
cp "$tool/LICENSE" "$work/dist/BLOOD-LICENSE.txt"
cd "$work"
case "$(uname -s)" in
  Darwin)
    target=macos-arm64
    cp "$root/native/cocoa.m" native/
    clang -Wall -O2 -fobjc-arc -c native/cocoa.m -o platform.o
    ;;
  Linux)
    arch=$(uname -m)
    if [ "$arch" = aarch64 ]; then arch=arm64; fi
    target=linux-$arch
    cp "$root/native/gtk.c" native/
    cc -std=c11 -Wall -O2 $(pkg-config --cflags gtk+-3.0) -c native/gtk.c -o platform.o
    ;;
  *) exit 2 ;;
esac
ar rcs native/libtwplatform.a platform.o
blood check --all-errors
blood lint
blood test
blood test --release
blood build --release -o Tilewood
if [ "$target" = macos-arm64 ]; then
    app=dist/Tilewood.app/Contents
    mkdir -p "$app/MacOS"
    cp "$root/native/Info.plist" "$app/"
    cp Tilewood "$app/MacOS/"
    codesign --force --sign - dist/Tilewood.app
    codesign --verify --strict dist/Tilewood.app
    python3 native/fixture.py "$app/MacOS/Tilewood"
else
    cp Tilewood dist/
    xvfb-run -a python3 native/fixture.py dist/Tilewood
fi
COPYFILE_DISABLE=1 tar -czf "$root/Tilewood-1.2.1-$target.tar.gz" -C dist .
