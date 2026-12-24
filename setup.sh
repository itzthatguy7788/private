#!/usr/bin/env bash
# Vendors Dobby. Pin a commit you have tested: cd third_party/Dobby && git checkout <commit>
set -e
[ -d third_party/Dobby ] || git clone https://github.com/jmpews/Dobby third_party/Dobby
echo "Dobby ready. Next: open this folder in Android Studio (creates gradlew + local.properties), then ./gradlew assembleDebug"
