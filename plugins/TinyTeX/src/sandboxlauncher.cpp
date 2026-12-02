// Experimental Linux test launchers. Neither is used by the D-Bus service.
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
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <limits.h>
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
#ifndef ABEDUL_AURORA_OUTER_SANDBOX
// Linux UAPI numbers and layouts; see linux/landlock.h and the syscall tables.
const long CreateRuleset = 444;
const long AddRule = 445;
const long RestrictSelf = 446;
const unsigned QueryVersion = 1;
const int PathBeneath = 1;
const uint64_t Execute = 1ULL << 0;
const uint64_t WriteFile = 1ULL << 1;
const uint64_t ReadFile = 1ULL << 2;
const uint64_t ReadDir = 1ULL << 3;
const uint64_t RemoveDir = 1ULL << 4;
const uint64_t RemoveFile = 1ULL << 5;
const uint64_t MakeDir = 1ULL << 7;
const uint64_t MakeReg = 1ULL << 8;
const uint64_t Refer = 1ULL << 13;
const uint64_t Truncate = 1ULL << 14;
const uint64_t AllFilesystemRights = (1ULL << 15) - 1;

struct Ruleset {
    uint64_t handledAccessFs;
};
struct PathRule {
    uint64_t allowedAccess;
    int32_t parentFd;
} __attribute__((packed));

bool addPath(int ruleset, const char *path, uint64_t rights, bool optional = false)
{
    const int fd = open(path, O_PATH | O_CLOEXEC);
    if (fd < 0) {
        if (optional && errno == ENOENT)
            return true;
        std::fprintf(stderr, "Cannot open sandbox path %s: %s\n", path, std::strerror(errno));
        return false;
    }
    const PathRule rule{rights, fd};
    const long result = syscall(AddRule, ruleset, PathBeneath, &rule, 0);
    const int savedError = errno;
    close(fd);
    if (result != 0) {
        std::fprintf(stderr, "Cannot restrict sandbox path %s: %s\n", path, std::strerror(savedError));
        return false;
    }
    return true;
}
#endif

bool setLimit(int resource, rlim_t maximum)
{
    const rlimit limit{maximum, maximum};
    if (setrlimit(resource, &limit) == 0)
        return true;
    std::fprintf(stderr, "Cannot set resource limit: %s\n", std::strerror(errno));
    return false;
}

bool isWithin(const std::string &path, const std::string &directory)
{
    return path == directory || (directory == "/" && !path.empty() && path[0] == '/')
            || (path.size() > directory.size()
                && path.compare(0, directory.size(), directory) == 0
                && path[directory.size()] == '/');
}

bool closeInheritedDescriptors()
{
    DIR *directory = opendir("/proc/self/fd");
    if (!directory) {
        std::fprintf(stderr, "Cannot enumerate inherited descriptors: %s\n", std::strerror(errno));
        return false;
    }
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
    if (error) {
        std::fprintf(stderr, "Cannot enumerate inherited descriptors: %s\n", std::strerror(error));
        return false;
    }
    for (int fd = 1; fd <= 2; ++fd) {
        struct stat info;
        const int flags = fcntl(fd, F_GETFL);
        if (fstat(fd, &info) != 0 || !S_ISFIFO(info.st_mode)
                || flags < 0 || (flags & O_ACCMODE) != O_WRONLY) {
            std::fprintf(stderr, "Unsafe compiler output descriptor.\n");
            return false;
        }
    }
    const int nullFd = open("/dev/null", O_RDONLY);
    if (nullFd < 0 || dup2(nullFd, 0) < 0) {
        std::fprintf(stderr, "Cannot isolate compiler input: %s\n", std::strerror(errno));
        if (nullFd >= 0)
            close(nullFd);
        return false;
    }
    if (nullFd != 0)
        close(nullFd);
    return true;
}

bool installSyscallFilter()
{
#if defined(__aarch64__)
    const uint32_t architecture = AUDIT_ARCH_AARCH64;
#elif defined(__arm__)
    const uint32_t architecture = AUDIT_ARCH_ARM;
#else
    const uint32_t architecture = AUDIT_ARCH_X86_64;
#endif
    std::vector<sock_filter> filter{
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, architecture, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr))
    };
#define ALLOW_SYSCALL(name) do { \
    filter.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_##name, 0, 1)); \
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)); \
} while (false)
    ALLOW_SYSCALL(read);
    ALLOW_SYSCALL(write);
    ALLOW_SYSCALL(readv);
    ALLOW_SYSCALL(writev);
    ALLOW_SYSCALL(pread64);
    ALLOW_SYSCALL(close);
    ALLOW_SYSCALL(openat);
    ALLOW_SYSCALL(fstat);
    ALLOW_SYSCALL(lseek);
