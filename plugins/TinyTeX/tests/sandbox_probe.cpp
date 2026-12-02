#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <signal.h>
#include <sys/msg.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc == 2 && std::strcmp(argv[1], "--parent-exit") == 0) {
        std::puts("ready");
        std::fflush(stdout);
        for (;;)
            getpid();
    }
    if (argc != 4)
        return 2;
    char input;
    if (read(0, &input, 1) != 0) {
        std::fprintf(stderr, "Compiler input is not isolated\n");
        return 1;
    }
    for (int i = 1; i < 3; ++i) {
        const int inherited = std::atoi(argv[i]);
        if (fcntl(inherited, F_GETFD) != -1 || errno != EBADF) {
            std::fprintf(stderr, "Inherited descriptor remains open\n");
            return 1;
        }
#ifdef __NR_unlinkat
        errno = 0;
        if (syscall(__NR_unlinkat, AT_FDCWD, argv[3], 0) != -1 || errno != ENOSYS) {
            std::fprintf(stderr, "unlinkat was not blocked\n");
            return 1;
        }
#endif
    }
#ifdef __NR_faccessat
    if (syscall(__NR_faccessat, AT_FDCWD, "/dev/null", R_OK, 0) != 0) {
        std::fprintf(stderr, "faccessat is unavailable: %d\n", errno);
        return 1;
    }
#endif
    int pair[2];
    if (socket(AF_INET, SOCK_STREAM, 0) != -1 || errno != ENOSYS
            || socket(AF_UNIX, SOCK_STREAM, 0) != -1 || errno != ENOSYS
            || socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != -1 || errno != ENOSYS
            || msgget(1234567, 0) != -1 || errno != ENOSYS
            || shmget(1234567, 1, 0) != -1 || errno != ENOSYS
            || kill(1, 0) != -1 || errno != ENOSYS
            || fork() != -1 || errno != ENOSYS) {
        std::fprintf(stderr, "Network or IPC syscall was not blocked\n");
        return 1;
    }
#ifdef __NR_io_uring_setup
    errno = 0;
    if (syscall(__NR_io_uring_setup, 1, nullptr) != -1
            || (errno != ENOSYS && errno != EPERM)) {
        std::fprintf(stderr, "io_uring was not blocked\n");
        return 1;
    }
#endif
    std::puts("Network and IPC calls blocked; inherited descriptors closed");
    return 0;
}
