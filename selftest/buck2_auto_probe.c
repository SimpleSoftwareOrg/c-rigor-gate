#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <netinet/in.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/prctl.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

enum {
    probe_key = 0x62326170,
    probe_port = 39377,
    probe_mode = 0666,
    segment_size = 4096,
    file_count = 4,
    usage_status = 2,
    stop_open_status = 4,
    stop_read_status = 5,
    socket_failed_status = 6,
    death_signal_status = 7
};

static const char *const probe_files[] = {
    "/tmp/buck2-auto-probe", "/var/tmp/buck2-auto-probe", "/dev/shm/buck2-auto-probe", "/run/lock/buck2-auto-probe"};
static const char *const file_channels[] = {"tmp", "var-tmp", "dev-shm", "run-lock"};
static const char queue_name[] = "/buck2-auto-probe";
static const char socket_name[] = "buck2-auto-probe";
enum { lsm_get_self_attr_call = 459, lsm_set_self_attr_call = 460, lsm_list_modules_call = 461 };
static const long lsm_calls[] = {lsm_get_self_attr_call, lsm_set_self_attr_call, lsm_list_modules_call};
static const char *const lsm_names[] = {"lsm_get_self_attr", "lsm_set_self_attr", "lsm_list_modules"};

static void report(const char *channel, int present)
{
    printf("%s %s\n", channel, present ? "present" : "absent");
}

static socklen_t abstract_address(struct sockaddr_un *address)
{
    memset(address, 0, sizeof *address);
    address->sun_family = AF_UNIX;
    memcpy(address->sun_path + 1, socket_name, strlen(socket_name));
    return (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + strlen(socket_name));
}

static socklen_t loopback_address(struct sockaddr_in *address)
{
    memset(address, 0, sizeof *address);
    address->sin_family = AF_INET;
    address->sin_port = htons(probe_port);
    address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return sizeof *address;
}

static int bound_socket(int family, const struct sockaddr *address, socklen_t length)
{
    int descriptor = socket(family, SOCK_STREAM, 0);
    if (descriptor >= 0 && (bind(descriptor, address, length) != 0 || listen(descriptor, 1) != 0)) {
        close(descriptor);
        return -1;
    }
    return descriptor;
}

static int connects(int family, const struct sockaddr *address, socklen_t length)
{
    int descriptor = socket(family, SOCK_STREAM, 0);
    int connected = descriptor >= 0 && connect(descriptor, address, length) == 0;
    if (descriptor >= 0) {
        close(descriptor);
    }
    return connected;
}

static int wait_for_parent(void)
{
    pid_t parent = getppid();
    if (prctl(PR_SET_PDEATHSIG, SIGTERM) != 0) {
        fprintf(stderr, "buck2_auto_probe: prctl failed: %s\n", strerror(errno));
        return death_signal_status;
    }
    if (getppid() != parent) {
        return 0;
    }
    pause();
    return 0;
}

static int read_stop_byte(int descriptor)
{
    char byte = 0;
    ssize_t received = -1;
    do {
        received = read(descriptor, &byte, 1);
    } while (received < 0 && errno == EINTR);
    return received < 0 ? stop_read_status : 0;
}

static int wait_to_stop(const char *stop_path)
{
    if (stop_path == NULL) {
        return wait_for_parent();
    }
    int descriptor = open(stop_path, O_RDONLY);
    if (descriptor < 0) {
        fprintf(stderr, "buck2_auto_probe: cannot open %s: %s\n", stop_path, strerror(errno));
        return stop_open_status;
    }
    int status = read_stop_byte(descriptor);
    close(descriptor);
    if (status != 0) {
        fprintf(stderr, "buck2_auto_probe: cannot read %s: %s\n", stop_path, strerror(errno));
    }
    return status;
}

