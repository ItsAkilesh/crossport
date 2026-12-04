"""
File: tools/appsweep/modules.py
Purpose: The shared objects each swept program opens with dlopen at run time, which translation must be told about ahead of time
Author: Akilesh
Date: 2026-12-04

The translator cannot see a module a program names only at run time. Each module listed here is staged by run_linux.py (with the
libraries it needs) and translated by run_windows.py through --plugin-dir, so it becomes <name>.dll beside the executable, where the
shim's dlopen looks. Only top-level files are listed: the bundle is flat and subdirectories repeat names (enc/big5.so, enc/trans/big5.so).
"""

# program name -> (directory under the staged appdir, module file names)
RUN_TIME_MODULES = {
    "ruby": ("usr/lib/x86_64-linux-gnu/ruby/3.2.0", ["monitor.so", "etc.so", "stringio.so", "strscan.so", "fcntl.so", "date_core.so", "pathname.so", "continuation.so"]),
    "convert": ("usr/lib/x86_64-linux-gnu/ImageMagick-6.9.12/modules-Q16/coders", ["xc.so", "pnm.so"]),
    "dot": ("usr/lib/x86_64-linux-gnu/graphviz", ["libgvplugin_core.so.6", "libgvplugin_dot_layout.so.6", "libgvplugin_neato_layout.so.6", "libgvplugin_pango.so.6"]),
}
