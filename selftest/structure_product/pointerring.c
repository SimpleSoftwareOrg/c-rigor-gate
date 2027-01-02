/* Three calls through pointers, one after the other, come back to the first function. */
struct ring_ops {
    int (*first)(int);
    int (*second)(long);
    int (*third)(char);
};

extern const struct ring_ops ring_table;

static int first(int count)
{
    return ring_table.second(count);
}

static int second(long count)
{
    return ring_table.third(count > 0 ? '1' : '0');
}

static int third(char digit)
{
    return ring_table.first(digit);
}

const struct ring_ops ring_table = { first, second, third };
