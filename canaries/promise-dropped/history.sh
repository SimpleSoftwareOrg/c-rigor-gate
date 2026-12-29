# a promise-author deletes the promise with its target
set -eu
base=$(bash "$CANARY_DIR/../_promises/base")
git rm -rq core/promises
git commit -qm 'no promise'
echo "$base $(git rev-parse HEAD)"
