gdk_ios_sources = files([
  'gdkiosinit.c',
  'gdkiosdisplay.c',
  'gdkiosmonitor.c',
  'gdkioskeymap.c',
  'gdkiosdevice.c',
  'gdkiosseat.c',
  'gdkiossurface.c',
  'gdkiostoplevel.c',
  'gdkiospopup.c',
  'gdkioscairocontext.c',
  'gdkiosevents.c',
  'gdkioskeysyms.c',
  'gdkiosutils.c',
  'gdkiosview.c',
  'gdkiosappdelegate.c',
  'gdkiosclipboard.c',
  'gdkiosdnd.c',
  'gdkiosdrag.c',
  'gdkiosdrop.c',
])

if have_vulkan
  gdk_ios_sources += files([
    'gdkiosmetalcontext.c',
    'gdkiosvulkancontext.c',
  ])
endif

gdk_ios_public_headers = files([
  'gdkios.h',
  'gdkiosinit.h',
  'gdkiosdisplay.h',
  'gdkiosmonitor.h',
  'gdkiosdevice.h',
  'gdkiosseat.h',
  'gdkiossurface.h',
])

install_headers(gdk_ios_public_headers, subdir: 'gtk-4.0/gdk/ios/')

gdk_ios_frameworks = [
  'UIKit',
  'QuartzCore',
  'CoreGraphics',
  'CoreFoundation',
  'Foundation',
  'Metal',
]

gdk_ios_deps = [
  dependency('appleframeworks', modules: gdk_ios_frameworks),
]

# Objective-C is compiled through the C compiler with -xobjective-c, as in
# the macOS backend. ARC is required for the __bridge ownership transfers.
libgdk_ios = static_library('gdk-ios',
  sources: [ gdk_ios_sources, gdk_gen_headers ],
  include_directories: [ confinc, gdkinc, ],
  c_args: [ libgdk_c_args, common_cflags, '-xobjective-c', '-fobjc-arc', '-fblocks', ],
  dependencies: [ gdk_deps, gdk_ios_deps, ],
  gnu_symbol_visibility: symbol_visibility,
)
