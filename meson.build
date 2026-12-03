project('cupid', 'c',
  version: '0.2.0',
  license: 'BSD-3-Clause',
  meson_version: '>= 1.1.0',
  # c2x is C23 under the name it had before ratification: gcc and clang
  # have accepted it since 2019, and meson 1.3 (Ubuntu 24.04) rejects c23.
  default_options: ['c_std=c2x', 'buildtype=debugoptimized', 'warning_level=1'])

# The string the banner and :version print.  The release task sets the
# version above and nowhere else.
cupid_version_string = meson.project_version()

cc = meson.get_compiler('c')
host = host_machine.system()
is_windows = host == 'windows'

# Operating system name in the spelling the Haskell libraries test for;
# it is written into the generated src/platform.h.
host_os_names = {
  'linux': 'linux',
  'darwin': 'darwin',
  'windows': 'mingw32',
  'freebsd': 'freebsd',
  'dragonfly': 'freebsd',
  'netbsd': 'netbsd',
  'openbsd': 'openbsd',
}
if host not in host_os_names
  error('Cupid supports Linux, macOS, Windows and the BSDs only (host is @0@)'.format(host))
endif
host_os = host_os_names[host]

# ---------------------------------------------------------------------------
# Install layout
# ---------------------------------------------------------------------------

prefix = get_option('prefix')
bindir = prefix / get_option('bindir')
libdir = prefix / get_option('libdir')
datadir = prefix / get_option('datadir')
cupiddir = get_option('cupiddir')
# The library directory relative to the directory of the executable, with
# which an installation that has been moved finds its libraries; see
# cupiddir() in src/machdep.c.  Only for the default library directory, and
# only when the executable and the libraries are both under the prefix.
cupiddir_from_bindir = ''
if cupiddir == ''
  cupiddir = libdir / 'cupid'
  fs = import('fs')
  if not fs.is_absolute(get_option('bindir')) and not fs.is_absolute(get_option('libdir'))
    foreach part : get_option('bindir').split('/')
      if part != '' and part != '.'
        cupiddir_from_bindir += '../'
      endif
    endforeach
    cupiddir_from_bindir += get_option('libdir') / 'cupid'
  endif
endif

if is_windows
  # Doubled: the string becomes a C string literal
  cupidpath = '.;{Cupid}\\\\packages\\\\*'
  cupidsuffixes = '.hs;.lhs'
else
  cupidpath = '.:{Home}/lib/cupid/packages/*:{Cupid}/packages/*'
  cupidsuffixes = '.hs:.lhs'
endif

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------

libm = cc.find_library('m', required: false)
libdl = cc.find_library('dl', required: false)

line_editor = get_option('line-editor')

# isocline: a subproject with a build file of ours, see subprojects/.  Its
# warnings are its own, so they don't fail a --werror build of Cupid.
use_isocline = line_editor == 'isocline'
line_editor_dep = []
if use_isocline
  line_editor_dep = [dependency('isocline',
    default_options: ['warning_level=0', 'werror=false'])]
endif

# hp2ps runs where Cupid runs, so a cross build cannot look for it here
have_hp2ps = not meson.is_cross_build() and find_program('hp2ps', required: false).found()

# The command cupid --ffi runs to turn generated C into a loadable library
cc_cmd = ' '.join(cc.cmd_array())
if host == 'darwin'
  dll_flags = '-bundle -undefined dynamic_lookup'
elif is_windows
  dll_flags = cc.get_argument_syntax() == 'msvc' ? '/LD' : '-shared'
else
  dll_flags = '-shared -fPIC'
endif
mkdll_cmd = cc_cmd + ' ' + dll_flags

# ---------------------------------------------------------------------------
# config.h: what this build was configured with, such as options, paths and
# tools; platform facts live in src/sysdeps.h and the generated src/platform.h
# ---------------------------------------------------------------------------

# A debug build checks what the others take on trust: it keeps assertions,
# checks the shapes of cells at the type checker's entry points (CHECK_TAGS,
# src/tagcheck.h) and has a printer to call from a debugger (DEBUG_PRINTER)
debug_build = get_option('buildtype') == 'debug'
if not debug_build
  add_project_arguments('-DNDEBUG=1', language: 'c')
endif

conf = configuration_data()
conf.set_quoted('CUPID_VERSION', cupid_version_string)
conf.set_quoted('CUPIDDIR', cupiddir)
if cupiddir_from_bindir != ''
  conf.set_quoted('CUPIDDIR_FROM_BINDIR', cupiddir_from_bindir)
endif
conf.set_quoted('CUPIDPATH', cupidpath)
conf.set_quoted('CUPIDSUFFIXES', cupidsuffixes)
conf.set_quoted('MKDLL_CMD', mkdll_cmd)
conf.set('USE_PREPROCESSOR', 1)
if use_isocline
  conf.set('USE_ISOCLINE', 1)
endif
if get_option('char-encoding') == 'utf8'
  conf.set('CHAR_ENCODING_UTF8', 1)
elif get_option('char-encoding') == 'locale'
  conf.set('CHAR_ENCODING_LOCALE', 1)
endif
if have_hp2ps
  conf.set('HAVE_HP2PS', 1)
endif

option_macros = {
  'profiling': ['PROFILING'],
}
foreach opt, macros : option_macros
  if get_option(opt)
    foreach macro : macros
      conf.set(macro, 1)
    endforeach
  endif
endforeach
if debug_build
  conf.set('CHECK_TAGS', 1)
  conf.set('DEBUG_PRINTER', 1)
endif

# ---------------------------------------------------------------------------
# Subdirectories
# ---------------------------------------------------------------------------

subdir('src')
if get_option('libraries')
  subdir('libraries')
  subdir('tests')
endif
subdir('docs')

install_subdir('demos', install_dir: cupiddir)
install_data('README.md', 'License', 'Credits', install_dir: cupiddir)

summary({
  'cupiddir': cupiddir,
  'line editor': line_editor,
  'character encoding': get_option('char-encoding'),
  'Haskell libraries': get_option('libraries'),
  'cupid --ffi compile command': mkdll_cmd,
}, section: 'Configuration')
