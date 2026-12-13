# Install a release

Install Cupid from a binary archive on the
[releases page](https://github.com/andreabedini/cupid/releases),
without building it.  One command does the whole job; the steps it
takes are also written out below, for doing them by hand.

## Prerequisites

- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36 or
  later), or macOS 13 or later; on x86-64 or ARM64.  On Linux, `cupid`
  needs nothing beyond glibc; line editing is built in
- or Windows 10 or later, on x86-64
- a C compiler, only to use `cupid --ffi`: `gcc` on Linux, `cc` on macOS
  (Xcode's command line tools), MinGW-w64 gcc for the UCRT on Windows

## The one-line install

On Linux and macOS:

```sh
curl -fsSL https://cupid-haskell.org/install.sh | sh
```

On Windows, in PowerShell:

```powershell
irm https://cupid-haskell.org/install.ps1 | iex
```

Either script finds the latest release, downloads the archive for your
system, checks it against `SHA256SUMS` from the same release and unpacks
it.  If `gh` is installed and signed in, it also checks the archive's
build attestation (see [Check that CI built it](#2-check-that-ci-built-it))
and refuses an archive that fails.  Nothing needs root or administrator
rights.  On Linux and macOS the release goes in
`~/.local/opt/cupid-VERSION-TARGET` and `cupid` is linked into
`~/.local/bin`; if that directory is not on your PATH, the script prints
the line to add.  On Windows it goes in `%LOCALAPPDATA%\Programs` and its
`bin` directory is added to your user PATH.

Three environment variables change what the scripts do:

| Variable            | Meaning                                            | Default                          |
|---------------------|----------------------------------------------------|----------------------------------|
| `CUPID_VERSION`     | the version to install, such as `0.1.0`            | the latest release               |
| `CUPID_INSTALL_DIR` | where the release directory goes                   | `~/.local/opt` or `%LOCALAPPDATA%\Programs` |
| `CUPID_BIN_DIR`     | where the `cupid` link goes (Linux and macOS only) | `~/.local/bin`                   |

For example, to install a particular version somewhere else:

```sh
curl -fsSL https://cupid-haskell.org/install.sh | CUPID_VERSION=0.1.0 CUPID_INSTALL_DIR="$HOME/opt" sh
```

Read the script before you run it if you like:
[install.sh](https://cupid-haskell.org/install.sh),
[install.ps1](https://cupid-haskell.org/install.ps1).

## With packslip or mise

Releases after 0.3.0 also carry `packslip.sigstore.json`, a
[packslip](https://packslip.dev): a list of the release's files, with
each archive's platform, digest and the oldest system it runs on,
signed by the same workflow that made the build attestations.  A tool
that reads it picks the archive for your machine, checks that the
release was signed by this repository's CI and that the download matches
the list, and refuses it otherwise.  No `gh` is needed for any of that.

With the `packslip` command:

```sh
packslip install andreabedini/cupid
```

With [mise](https://mise.jdx.dev) 2026.9.2 or later:

```sh
mise use -g packslip:github.com/andreabedini/cupid
```

Either keeps the whole unpacked release and puts only `cupid` on your
PATH, which is all `cupid` needs to find its libraries; mise also
installs the man page.  `packslip` itself has no build for Intel Macs,
but mise checks packslips without it, on every system it runs on.

## The same by hand

### 1. Download and check the archive

Pick the archive for your system: `cupid-VERSION-TARGET.tar.gz` with
TARGET one of `x86_64-linux`, `aarch64-linux`, `x86_64-macos` and
`aarch64-macos`, or `cupid-VERSION-x86_64-windows.zip`.  Check it
against `SHA256SUMS` from the same release:

```sh
sha256sum --ignore-missing -c SHA256SUMS
```

On macOS, use `shasum -a 256 --ignore-missing -c SHA256SUMS`.  On
Windows, compare the hash PowerShell prints with the line for the
archive in `SHA256SUMS`:

```powershell
(Get-FileHash cupid-VERSION-x86_64-windows.zip).Hash
```

The checksum shows the download is intact.  It does not show who made
the file, since `SHA256SUMS` comes from the same place; the next step
does that.

### 2. Check that CI built it

When CI publishes a release it records a
[build attestation](https://docs.github.com/en/actions/concepts/security/artifact-attestations)
for every file in it: a statement, signed through Sigstore with a
certificate GitHub issues to the workflow run, that the file was
produced by this repository's `release.yml` workflow on `main`.
Checking it proves the archive is the one CI built, not a substitute.
It needs `gh`, signed in to any GitHub account:

```sh
gh attestation verify cupid-VERSION-TARGET.tar.gz --repo andreabedini/cupid --signer-workflow andreabedini/cupid/.github/workflows/release.yml
```

The command fetches the attestation from GitHub, checks the signature
and that the file's digest is the one attested, and exits with a
failure if anything does not match.  The `--signer-workflow` option
pins the identity to the release workflow; without it, an attestation
from any workflow in the repository would pass.  The same command
checks `SHA256SUMS` and the source distribution.

Releases up to 0.3.0 were published by `ci.yml` itself, so for those
give `--signer-workflow andreabedini/cupid/.github/workflows/ci.yml`
instead.

### 3. Unpack it anywhere

```sh
mkdir -p ~/.local/opt ~/.local/bin
tar -xzf cupid-VERSION-TARGET.tar.gz -C ~/.local/opt
```

On Windows:

```powershell
Expand-Archive cupid-VERSION-x86_64-windows.zip $env:LOCALAPPDATA\Programs
```

The archive has one directory, `cupid-VERSION-TARGET`, with `bin`,
`lib/cupid` and `share/man` inside.  `cupid` finds its libraries
relative to itself, so the directory can go anywhere and move later.

### 4. Put `cupid` on your PATH

```sh
ln -s ~/.local/opt/cupid-VERSION-TARGET/bin/cupid ~/.local/bin/
```

On Windows, add the `bin` directory to your user PATH, then open a new
terminal:

```powershell
$bin = "$env:LOCALAPPDATA\Programs\cupid-VERSION-x86_64-windows\bin"
[Environment]::SetEnvironmentVariable('Path', "$bin;" + [Environment]::GetEnvironmentVariable('Path', 'User'), 'User')
```

## Verify it worked

```sh
cupid
```

```
Cupid VERSION, a Haskell interpreter based on Hugs 98
Type :help for help.
```

If it stops with `FATAL ERROR: Unable to load Prelude`, `CUPIDDIR` is
probably set in your environment and points somewhere else; unset it.

## See also

- [Build Cupid on Linux and macOS](build-on-linux-and-macos.md) and
  [Build Cupid on Windows](build-on-windows.md), to build from source
- [Getting started with Cupid](getting-started.md), for a
  first session once it is installed
