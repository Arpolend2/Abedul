#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <cerrno>
#include <cstdio>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <signal.h>
#include <stddef.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

#if defined(__linux__) && (defined(__aarch64__) || defined(__arm__) || defined(__x86_64__))
static bool limit(int resource, rlim_t value)
{
    const rlimit r{value, value};
    return setrlimit(resource, &r) == 0;
}

int main(int argc, char **argv)
{
    const pid_t parent = getppid();
    if (argc < 2 || !limit(RLIMIT_CORE, 0) || !limit(RLIMIT_CPU, 16)
            || !limit(RLIMIT_FSIZE, 16 * 1024 * 1024) || !limit(RLIMIT_NOFILE, 64)
            || !limit(RLIMIT_AS, 1024UL * 1024 * 1024)
            || parent <= 1 || prctl(PR_SET_PDEATHSIG, SIGKILL) != 0
            || getppid() != parent || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        std::fprintf(stderr, "Could not apply Python process limits.\n");
        return 2;
    }
#if defined(__aarch64__)
    const unsigned architecture = AUDIT_ARCH_AARCH64;
#elif defined(__arm__)
    const unsigned architecture = AUDIT_ARCH_ARM;
#else
    const unsigned architecture = AUDIT_ARCH_X86_64;
#endif
    std::vector<sock_filter> filter{
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, architecture, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr))
    };
#if defined(__x86_64__)
    filter.push_back(BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL));
#endif
#define DENY(name) do { \
    filter.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_##name, 0, 1)); \
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM)); \
} while (false)
    DENY(socket);
    DENY(socketpair);
#ifdef __NR_socketcall
    DENY(socketcall);
#endif
    filter.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_clone, 0, 4));
    filter.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[0])));
    filter.push_back(BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, CLONE_THREAD, 1, 0));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
#ifdef __NR_clone3
    filter.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_clone3, 0, 1));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS));
#endif
#ifdef __NR_fork
    DENY(fork);
#endif
#ifdef __NR_vfork
    DENY(vfork);
#endif
    DENY(ptrace);
#ifdef __NR_io_uring_setup
    DENY(io_uring_setup);
#endif
#ifdef __NR_io_uring_enter
    DENY(io_uring_enter);
#endif
#ifdef __NR_pidfd_getfd
    DENY(pidfd_getfd);
#endif
#undef DENY
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
    sock_fprog program{static_cast<unsigned short>(filter.size()), filter.data()};
    if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) != 0) {
        std::fprintf(stderr, "Could not isolate the Python process.\n");
        return 2;
    }
    execv(argv[1], argv + 1);
    std::perror("Could not start Python");
    return 2;
}
#else
int main()
{
    std::fprintf(stderr, "Python process isolation is not supported on this platform.\n");
    return 2;
}
#endif