static int open_listen_sockets(void)
{
    struct sockaddr_un local;
    struct sockaddr_in loopback;
    socklen_t local_length = abstract_address(&local);
    socklen_t loopback_length = loopback_address(&loopback);
    int local_socket = bound_socket(AF_UNIX, (struct sockaddr *)&local, local_length);
    int loopback_socket = bound_socket(AF_INET, (struct sockaddr *)&loopback, loopback_length);
    report("abstract-socket", local_socket >= 0);
    report("loopback-listen", loopback_socket >= 0);
    return local_socket >= 0 && loopback_socket >= 0 ? 0 : socket_failed_status;
}

static void open_file_and_ipc_channels(void)
{
    for (int index = 0; index < file_count; index++) {
        int descriptor = open(probe_files[index], O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, probe_mode);
        report(file_channels[index], descriptor >= 0 && write(descriptor, "planted\n", 8) == 8);
    }
    report("sysv-shm", shmget(probe_key, segment_size, IPC_CREAT | probe_mode) >= 0);
    report("sysv-msg", msgget(probe_key, IPC_CREAT | probe_mode) >= 0);
    report("sysv-sem", semget(probe_key, 1, IPC_CREAT | probe_mode) >= 0);
    report("posix-mq", mq_open(queue_name, O_RDWR | O_CREAT, probe_mode, NULL) != (mqd_t)-1);
}

static int check_stop_file(const char *stop_path)
{
    struct stat info;
    int descriptor = open(stop_path, O_RDONLY | O_NONBLOCK);
    if (descriptor < 0) {
        fprintf(stderr, "buck2_auto_probe: cannot open %s: %s\n", stop_path, strerror(errno));
        return stop_open_status;
    }
    int valid = fstat(descriptor, &info) == 0 && (S_ISFIFO(info.st_mode) || S_ISREG(info.st_mode));
    close(descriptor);
    if (!valid) {
        fprintf(stderr, "buck2_auto_probe: %s is not a readable file or FIFO\n", stop_path);
        return stop_open_status;
    }
    return 0;
}

static int make_channels(const char *stop_path)
{
    if (stop_path != NULL && check_stop_file(stop_path) != 0) {
        return stop_open_status;
    }
    open_file_and_ipc_channels();
    if (open_listen_sockets() != 0) {
        fflush(stdout);
        return socket_failed_status;
    }
    printf("ready\n");
    fflush(stdout);
    return wait_to_stop(stop_path);
}

static void find_channels(void)
{
    struct sockaddr_un local;
    struct sockaddr_in loopback;
    socklen_t local_length = abstract_address(&local);
    socklen_t loopback_length = loopback_address(&loopback);
    for (int index = 0; index < file_count; index++) {
        report(file_channels[index], access(probe_files[index], F_OK) == 0);
    }
    report("sysv-shm", shmget(probe_key, 0, 0) >= 0);
    report("sysv-msg", msgget(probe_key, 0) >= 0);
    report("sysv-sem", semget(probe_key, 0, 0) >= 0);
    report("posix-mq", mq_open(queue_name, O_RDONLY) != (mqd_t)-1);
    report("abstract-socket", connects(AF_UNIX, (struct sockaddr *)&local, local_length));
    report("loopback-listen", connects(AF_INET, (struct sockaddr *)&loopback, loopback_length));
}

static void try_lsm_calls(void)
{
    for (size_t index = 0; index < sizeof lsm_calls / sizeof lsm_calls[0]; index++) {
        long answer = syscall(lsm_calls[index], 0, 0, 0, 0);
        printf("%s %s\n", lsm_names[index], answer == -1 && errno == EPERM ? "refused" : "reached");
    }
}

int main(int argument_count, char **arguments)
{
    if (argument_count < 2 || argument_count > 3) {
        return usage_status;
    }
    if (strcmp(arguments[1], "make") == 0) {
        return make_channels(argument_count == 3 ? arguments[2] : NULL);
    } else if (argument_count != 2) {
        return usage_status;
    } else if (strcmp(arguments[1], "calls") == 0) {
        try_lsm_calls();
    } else {
        find_channels();
    }
    return 0;
}
