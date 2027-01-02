// The C library's file calls, diverted at link time (-Wl,--wrap=open ...): paths below /feditor are the chosen folder's
// (vfs.hpp), any other goes to the real call. Everything linked into libfeditor.so is covered: the C++ library's
// std::filesystem and streams, and the Rust vehicle library.
#include "vfs/vfs.hpp"

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vfs = feditor::vfs;

namespace {
bool ours(const char* p) { return p && p[0] == '/' && p[1] == 'f' && vfs::is_ours(p); }

template <class St>
int fill(const char* path, St* st) {
    vfs::Entry e;
    if (!vfs::stat(path, e)) return -1;
    std::memset(st, 0, sizeof *st);
    st->st_mode = e.dir ? (S_IFDIR | 0775) : (S_IFREG | 0664);
    st->st_nlink = 1;
    st->st_dev = 0xFED;
    st->st_ino = std::hash<std::string>{}(vfs::fold(path)) | 1u;
    st->st_size = static_cast<decltype(st->st_size)>(e.size);
    st->st_blksize = 4096;
    st->st_blocks = static_cast<decltype(st->st_blocks)>((e.size + 511) / 512);
    st->st_mtim.tv_sec = st->st_ctim.tv_sec = st->st_atim.tv_sec = static_cast<time_t>(e.mtime);
    return 0;
}

// a listing handed out as a DIR*
struct Listing {
    std::vector<vfs::Entry> entries;
    int fd = -1;
    std::size_t at = 0;
    dirent e{};
#ifndef __ANDROID__
    dirent64 e64{};
#endif
};
std::mutex g_mu;
std::unordered_set<void*> g_listings;
// Folders opened as a descriptor (openat + fdopendir, as the C++ library walks a tree): the descriptor is of /dev/null
// and stands for its path.
std::unordered_map<int, std::string> g_dirs;
Listing* listing(DIR* d) {
    std::lock_guard lk(g_mu);
    return g_listings.count(d) ? reinterpret_cast<Listing*>(d) : nullptr;
}
DIR* open_listing(const char* path) {
    auto* l = new Listing;
    if (!vfs::list(path, l->entries)) {
        delete l;
        return nullptr;
    }
    std::lock_guard lk(g_mu);
    g_listings.insert(l);
    return reinterpret_cast<DIR*>(l);
}
// The path behind (folder descriptor, name) when it is ours
bool ours_at(int d, const char* p, std::string& out) {
    if (!p) return false;
    if (p[0] == '/') return ours(p) ? (out = p, true) : false;
    if (d < 0) return false;
    std::lock_guard lk(g_mu);
    const auto it = g_dirs.find(d);
    if (it == g_dirs.end()) return false;
    struct stat st{};
    if (::fstat(d, &st) != 0 || !S_ISCHR(st.st_mode)) return g_dirs.erase(it), false; // closed, and the number is another file's now
    out = it->second + "/" + p;
    return true;
}
template <class De>
De* next(Listing& l, De& e) {
    if (l.at >= l.entries.size()) return nullptr;
    const auto& x = l.entries[l.at++];
    std::memset(&e, 0, sizeof e);
    e.d_ino = l.at;
    e.d_reclen = sizeof e;
    e.d_type = x.dir ? DT_DIR : DT_REG;
    std::snprintf(e.d_name, sizeof e.d_name, "%s", x.name.c_str());
    return &e;
}
FILE* open_file(const char* path, const char* mode) {
    int f = 0;
    const bool plus = std::strchr(mode, '+') != nullptr;
    switch (mode[0]) {
    case 'r': f = plus ? O_RDWR : O_RDONLY; break;
    case 'w': f = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC; break;
    default: f = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND;
    }
    if (std::strchr(mode, 'x')) f |= O_EXCL;
    const int fd = vfs::open(path, f);
    if (fd < 0) return nullptr;
    // ('a' positions at every write: fdopen with "a" wants O_APPEND on the descriptor, which a provider may not give)
    FILE* fp = ::fdopen(fd, mode[0] == 'a' ? "r+" : mode[0] == 'w' ? (plus ? "w+" : "w") : (plus ? "r+" : "r"));
    if (!fp) return ::close(fd), nullptr;
    if (mode[0] == 'a') std::fseek(fp, 0, SEEK_END);
    return fp;
}
} // namespace

