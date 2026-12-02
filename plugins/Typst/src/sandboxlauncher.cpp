#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <signal.h>
#include <stddef.h>
#include <string>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

#if defined(__linux__) && (defined(__aarch64__) || defined(__arm__) || defined(__x86_64__))
namespace {
bool within(const std::string &path, const std::string &directory)
{
    return path == directory || (path.size() > directory.size()
        && path.compare(0, directory.size(), directory) == 0 && path[directory.size()] == '/');
}

bool relativeRoot(const std::string &path)
{
    if (path.empty() || path.size() > 1024 || path[0] == '-' || path[0] == '/'
            || path.find('\\') != std::string::npos || path.find(':') != std::string::npos)
        return false;
    size_t start = 0;
    do {
        const size_t end = path.find('/', start);
        const std::string part = path.substr(start, end == std::string::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..")
            return false;
        for (unsigned char ch : part) {
            if (ch < 32 || ch == 127)
                return false;
        }
        if (end == std::string::npos)
            break;
        start = end + 1;
    } while (true);
    return true;
}

bool limit(int resource, rlim_t value)
{
    const rlimit spec{value, value};
    return setrlimit(resource, &spec) == 0;
}

bool regularTree(const std::string &path)
{
    struct stat info;
    if (lstat(path.c_str(), &info) != 0 || !S_ISDIR(info.st_mode))
        return false;
    DIR *directory = opendir(path.c_str());
    if (!directory)
        return false;
    bool ok = true;
    errno = 0;
    while (dirent *entry = readdir(directory)) {
        const std::string name(entry->d_name);
        if (name == "." || name == "..")
            continue;
        const std::string child = path + "/" + name;
        if (lstat(child.c_str(), &info) != 0
                || !(S_ISREG(info.st_mode) || (S_ISDIR(info.st_mode) && regularTree(child)))) {
            ok = false;
            break;
        }
        errno = 0;
    }
    const int error = errno;
    closedir(directory);
    return ok && !error;
}

bool isolateDescriptors()
{
    DIR *directory = opendir("/proc/self/fd");
    if (!directory)
        return false;
    const int ownFd = dirfd(directory);
    errno = 0;
    while (dirent *entry = readdir(directory)) {
        char *end = nullptr;
        const long fd = std::strtol(entry->d_name, &end, 10);
        if (*entry->d_name && !*end && fd > 2 && fd != ownFd && fd <= INT_MAX)
            close(static_cast<int>(fd));
        errno = 0;
    }
    const int error = errno;
    closedir(directory);
    if (error)
        return false;
    for (int fd = 1; fd <= 2; ++fd) {
        struct stat info;
        const int flags = fcntl(fd, F_GETFL);
        if (fstat(fd, &info) != 0 || !S_ISFIFO(info.st_mode) || flags < 0
                || (flags & O_ACCMODE) != O_WRONLY)
            return false;
    }
    const int nullFd = open("/dev/null", O_RDONLY);
    if (nullFd < 0)
        return false;
    const bool ok = dup2(nullFd, 0) >= 0;
    if (nullFd != 0)
        close(nullFd);
    return ok;
}

bool filterSyscalls()
{
#if defined(__aarch64__)
    const uint32_t architecture = AUDIT_ARCH_AARCH64;
#elif defined(__arm__)
    const uint32_t architecture = AUDIT_ARCH_ARM;
#else
    const uint32_t architecture = AUDIT_ARCH_X86_64;
#endif
    std::vector<sock_filter> filters{
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, architecture, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr))
    };
#define ALLOW(name) do { \
    filters.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_##name, 0, 1)); \
    filters.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)); \
} while (false)
    ALLOW(read); ALLOW(write); ALLOW(readv); ALLOW(writev); ALLOW(pread64); ALLOW(pwrite64);
    ALLOW(close); ALLOW(openat); ALLOW(fstat); ALLOW(lseek); ALLOW(fcntl); ALLOW(ftruncate);
#ifdef __NR_mmap
    ALLOW(mmap);
#endif
    ALLOW(mprotect); ALLOW(munmap); ALLOW(madvise); ALLOW(brk);
#ifdef __NR_mmap2
    ALLOW(mmap2);
#endif
    ALLOW(rt_sigaction); ALLOW(rt_sigprocmask); ALLOW(rt_sigreturn); ALLOW(sigaltstack);
    ALLOW(execve); ALLOW(exit); ALLOW(exit_group);
    ALLOW(getpid); ALLOW(getppid); ALLOW(gettid); ALLOW(getuid); ALLOW(geteuid);
    ALLOW(getgid); ALLOW(getegid); ALLOW(getcwd); ALLOW(chdir);
    ALLOW(readlinkat); ALLOW(getdents64); ALLOW(mkdirat); ALLOW(unlinkat); ALLOW(renameat);
    ALLOW(futex); ALLOW(set_tid_address); ALLOW(set_robust_list); ALLOW(sched_yield);
    ALLOW(clock_gettime); ALLOW(clock_nanosleep); ALLOW(gettimeofday); ALLOW(uname);
    ALLOW(sched_getaffinity); ALLOW(getrandom); ALLOW(ppoll);
#ifdef __NR_poll
    ALLOW(poll);
#endif
#ifdef __NR_prlimit64
    // Rust queries its stack limit; never permit changing limits after isolation.
    filters.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_prlimit64, 0, 6));
    filters.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[2])));
    filters.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0, 0, 3));
    filters.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[2]) + 4));
    filters.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0, 0, 1));
    filters.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
    filters.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM));
#endif
#ifdef __NR_newfstatat
    ALLOW(newfstatat);
