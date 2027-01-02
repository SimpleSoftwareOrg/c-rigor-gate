set -eu
# A test program defines a name of the C library that a link takes from an archive, and its policy entry lists no exports.
cat > hook.txt <<'H'

int mknodat(int directory, const char *path, unsigned mode, const unsigned long *device);
int mknodat(int directory, const char *path, unsigned mode, const unsigned long *device) {
    return directory > 0 && path != NULL && mode > 0U && device != NULL;
}
H
sed -i '/#include "util.h"/r hook.txt' util/util_test.c
unlink hook.txt
