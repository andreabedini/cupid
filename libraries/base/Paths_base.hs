module Paths_base (
        version,
        getBinDir, getLibDir, getDataDir, getLibexecDir,
        getDataFileName
        ) where

import Data.Version

version = Version {versionBranch = [2,0], versionTags = []}

bindir     = "/usr/local/bin"
libdir     = "/usr/local/lib/cupid/packages/base"
datadir    = "/usr/local/share/base-2.0"
libexecdir = "/usr/local/libexec"

getBinDir, getLibDir, getDataDir, getLibexecDir :: IO FilePath
getBinDir = return bindir
getLibDir = return libdir
getDataDir = return datadir
getLibexecDir = return libexecdir

getDataFileName :: FilePath -> IO FilePath
getDataFileName name = return (datadir ++ "/" ++ name)
