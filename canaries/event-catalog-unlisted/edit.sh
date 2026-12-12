set -eu
# An event catalog that catalogs.toml does not list, in the product code of //core: test code that no product target reaches is skipped (#516).
cat >> core/core.c <<'EOT'

typedef struct {
    const char *name;
} ev_catalog;

const ev_catalog core_events = {"core.events"};
EOT
grep -q '^const ev_catalog core_events = {' core/core.c
