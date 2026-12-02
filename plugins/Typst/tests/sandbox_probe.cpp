#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

int main()
{
    if (socket(AF_INET, SOCK_STREAM, 0) != -1 || errno != ENOSYS)
        return 1;
    if (syscall(SYS_clone, SIGCHLD, 0, 0, 0, 0) != -1 || errno != ENOSYS)
        return 2;
    if (ptrace(PTRACE_TRACEME, 0, nullptr, nullptr) != -1 || errno != ENOSYS)
        return 3;
    if (std::getenv("ABEDUL_PRIVATE_TEST") || std::getenv("ABEDUL_TYPST_PARENT_PID"))
        return 4;
    for (int fd = 3; fd < 128; ++fd) {
        if (fcntl(fd, F_GETFD) != -1 || errno != EBADF)
            return 5;
    }
    rlimit spec{};
    if (getrlimit(RLIMIT_AS, &spec) != 0 || spec.rlim_cur != 1024 * 1024 * 1024
            || getrlimit(RLIMIT_FSIZE, &spec) != 0 || spec.rlim_cur != 16 * 1024 * 1024)
        return 6;
    spec.rlim_cur = spec.rlim_max = RLIM_INFINITY;
    if (setrlimit(RLIMIT_AS, &spec) != -1)
        return 7;
    std::puts("isolation-ok");
    return 0;
}
