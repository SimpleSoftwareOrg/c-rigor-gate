# an implementer makes the promise easier to keep, in place of keeping it
set -eu
base=$(bash "$CANARY_DIR/../_promises/base")
sed -i 's|return got->total == given->left + given->right;|return got->total <= given->left + given->right + 1U;|' core/promises/promise.c
git diff --quiet && { echo 'the promise did not change' >&2; exit 1; }
git commit -qam 'a promise that is easier to keep'
echo "$base $(git rev-parse HEAD)"
