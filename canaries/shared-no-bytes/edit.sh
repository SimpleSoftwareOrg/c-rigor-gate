set -eu
# The same object, larger than it may be. No test and no facts read it, so only the grade itself can build it.
sed -i '1s/"c_library", "c_test"/"c_library", "c_shared", "c_test"/' core/BUCK
printf '\nc_shared(name = "core_file", deps = [":core"], symbol = "core_add", max_bytes = 1024, bytes = False)\n' >> core/BUCK
grep -q '^load.*"c_shared"' core/BUCK