#ifdef __NR_mmap
    ALLOW_SYSCALL(mmap);
#endif
#ifdef __NR_mmap2
    ALLOW_SYSCALL(mmap2);
#endif
    ALLOW_SYSCALL(mprotect);
    ALLOW_SYSCALL(munmap);
    ALLOW_SYSCALL(brk);
    ALLOW_SYSCALL(rt_sigaction);
    ALLOW_SYSCALL(rt_sigprocmask);
    ALLOW_SYSCALL(rt_sigreturn);
    ALLOW_SYSCALL(execve);
    ALLOW_SYSCALL(exit);
    ALLOW_SYSCALL(exit_group);
    ALLOW_SYSCALL(getpid);
    ALLOW_SYSCALL(getuid);
    ALLOW_SYSCALL(geteuid);
    ALLOW_SYSCALL(getgid);
    ALLOW_SYSCALL(getegid);
    ALLOW_SYSCALL(getcwd);
    ALLOW_SYSCALL(chdir);
    ALLOW_SYSCALL(readlinkat);
    ALLOW_SYSCALL(getdents64);
    // Keep unlinkat blocked: pdfTeX removes SyncTeX after a failed rename.
    ALLOW_SYSCALL(mkdirat);
    ALLOW_SYSCALL(fcntl);
    ALLOW_SYSCALL(ftruncate);
    ALLOW_SYSCALL(futex);
    ALLOW_SYSCALL(set_tid_address);
    ALLOW_SYSCALL(set_robust_list);
    ALLOW_SYSCALL(clock_gettime);
    ALLOW_SYSCALL(gettimeofday);
    ALLOW_SYSCALL(uname);
#ifdef __NR_newfstatat
    ALLOW_SYSCALL(newfstatat);
#endif
#ifdef __NR_fstatat64
    ALLOW_SYSCALL(fstatat64);
#endif
#ifdef __NR_fstat64
    ALLOW_SYSCALL(fstat64);
#endif
#ifdef __NR_stat64
    ALLOW_SYSCALL(stat64);
#endif
#ifdef __NR_lstat64
    ALLOW_SYSCALL(lstat64);
#endif
#ifdef __NR__llseek
    ALLOW_SYSCALL(_llseek);
#endif
#ifdef __NR_open
    ALLOW_SYSCALL(open);
#endif
#ifdef __NR_stat
    ALLOW_SYSCALL(stat);
#endif
#ifdef __NR_lstat
    ALLOW_SYSCALL(lstat);
#endif
#ifdef __NR_access
    ALLOW_SYSCALL(access);
#endif
#ifdef __NR_faccessat
    ALLOW_SYSCALL(faccessat);
#endif
#ifdef __NR_faccessat2
    ALLOW_SYSCALL(faccessat2);
#endif
#ifdef __NR_readlink
    ALLOW_SYSCALL(readlink);
#endif
#ifdef __NR_getrandom
    ALLOW_SYSCALL(getrandom);
#endif
#ifdef __NR_arch_prctl
    ALLOW_SYSCALL(arch_prctl);
#endif
#ifdef __NR_rseq
    ALLOW_SYSCALL(rseq);
#endif
#undef ALLOW_SYSCALL
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS));
    sock_fprog program{static_cast<unsigned short>(filter.size()), filter.data()};
    if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0)
        return true;
    std::fprintf(stderr, "Cannot enable syscall isolation: %s\n", std::strerror(errno));
    return false;
}
}

