#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { name_capacity = 32, usage_status = 2, directory_status = 3, stop_status = 4, expected_arguments = 4 };

static long exchange_names(int directory, int count)
{
    char file_name[name_capacity];
    char link_name[name_capacity];
    long exchanges = 0;
    for (int index = 0; index < count; index++) {
        snprintf(file_name, sizeof file_name, "f%d", index);
        snprintf(link_name, sizeof link_name, "l%d", index);
        if (renameat2(directory, file_name, directory, link_name, RENAME_EXCHANGE) == 0) {
            exchanges++;
        }
    }
    return exchanges;
}

static int keep_racing(const char *stop_path)
{
    errno = 0;
    if (access(stop_path, F_OK) == 0) {
        return 0;
    }
    if (errno == ENOENT) {
        return 1;
    }
    fprintf(stderr, "buck2_auto_racer: cannot check %s: %s\n", stop_path, strerror(errno));
    return -1;
}

int main(int argument_count, char **arguments)
{
    if (argument_count != expected_arguments) {
        return usage_status;
    }
    int directory = open(arguments[1], O_RDONLY | O_DIRECTORY);
    if (directory < 0) {
        return directory_status;
    }
    int count = atoi(arguments[2]);
    const char *stop_path = arguments[3];
    long exchanges = 0;
    int racing = 1;
    do {
        exchanges += exchange_names(directory, count);
        racing = keep_racing(stop_path);
    } while (racing > 0);
    close(directory);
    printf("exchanges %ld\n", exchanges);
    return racing < 0 ? stop_status : 0;
}