#endif
#ifdef __NR_statx
    ALLOW(statx);
#endif
#ifdef __NR_renameat2
    ALLOW(renameat2);
#endif
#ifdef __NR_open
    ALLOW(open);
#endif
#ifdef __NR_stat
    ALLOW(stat);
#endif
#ifdef __NR_lstat
    ALLOW(lstat);
#endif
#ifdef __NR_access
    ALLOW(access);
#endif
#ifdef __NR_faccessat
    ALLOW(faccessat);
#endif
#ifdef __NR_faccessat2
    ALLOW(faccessat2);
#endif
#ifdef __NR_readlink
    ALLOW(readlink);
#endif
#ifdef __NR_mkdir
    ALLOW(mkdir);
#endif
#ifdef __NR_unlink
    ALLOW(unlink);
#endif
#ifdef __NR_rename
    ALLOW(rename);
#endif
#ifdef __NR_getrlimit
    ALLOW(getrlimit);
#endif
#ifdef __NR_arch_prctl
    ALLOW(arch_prctl);
#endif
#ifdef __NR_rseq
    ALLOW(rseq);
#endif
#ifdef __NR_fcntl64
    ALLOW(fcntl64);
#endif
#ifdef __NR_clock_gettime64
    ALLOW(clock_gettime64);
#endif
#ifdef __NR_clock_nanosleep_time64
    ALLOW(clock_nanosleep_time64);
#endif
#ifdef __NR_futex_time64
    ALLOW(futex_time64);
#endif
#ifdef __NR_ppoll_time64
    ALLOW(ppoll_time64);
#endif
#undef ALLOW
    // ENOSYS allows libc fallbacks, but socket/fork/clone/ptrace remain unavailable.
    filters.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS));
    sock_fprog program{static_cast<unsigned short>(filters.size()), filters.data()};
    return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0;
}

int fail(const char *message)
{
    if (errno)
        std::fprintf(stderr, "Typst isolation: %s (%s)\n", message, std::strerror(errno));
    else
        std::fprintf(stderr, "Typst isolation: %s\n", message);
    return 125;
}
}

int main(int argc, char **argv)
{
    if (argc != 4 || !relativeRoot(argv[3]))
        return fail("expected RUNTIME WORK_DIR RELATIVE_ROOT");
    char runtimePath[PATH_MAX], workPath[PATH_MAX], enginePath[PATH_MAX], inputPath[PATH_MAX];
    if (!realpath(argv[1], runtimePath) || !realpath(argv[2], workPath)
            || !realpath((std::string(runtimePath) + "/typst").c_str(), enginePath))
        return fail("cannot resolve runtime or work paths");
    const std::string runtime(runtimePath), work(workPath), engine(enginePath);
    const std::string source = work + "/source", output = work + "/output/abedul.pdf";
    if (runtime == "/" || work == "/" || within(work, runtime) || within(runtime, work)
            || engine != runtime + "/typst"
            || !realpath((source + "/" + argv[3]).c_str(), inputPath) || !within(inputPath, source))
        return fail("unsafe runtime or project path");
    if (!regularTree(source) || !regularTree(work + "/output"))
        return fail("project snapshot contains symlinks or special files");
    const char *parentValue = std::getenv("ABEDUL_TYPST_PARENT_PID");
    char *end = nullptr;
    errno = 0;
    const long parent = parentValue ? std::strtol(parentValue, &end, 10) : 0;
    if (!parentValue || !*parentValue || !end || *end || errno || parent <= 1 || parent > INT_MAX
            || getppid() != parent || prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != parent)
        return fail("cannot guarantee termination on service exit");
    if (!isolateDescriptors())
        return fail("unsafe inherited descriptors");
    const std::string packages = work + "/packages", cache = work + "/package-cache";
    if ((mkdir(packages.c_str(), 0700) != 0 && errno != EEXIST)
            || (mkdir(cache.c_str(), 0700) != 0 && errno != EEXIST)
            || !regularTree(packages) || !regularTree(cache)
            || chdir(source.c_str()) != 0)
        return fail("cannot create or validate private package paths");
    if (clearenv() != 0 || setenv("HOME", work.c_str(), 1) != 0
            || setenv("XDG_DATA_HOME", work.c_str(), 1) != 0
            || setenv("XDG_CACHE_HOME", work.c_str(), 1) != 0
            || setenv("PATH", runtime.c_str(), 1) != 0 || setenv("LC_ALL", "C.UTF-8", 1) != 0)
        return fail("cannot isolate environment");
    if (!limit(RLIMIT_CORE, 0) || !limit(RLIMIT_FSIZE, 16 * 1024 * 1024)
            || !limit(RLIMIT_CPU, 110) || !limit(RLIMIT_NOFILE, 128)
            || !limit(RLIMIT_AS, 1024 * 1024 * 1024))
        return fail("cannot set resource limits");
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || !filterSyscalls())
        return fail("cannot enable syscall isolation");
    const char *arguments[]{
        engine.c_str(), "--color", "never", "compile", "--format", "pdf",
        "--root", source.c_str(), "--package-path", packages.c_str(),
        "--package-cache-path", cache.c_str(), "--ignore-system-fonts",
        "--font-path", source.c_str(), "--jobs", "1", "--diagnostic-format", "short",
        inputPath, output.c_str(), nullptr
    };
    execv(engine.c_str(), const_cast<char *const *>(arguments));
    return fail("cannot execute Typst");
}
#else
int main()
{
    std::fprintf(stderr, "Typst isolation requires Linux ARMv7, ARM64 or x86_64.\n");
    return 125;
}
#endif
