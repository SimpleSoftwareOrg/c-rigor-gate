int assume_value(int value) {
    __CPROVER_assume(value > 0);
    return value;
}
