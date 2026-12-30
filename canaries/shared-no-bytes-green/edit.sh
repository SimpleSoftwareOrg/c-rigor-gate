set -eu
# A shared object without the library of its bytes, inside its size: nothing else of the product builds it.
sed -i '1s/"c_library", "c_test"/"c_library", "c_shared", "c_test"/' core/BUCK
printf '\nc_shared(name = "core_file", deps = [":core"], symbol = "core_add", max_bytes = 65536, bytes = False)\n' >> core/BUCK
grep -q '^load.*"c_shared"' core/BUCK
