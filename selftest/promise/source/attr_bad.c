static void cleanup_function(int *value) {
    (void)value;
}

void attribute_bad(void) {
    int value __attribute__((cleanup(cleanup_function))) = 0;
    (void)value;
}
