/*
 * Primitives needed to implement the Haskell 98 Directory module.
 *
 * Compiled as its own translation unit; see builtin.h for the toolkit.
 */

#include "prelude.h"
#include "storage.h"
#include "connect.h"
#include "builtin.h"
#include <sys/types.h>
#include <sys/stat.h>
#if HAVE_UNISTD_H
# include <unistd.h>
#endif
#include <errno.h>
#include <fcntl.h>
#if HAVE_IO_H
# include <io.h>
#endif
#if HAVE_WINDOWS_H
# include <windows.h>
#endif
#if HAVE_DIRENT_H
# include <dirent.h>
#endif
#if HAVE_DIRECT_H
# include <direct.h>
#endif

/* --------------------------------------------------------------------------
 * Directory primitive table:
 * ------------------------------------------------------------------------*/

PROTO_PRIM(primCreateDirectory);
PROTO_PRIM(primRemoveDirectory);
PROTO_PRIM(primRemoveFile);
PROTO_PRIM(primRenameDirectory);
PROTO_PRIM(primRenameFile);
PROTO_PRIM(primGetDirectory);
PROTO_PRIM(primSetDirectory);
PROTO_PRIM(primFileExist);
PROTO_PRIM(primDirExist);
PROTO_PRIM(primGetPermissions);
PROTO_PRIM(primSetPermissions);
PROTO_PRIM(primGetDirContents);
PROTO_PRIM(primGetModTime);

static struct cupid_primitive dirPrimTable[] = {
    {"createDirectory", 1 + IOArity, primCreateDirectory},
    {"removeDirectory", 1 + IOArity, primRemoveDirectory},
    {"removeFile", 1 + IOArity, primRemoveFile},
    {"renameDirectory", 2 + IOArity, primRenameDirectory},
    {"renameFile", 2 + IOArity, primRenameFile},
    {"getCurrentDirectory", 0 + IOArity, primGetDirectory},
    {"setCurrentDirectory", 1 + IOArity, primSetDirectory},
    {"doesFileExist", 1 + IOArity, primFileExist},
    {"doesDirectoryExist", 1 + IOArity, primDirExist},
    {"getPerms", 1 + IOArity, primGetPermissions},
    {"setPerms", 5 + IOArity, primSetPermissions},
    {"getDirContents", 1 + IOArity, primGetDirContents},
    {"getModTime", 1 + IOArity, primGetModTime},

    {0, 0, 0}};

struct cupid_primInfo dirPrims = {NULL, dirPrimTable, 0};

static bool isDirectory(char *);

#define ToBool(v) ((v) ? nameTrue : nameFalse)

/* Not every <sys/stat.h> defines these helper macros.  The assumption here is
 * that S_ISDIR() and friends are CPP macros. */
#if !defined(S_ISDIR)
# define S_ISDIR(st_mode) ((st_mode & S_IFMT) == S_IFDIR)
#endif

#if !defined(S_ISREG)
# define S_ISREG(st_mode) ((st_mode & S_IFMT) == S_IFREG)
#endif

/* --------------------------------------------------------------------------
 * Directory primitives:
 * ------------------------------------------------------------------------*/

/* Create a directory, :: String -> IO () */
primFun(primCreateDirectory) {
    int rc;
    char *s = evalName(IOArg(1));

    if (!s) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.createDirectory",
                         "illegal directory name", &IOArg(1)));
    }

#if mingw32_HOST_OS
    rc = mkdir(s);
#else
    rc = mkdir(s, 0777);
#endif
    if (rc != 0)
        throwErrno("Directory.createDirectory", false, NO_HANDLE, &IOArg(1));
    IOReturn(nameUnit);
}

/* Remove a directory */
primFun(primRemoveDirectory) {
    int rc;
    char *s = evalName(IOArg(1));

    if (!s) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.removeDirectory",
                         "illegal directory name", &IOArg(1)));
    }

    rc = rmdir(s);

    if (rc != 0)
        throwErrno("Directory.removeDirectory", false, NO_HANDLE, &IOArg(1));
    IOReturn(nameUnit);
}

/* Remove a file */
primFun(primRemoveFile) {
    int rc;
    char *s = evalName(IOArg(1));

    if (!s) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.removeFile",
                         "illegal file name", &IOArg(1)));
    }

    rc = unlink(s);

    if (rc != 0)
        throwErrno("Directory.removeFile", true, NO_HANDLE, &IOArg(1));
    IOReturn(nameUnit);
}

