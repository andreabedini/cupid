# isocline's own build is CMake, which wants a C++ compiler and an
# assembler and builds the examples too.  The library is one translation
# unit, src/isocline.c, which includes the rest.
project('isocline', 'c',
  version: '1.1.0',
  license: 'MIT',
  default_options: ['c_std=c99', 'warning_level=0', 'werror=false'])

inc = include_directories('include')
lib = static_library('isocline', 'src/isocline.c',
  include_directories: inc,
  c_args: ['-DIC_NO_DEBUG_MSG'],
  gnu_symbol_visibility: 'hidden')
isocline_dep = declare_dependency(link_with: lib, include_directories: inc)
meson.override_dependency('isocline', isocline_dep)