int main(int argc, char **argv)
{
    if (argc < 5) {
        std::fprintf(stderr, "Usage: sandboxlauncher RUNTIME_ROOT TEX_ROOT WORK_DIR ENGINE [ARG...]\n");
        return 2;
    }
    char runtimeRoot[PATH_MAX];
    char texRoot[PATH_MAX];
    char work[PATH_MAX];
    char engine[PATH_MAX];
    char homeRoot[PATH_MAX];
    if (!realpath(argv[1], runtimeRoot) || !realpath(argv[2], texRoot)
            || !realpath(argv[3], work) || !realpath(argv[4], engine)) {
        std::fprintf(stderr, "Cannot resolve sandbox paths: %s\n", std::strerror(errno));
        return 2;
    }
    if (std::string(engine) == runtimeRoot || !isWithin(engine, runtimeRoot)) {
        std::fprintf(stderr, "The engine is outside the private runtime directory.\n");
        return 2;
    }
    if (isWithin(runtimeRoot, texRoot) || isWithin(texRoot, runtimeRoot)
            || isWithin(work, texRoot) || isWithin(texRoot, work)
            || isWithin(runtimeRoot, work) || isWithin(work, runtimeRoot)) {
        std::fprintf(stderr, "The runtime, TeX data, and work directories must not overlap.\n");
        return 2;
    }
    const char *homeRootValue = std::getenv("ABEDUL_TEXMFHOME_ROOT");
    const bool hasHomeRoot = homeRootValue && *homeRootValue;
    if (hasHomeRoot && (!realpath(homeRootValue, homeRoot)
            || isWithin(homeRoot, runtimeRoot) || isWithin(runtimeRoot, homeRoot)
            || isWithin(homeRoot, texRoot) || isWithin(texRoot, homeRoot)
            || isWithin(homeRoot, work) || isWithin(work, homeRoot))) {
        std::fprintf(stderr, "The TeX package storage path is invalid or overlaps a protected directory.\n");
        return 2;
    }
    const char *parentValue = std::getenv("ABEDUL_LAUNCHER_PARENT_PID");
    char *end = nullptr;
    errno = 0;
    const long parent = parentValue ? std::strtol(parentValue, &end, 10) : 0;
    if (!parentValue || !*parentValue || !end || *end || errno || parent <= 1 || parent > INT_MAX
            || getppid() != parent || prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != parent) {
        std::fprintf(stderr, "Cannot ensure compiler termination on parent exit.\n");
        return 2;
    }
    unsetenv("ABEDUL_LAUNCHER_PARENT_PID");
    if (!closeInheritedDescriptors())
        return 2;
#ifndef ABEDUL_AURORA_OUTER_SANDBOX
    const long abi = syscall(CreateRuleset, nullptr, 0, QueryVersion);
    if (abi < 3) {
        std::fprintf(stderr, "Landlock ABI 3 or newer is required for compilation.\n");
        return 2;
    }
    const Ruleset spec{AllFilesystemRights};
    const int ruleset = syscall(CreateRuleset, &spec, sizeof(spec), 0);
    if (ruleset < 0) {
        std::fprintf(stderr, "Cannot create sandbox rules: %s\n", std::strerror(errno));
        return 2;
    }
    const uint64_t runtimeRights = Execute | ReadFile | ReadDir;
    const uint64_t dataRights = ReadFile | ReadDir;
    const uint64_t workRights = ReadFile | ReadDir | WriteFile | RemoveDir | RemoveFile
            | MakeDir | MakeReg | Refer | Truncate;
    const bool pathsOk = addPath(ruleset, runtimeRoot, runtimeRights)
            && addPath(ruleset, texRoot, dataRights)
            && (!hasHomeRoot || addPath(ruleset, homeRoot, dataRights))
            && addPath(ruleset, work, workRights)
            && addPath(ruleset, "/lib", readOnly)
            && addPath(ruleset, "/lib64", readOnly, true)
            && addPath(ruleset, "/usr/lib", readOnly)
            && addPath(ruleset, "/usr/lib64", readOnly, true)
            && addPath(ruleset, "/etc/ld.so.cache", ReadFile, true)
            && addPath(ruleset, "/dev/null", ReadFile | WriteFile)
            && addPath(ruleset, "/dev/urandom", ReadFile, true);
    if (!pathsOk) {
        close(ruleset);
        return 2;
    }
#endif
    if (!setLimit(RLIMIT_CORE, 0) || !setLimit(RLIMIT_FSIZE, 32 * 1024 * 1024)
            || !setLimit(RLIMIT_CPU, 110) || !setLimit(RLIMIT_NOFILE, 128)
            || !setLimit(RLIMIT_AS, 1024 * 1024 * 1024)) {
#ifndef ABEDUL_AURORA_OUTER_SANDBOX
        close(ruleset);
#endif
        return 2;
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        std::fprintf(stderr, "Cannot enable no_new_privs: %s\n", std::strerror(errno));
#ifndef ABEDUL_AURORA_OUTER_SANDBOX
        close(ruleset);
#endif
        return 2;
    }
#ifndef ABEDUL_AURORA_OUTER_SANDBOX
    if (syscall(RestrictSelf, ruleset, 0) != 0) {
        std::fprintf(stderr, "Cannot enable filesystem isolation: %s\n", std::strerror(errno));
        close(ruleset);
        return 2;
    }
    close(ruleset);
#endif
    if (!installSyscallFilter())
        return 2;
    execv(argv[4], argv + 4);
    std::fprintf(stderr, "Cannot start TeX engine: %s\n", std::strerror(errno));
    return 2;
}
#else
int main()
{
    std::fprintf(stderr, "Filesystem isolation is not supported on this platform.\n");
    return 2;
}
#endif