/* Pair of macros for creating temporary strings */
#define ALLOC_STRING(x) (char *)malloc(sizeof(char) * (x + 1))
#define FREE_STRING(x) free(x)

/* Rename a directory */
primFun(primRenameDirectory) {
    int rc;
    char *tmpStr;
    char *to;
    char *from;

    tmpStr = evalName(IOArg(1));
    if (!tmpStr) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.renameDirectory",
                         "illegal directory name", &IOArg(1)));
    }
    to = ALLOC_STRING(strlen(tmpStr));
    strcpy(to, tmpStr);

    from = evalName(IOArg(2));
    if (!from) {
        FREE_STRING(to);
        IOFail(mkIOError(NULL, nameIllegal, "Directory.renameDirectory",
                         "illegal directory name", &IOArg(2)));
    }

    rc = rename(from, to);

    FREE_STRING(to);

    if (rc != 0)
        throwErrno("Directory.renameDirectory", false, NO_HANDLE, &IOArg(1));
    IOReturn(nameUnit);
}

/* Rename a file */
primFun(primRenameFile) {
    int rc;
    char *tmpStr;
    char *to;
    char *from;

    tmpStr = evalName(IOArg(1));
    if (!tmpStr) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.renameFile",
                         "illegal file name", &IOArg(1)));
    }
    to = ALLOC_STRING(strlen(tmpStr));
    strcpy(to, tmpStr);

    from = evalName(IOArg(2));
    if (!from) {
        FREE_STRING(to);
        IOFail(mkIOError(NULL, nameIllegal, "Directory.renameFile",
                         "illegal file name", &IOArg(2)));
    }

    if (isDirectory(from)) {
        FREE_STRING(to);
        IOFail(mkIOError(NULL, namePermDenied, "Directory.renameFile",
                         "is a directory", &IOArg(2)));
    }

    if (isDirectory(to)) {
        FREE_STRING(to);
        IOFail(mkIOError(NULL, namePermDenied, "Directory.renameFile",
                         "is a directory", &IOArg(1)));
    }

    rc = rename(from, to);

    FREE_STRING(to);

    if (rc != 0)
        throwErrno("Directory.renameFile", true, NO_HANDLE, &IOArg(1));
    IOReturn(nameUnit);
}

/* IO String - get current directory. */
primFun(primGetDirectory) {
    char buffer[FILENAME_MAX + 1];
    if ((char *)(getcwd(buffer, FILENAME_MAX)) == (char *)NULL)
        throwErrno("Directory.getCurrentDirectory", false, NO_HANDLE, NULL);
    pushString(buffer);
    IOReturn(pop());
}

/* String -> IO () - set current directory. */
primFun(primSetDirectory) {
    int rc;
    char *s = evalName(IOArg(1));

    if (!s) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.setCurrentDirectory",
                         "illegal directory name", &IOArg(1)));
    }

    rc = chdir(s);

    if (rc != 0)
        throwErrno("Directory.setCurrentDirectory", false, NO_HANDLE,
                   &IOArg(1));
    IOReturn(nameUnit);
}

/* FilePath -> IO Bool - check to see if file exists. */
primFun(primFileExist) {
    int rc;
    char *s = evalName(IOArg(1));
    struct stat st;

    if (!s) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.doesFileExist",
                         "illegal file name", &IOArg(1)));
    }

    rc = stat(s, &st);

    IOBoolResult(rc == 0 && !S_ISDIR(st.st_mode));
}

/* FilePath -> IO Bool - check to see if directory exists. */
primFun(primDirExist) {
    char *s = evalName(IOArg(1));

    if (!s) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.doesDirectoryExist",
                         "illegal directory name", &IOArg(1)));
    }
    IOBoolResult(isDirectory(s));
}

static bool isDirectory(char *s) {
    int rc;
    struct stat st;
#ifdef _WIN32
    /* For whatever reason, stat()ing a directory name
   * like "foo/" returns an error, while both "foo" and "foo/."
   * is fine. We want them all to be treated equal.
   */
    int len = strlen(s);
    while (len > 0 && (s[len - 1] == '/' || s[len - 1] == '\\')) {
        s[len - 1] = '\0';
        len--;
    }
#endif
    rc = stat(s, &st);
    return (rc == 0 && S_ISDIR(st.st_mode));
}