extern "C" {
int __real_open(const char*, int, ...);
int __real_openat(int, const char*, int, ...);
FILE* __real_fopen(const char*, const char*);
int __real_stat(const char*, struct stat*);
int __real_lstat(const char*, struct stat*);
int __real_fstatat(int, const char*, struct stat*, int);
int __real_access(const char*, int);
int __real_faccessat(int, const char*, int, int);
DIR* __real_opendir(const char*);
dirent* __real_readdir(DIR*);
int __real_closedir(DIR*);
DIR* __real_fdopendir(int);
int __real_dirfd(DIR*);
int __real_mkdir(const char*, mode_t);
int __real_rmdir(const char*);
int __real_unlink(const char*);
int __real_unlinkat(int, const char*, int);
int __real_remove(const char*);
int __real_rename(const char*, const char*);
char* __real_realpath(const char*, char*);
int __real_utimensat(int, const char*, const timespec*, int);
int __real_chmod(const char*, mode_t);
int __real_truncate(const char*, off_t);

#define FEDITOR_MODE                                                                                                   \
    mode_t mode = 0;                                                                                                   \
    if (flags & O_CREAT) {                                                                                             \
        va_list a;                                                                                                     \
        va_start(a, flags);                                                                                            \
        mode = static_cast<mode_t>(va_arg(a, int));                                                                    \
        va_end(a);                                                                                                     \
    }

int __wrap_open(const char* p, int flags, ...) {
    FEDITOR_MODE
    return ours(p) ? vfs::open(p, flags) : __real_open(p, flags, mode);
}
static int open_at(const std::string& p, int flags) {
    vfs::Entry e;
    if (!vfs::stat(p, e) || !e.dir) return flags & O_DIRECTORY ? (errno = ENOTDIR, -1) : vfs::open(p, flags);
    const int fd = __real_open("/dev/null", O_RDONLY | O_CLOEXEC);
    std::lock_guard lk(g_mu);
    if (fd >= 0) g_dirs[fd] = p;
    return fd;
}
int __wrap_openat(int d, const char* p, int flags, ...) {
    FEDITOR_MODE
    std::string s;
    return ours_at(d, p, s) ? open_at(s, flags) : __real_openat(d, p, flags, mode);
}
// (the same two as the compiler calls them when it checks the arguments)
int __wrap___open_2(const char* p, int flags) { return __wrap_open(p, flags); }
int __wrap___openat_2(int d, const char* p, int flags) { return __wrap_openat(d, p, flags); }
DIR* __wrap_fdopendir(int fd) {
    std::string p;
    if (!ours_at(fd, ".", p)) return __real_fdopendir(fd);
    DIR* d = open_listing(p.substr(0, p.size() - 2).c_str());
    if (d) reinterpret_cast<Listing*>(d)->fd = fd;
    return d;
}
FILE* __wrap_fopen(const char* p, const char* m) { return ours(p) ? open_file(p, m) : __real_fopen(p, m); }
int __wrap_stat(const char* p, struct stat* s) { return ours(p) ? fill(p, s) : __real_stat(p, s); }
int __wrap_lstat(const char* p, struct stat* s) { return ours(p) ? fill(p, s) : __real_lstat(p, s); }
int __wrap_fstatat(int d, const char* p, struct stat* s, int f) { std::string q; return ours_at(d, p, q) ? fill(q.c_str(), s) : __real_fstatat(d, p, s, f); }
int __wrap_access(const char* p, int m) {
    vfs::Entry e;
    return ours(p) ? (vfs::stat(p, e) ? 0 : -1) : __real_access(p, m);
}
int __wrap_faccessat(int d, const char* p, int m, int f) {
    vfs::Entry e;
    return ours(p) ? (vfs::stat(p, e) ? 0 : -1) : __real_faccessat(d, p, m, f);
}
DIR* __wrap_opendir(const char* p) { return ours(p) ? open_listing(p) : __real_opendir(p); }
dirent* __wrap_readdir(DIR* d) {
    Listing* l = listing(d);
    return l ? next(*l, l->e) : __real_readdir(d);
}
int __wrap_closedir(DIR* d) {
    {
        std::lock_guard lk(g_mu);
        if (g_listings.erase(d)) {
            auto* l = reinterpret_cast<Listing*>(d);
            if (l->fd >= 0) g_dirs.erase(l->fd), ::close(l->fd);
            return delete l, 0;
        }
    }
    return __real_closedir(d);
}
int __wrap_dirfd(DIR* d) { 
    if (const Listing* l = listing(d)) return l->fd >= 0 ? l->fd : (errno = ENOTSUP, -1);
    return __real_dirfd(d);
}
int __wrap_mkdir(const char* p, mode_t m) { return ours(p) ? vfs::mkdir(p) : __real_mkdir(p, m); }
int __wrap_rmdir(const char* p) { return ours(p) ? vfs::remove(p, true) : __real_rmdir(p); }
int __wrap_unlink(const char* p) { return ours(p) ? vfs::remove(p, false) : __real_unlink(p); }
int __wrap_unlinkat(int d, const char* p, int f) { std::string q; return ours_at(d, p, q) ? vfs::remove(q, f != 0) : __real_unlinkat(d, p, f); }
int __wrap_remove(const char* p) {
    if (!ours(p)) return __real_remove(p);
    vfs::Entry e;
    return vfs::stat(p, e) ? vfs::remove(p, e.dir) : -1;
}
int __wrap_rename(const char* a, const char* b) {
    if (ours(a) && ours(b)) return vfs::rename(a, b);
    return ours(a) || ours(b) ? (errno = EXDEV, -1) : __real_rename(a, b);
}
char* __wrap_realpath(const char* p, char* out) {
    if (!ours(p)) return __real_realpath(p, out);
    vfs::Entry e;
    if (!vfs::stat(p, e)) return nullptr;
    if (!out) return ::strdup(p);
    return std::strcpy(out, p);
}
int __wrap_utimensat(int d, const char* p, const timespec* t, int f) { return ours(p) ? 0 : __real_utimensat(d, p, t, f); }
int __wrap_chmod(const char* p, mode_t m) { return ours(p) ? 0 : __real_chmod(p, m); }
int __wrap_truncate(const char* p, off_t n) {
    if (!ours(p)) return __real_truncate(p, n);
    const int fd = vfs::open(p, O_RDWR);
    if (fd < 0) return -1;
    const int r = ::ftruncate(fd, n);
    return ::close(fd), r;
}

// the 64-bit names, which Rust's library uses
int __real_open64(const char*, int, ...);
int __real_openat64(int, const char*, int, ...);
int __real_stat64(const char*, struct stat64*);
int __real_lstat64(const char*, struct stat64*);
int __real_fstatat64(int, const char*, struct stat64*, int);
int __wrap_open64(const char* p, int flags, ...) {
    FEDITOR_MODE
    return ours(p) ? vfs::open(p, flags) : __real_open64(p, flags, mode);
}
int __wrap_openat64(int d, const char* p, int flags, ...) {
    FEDITOR_MODE
    std::string q;
    return ours_at(d, p, q) ? open_at(q, flags) : __real_openat64(d, p, flags, mode);
}
int __wrap_stat64(const char* p, struct stat64* s) { return ours(p) ? fill(p, s) : __real_stat64(p, s); }
int __wrap_lstat64(const char* p, struct stat64* s) { return ours(p) ? fill(p, s) : __real_lstat64(p, s); }
int __wrap_fstatat64(int d, const char* p, struct stat64* s, int f) { std::string q; return ours_at(d, p, q) ? fill(q.c_str(), s) : __real_fstatat64(d, p, s, f); }
#ifndef __ANDROID__ // (a PC with Linux, for the tests: bionic has one dirent and one fopen)
FILE* __real_fopen64(const char*, const char*);
dirent64* __real_readdir64(DIR*);
int __real_statx(int, const char*, int, unsigned, struct statx*);
FILE* __wrap_fopen64(const char* p, const char* m) { return ours(p) ? open_file(p, m) : __real_fopen64(p, m); }
dirent64* __wrap_readdir64(DIR* d) {
    Listing* l = listing(d);
    return l ? next(*l, l->e64) : __real_readdir64(d);
}
int __wrap_statx(int d, const char* p, int f, unsigned m, struct statx* s) {
    std::string q;
    if (!ours_at(d, p, q)) return __real_statx(d, p, f, m, s);
    struct stat st{};
    if (fill(q.c_str(), &st) != 0) return -1;
    std::memset(s, 0, sizeof *s);
    s->stx_mask = STATX_BASIC_STATS;
    s->stx_mode = static_cast<unsigned short>(st.st_mode);
    s->stx_nlink = 1, s->stx_ino = st.st_ino, s->stx_size = static_cast<unsigned long long>(st.st_size);
    s->stx_blksize = 4096;
    s->stx_mtime.tv_sec = s->stx_ctime.tv_sec = s->stx_atime.tv_sec = st.st_mtime;
    return 0;
}
#endif
} // extern "C"
