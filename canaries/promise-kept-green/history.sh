# an implementer changes the module and leaves its promise alone
set -eu
base=$(bash "$CANARY_DIR/../_promises/base")
printf '\n/* the module has a new remark */\n' >> core/core.c
git commit -qam 'the module'
echo "$base $(git rev-parse HEAD)"
