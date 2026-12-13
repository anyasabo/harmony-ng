/* Tree operations on files without a shell: rm -rf and cp -r.
 *
 * Both functions walk the tree with the *at() calls (openat, fstatat, unlinkat) on open folder
 * file descriptors, and open each folder with O_NOFOLLOW: they never follow a symbolic link, also
 * not one put in place of a folder during the walk. They do not use nftw(): nftw() needs
 * _XOPEN_SOURCE 500 before the first system header, and some test builds force headers in first
 * with -include. */
#ifndef FS_UTIL_H
#define FS_UTIL_H

#ifdef __cplusplus
extern "C" {
#endif

/* Folders deeper than this below the top path are not walked (ELOOP). The limit keeps the stack
 * and the open file descriptors of a walk small.
 * Stack: the remote installs themes with fs_copytree() on its RF thread, which has a 128 KB stack
 * (remote_main.c). -fstack-usage with the 2026.08-1 ARM toolchain and -Os gives 176 bytes for
 * each folder level (fs_copy_at(), and fs_empty_dir() for fs_rmtree()), and one time below the
 * deepest level 8224 bytes for fs_copy_data() or 4128 for fs_copy_link(). For 32 levels:
 * 32 x 176 + 8224 + 24 (fs_copytree) = 13880 bytes, about 14 KB (x86-64 -O2: 32 x 224 + 8256 + 48
 * = 15472). The callers on that thread use about 13 KB (handle_ota_frame() 12144 bytes,
 * ota_install_themes() 504): together about 27 KB of 128 KB. The themes in remote/themes have
 * no subfolders.
 * File descriptors: two for each level of a copy, one for each level of a removal. */
#define FS_TREE_MAX_DEPTH 32

/* rm -rf path: removes path and all that it holds. A symbolic link is removed, not followed. A
 * path that does not exist is not an error. An entry that cannot be removed does not stop the
 * removal of the others. Refuses an empty path and "/" (EINVAL).
 * Returns 0, or -1 with errno of the first failure. */
int fs_rmtree(const char *path);

/* cp -r src dst: copies the file, symbolic link or folder src to the new name dst. dst must not
 * exist (EEXIST). Folders are copied with their contents, regular files with their data and
 * permission bits (the umask applies, as for cp without -p; a folder copy is always writable by
 * its owner), and symbolic links as links, src too. Other types of files are not copied
 * (ENOTSUP). An entry that cannot be copied does not stop the copy of the others. No fsync: the
 * caller syncs when it needs the data on disk.
 * Returns 0, or -1 with errno of the first failure. */
int fs_copytree(const char *src, const char *dst);

#ifdef __cplusplus
}
#endif

#endif /* FS_UTIL_H */
