#include "preview/sandbox_policy.hpp"

#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
#include "sandbox/sandbox.hpp"

#include <fcntl.h>

namespace sketchy::preview {
namespace sandbox = sketchyup::sandbox;

bool sandboxPreview(const QString &platforms, const QString &fontDirectory,
                    const QString &runtime) {
    using sandbox::Action;
    using sandbox::FileAccess;
    using sandbox::oneOfArgument;

    // ABI 3 accounts for O_TRUNC as a separate right. No writable path is needed.
    if (sandbox::landlockAbiVersion() < 3)
        return false;

    sandbox::Policy policy;
    for (const auto &path : {platforms, fontDirectory, runtime})
        policy.files.push_back({path.toStdString(), FileAccess::readOnly});

    policy.syscalls = {
        {"read", Action::allow},
        {"write", Action::allow},
        {"writev", Action::allow},
        {"close", Action::allow},
        {"fstat", Action::allow},
        {"lstat", Action::allow},
        {"statx", Action::allow},
        {"newfstatat", Action::allow},
        {"fstatfs", Action::allow},
        {"statfs", Action::allow},
        {"lseek", Action::allow},
        {"openat", Action::allow},
        {"access", Action::allow},
        {"faccessat", Action::allow},
        {"readlink", Action::allow},
        {"readlinkat", Action::allow},
        {"getdents64", Action::allow},
        {"getcwd", Action::allow},
        {"brk", Action::allow},
        {"mmap", Action::allow},
        {"mprotect", Action::allow},
        {"munmap", Action::allow},
        {"mremap", Action::allow},
        {"madvise", Action::allow},
        {"getpid", Action::allow},
        {"gettid", Action::allow},
        {"getuid", Action::allow},
        {"geteuid", Action::allow},
        {"getgid", Action::allow},
        {"getegid", Action::allow},
        {"futex", Action::allow},
        {"sched_getaffinity", Action::allow},
        {"getrandom", Action::allow},
        {"eventfd2", Action::allow},
        {"clock_gettime", Action::allow},
        {"poll", Action::allow},
        {"uname", Action::allow},
        {"rt_sigaction", Action::allow},
        {"rt_sigprocmask", Action::allow},
        {"tgkill", Action::ownProcessOnly},
        oneOfArgument("fcntl", 1, {F_GETFD, F_SETFD, F_GETFL, F_SETFL}),
        oneOfArgument("ioctl", 1, {0x5401, 0x802C542A}), // TCGETS, TCGETS2
        // Fontconfig may attempt to populate its private cache. Read-only grants keep this
        // worker's filesystem immutable, including when it scans a font for the first time.
        {"mkdir", Action::denied},
        {"mkdirat", Action::denied},
        {"chmod", Action::denied},
        {"unlink", Action::denied},
        {"unlinkat", Action::denied},
        {"socket", Action::denied},
        {"socketpair", Action::denied},
        {"bind", Action::denied},
        {"connect", Action::denied},
        {"clone", Action::denied},
        {"clone3", Action::denied},
    };
    return !sandbox::apply(policy);
}

} // namespace sketchy::preview
#else
namespace sketchy::preview {
bool sandboxPreview(const QString &, const QString &, const QString &) { return false; }
} // namespace sketchy::preview
#endif