/* FilePath -> IO (Bool,Bool,Bool,Bool) */
primFun(primGetPermissions) {
    int rc;
    char *s = evalName(IOArg(1));
    struct stat st;
    int isR, isW, isX;

    if (!s) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.getPermissions",
                         "illegal file name", &IOArg(1)));
    }

    isR = access(s, R_OK);
    isW = access(s, W_OK);
    isX = access(s, X_OK);
    rc = stat(s, &st);

    if (rc != 0)
        throwErrno("Directory.getPermissions", false, NO_HANDLE, &IOArg(1));
    IOReturn(ap(ap(ap(ap(mkTuple(4), ToBool(isR == 0)), ToBool(isW == 0)),
                   ToBool(isX == 0 && !S_ISDIR(st.st_mode))),
                ToBool(isX == 0 && S_ISDIR(st.st_mode))));
}

#define EVAL_BOOL(x, y)                                                        \
    eval(y);                                                                   \
    if (whnfHead == nameTrue) {                                                \
        x = true;                                                              \
    } else if (whnfHead == nameFalse) {                                        \
        x = false;                                                             \
    } else {                                                                   \
        IOFail(mkIOError(NULL, nameIllegal, "Directory.setPermissions",        \
                         "illegal flag", NULL));                               \
    }

#define READ_FLAG S_IRUSR
#define WRITE_FLAG S_IWUSR
#define EXEC_FLAG S_IXUSR

#define SET_CHMOD_FLAG(x, y) (x ? y : 0)

/* FilePath -> Bool -> Bool -> Bool -> Bool -> IO () */
primFun(primSetPermissions) {
    int rc;
    char *str;
    struct stat st;

    bool r;
    bool w;
    bool e;
    bool s;

    EVAL_BOOL(s, IOArg(1));
    EVAL_BOOL(e, IOArg(2));
    EVAL_BOOL(w, IOArg(3));
    EVAL_BOOL(r, IOArg(4));

    str = evalName(IOArg(5));

    if (!str) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.setPermissions",
                         "illegal file name", &IOArg(5)));
    }

    rc = stat(str, &st);
    if (rc == 0)
        rc = chmod(str, (st.st_mode & ~(READ_FLAG | WRITE_FLAG | EXEC_FLAG)) |
                            SET_CHMOD_FLAG(r, READ_FLAG) |
                            SET_CHMOD_FLAG(w, WRITE_FLAG) |
                            SET_CHMOD_FLAG(e || s, EXEC_FLAG));

    if (rc != 0)
        throwErrno("Directory.setPermissions", true, NO_HANDLE, &IOArg(5));
    IOReturn(nameUnit);
}

/* Pedantically remove these local defs. */
#undef READ_FLAG
#undef WRITE_FLAG
#undef EXEC_FLAG
#undef SET_CHMOD_FLAG

/* FilePath -> IO [FilePath] */
primFun(primGetDirContents) {
#if HAVE_DIRENT_H
    /* opendir() / readdir() implementation. */
    DIR *dir;
    struct dirent *pDir;
    Cell ls;
    char *fName = evalName(IOArg(1));

    if (!fName) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.getDirectoryContents",
                         "illegal file name", &IOArg(1)));
    }

    dir = opendir(fName);

    if (dir == NULL)
        throwErrno("Directory.getDirectoryContents", false, NO_HANDLE,
                   &IOArg(1));

    ls = nameNil;

    /* To ensure that the test below doesn't
     succeed just because the impl of readdir()
     'forgot' to reset 'errno', do it ourselves. */
    errno = 0;

    while ((pDir = readdir(dir))) {
        Cell n;
        push(ls);
        pushString(pDir->d_name);
        n = ap(nameCons, pop());
        ls = ap(n, pop());
    }

    if (errno != 0
# if mingw32_HOST_OS
        && errno != ENOENT
# endif
    ) {
        int rc = errno;
        closedir(dir);
        errno = rc;
        throwErrno("Directory.getDirectoryContents", false, NO_HANDLE,
                   &IOArg(1));
    }

    closedir(dir);
    IOReturn(ls);

#else
    /* Sorry, don't know how to access a directory on your platform */
    IOFail(mkIOError(NULL, nameIllegal, "Directory.getDirectoryContents",
                     "operation not supported", &IOArg(1)));
#endif
}

/* FilePath -> IO Int{-time_t-} - get the mod. time of the file/directory. */
primFun(primGetModTime) {
    int rc;
    char *s = evalName(IOArg(1));
    struct stat st;

    if (!s) {
        IOFail(mkIOError(NULL, nameIllegal, "Directory.getModificationTime",
                         "illegal file name", &IOArg(1)));
    }

    rc = stat(s, &st);

    if (rc < 0)
        throwErrno("Directory.getModificationTime", true, NO_HANDLE, &IOArg(1));
    IOReturn(mkInt(st.st_mtime));
}
