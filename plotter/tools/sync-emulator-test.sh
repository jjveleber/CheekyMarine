#!/usr/bin/env bash
# Runs tst_sync_emulator against wa-creel's real Firestore and Storage rules in the Firebase emulators.
# The rules, indexes and emulator config come from wa-creel's origin/main (read with git show, never changed)
# into <build>/sync-emulator/, and the emulators run from there, so their logs stay in the build dir.
# Usage: plotter/tools/sync-emulator-test.sh [build dir]   (default: build-plotter at the repo root)
# Needs java and node on PATH and wa-creel's node_modules (its firebase CLI).
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
build="$(cd "${1:-$repo/build-plotter}" && pwd)"
creel="${WA_CREEL:-$HOME/projects/wa-creel}"
firebase="$creel/node_modules/.bin/firebase"
test_bin="$build/plotter/tst_sync_emulator"

[ -x "$test_bin" ] || { echo "No $test_bin: build the plotter tests first" >&2; exit 2; }
[ -x "$firebase" ] || { echo "No firebase CLI at $firebase" >&2; exit 2; }

work="$build/sync-emulator"
mkdir -p "$work"
for f in firestore.rules firestore.indexes.json storage.rules; do
    git -C "$creel" show "origin/main:$f" > "$work/$f"
done
# wa-creel's firebase.json without its functions (the plotter calls none of them in this test).
git -C "$creel" show origin/main:firebase.json | node -e '
    let s = ""; process.stdin.on("data", d => s += d).on("end", () => {
        const c = JSON.parse(s);
        delete c.functions;
        delete c.emulators.functions;
        process.stdout.write(JSON.stringify(c, null, 2) + "\n");
    })' > "$work/firebase.json"

cd "$work"
export CM_FIREBASE_EMULATOR=1
export QT_QPA_PLATFORM=offscreen
"$firebase" emulators:exec --project demo-wa-creel --only auth,firestore,storage "$test_bin"
