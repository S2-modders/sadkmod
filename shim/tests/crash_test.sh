#!/bin/sh
# The crash report outside the game under Wine (Makefile: make test). Each scenario of crash_test.cpp runs in a fresh
# folder build/crashroot (bin\, mods\crashmod\, dumps\); crash_check.py checks what it left.
set -e
cd "$(dirname "$0")/../build"
# old-*: the same with a mod built without frame pointers (before sadkmod kept them)
# full-*, none-*: the same with Dump = full / none in bin\wsock32_shim.ini (otherwise the shim writes it: small)
for s in clean mod native called thread old-mod old-called full-native none-native; do
    rm -rf crashroot
    mkdir -p crashroot/bin crashroot/mods/crashmod
    cp crash_test.exe crashroot/bin/
    case $s in old-*) cp crash_mod_old.dll crashroot/mods/crashmod/mod.dll ;; *) cp crash_mod.dll crashroot/mods/crashmod/mod.dll ;; esac
    dump=small
    case $s in full-* | none-*) dump=${s%%-*}; printf '[CrashReport]\r\nDump = %s\r\n' $dump > crashroot/bin/wsock32_shim.ini ;; esac
    what=${s#*-}
    case $s in clean | mod | native | called | thread) what=$s ;; esac
    WINEDEBUG=-all timeout 300 wine crashroot/bin/crash_test.exe $what > crashroot/stdout.txt 2>&1 || true
    python3 -I ../tests/crash_check.py crashroot $what $dump
done
echo "crash report: all scenarios passed"
