# Test suite for the NUON LLVM target, the converters and nuon-ld.
#
# Run with LLVM's lit, pointing it at the tools built from the patched tree:
#   python3 <llvm-project>/llvm/utils/lit/lit.py -v test \
#       --param llvm_tools_dir=<build>/bin

import os
import sys

import lit.formats

config.name = "nuon-llvm"
config.test_format = lit.formats.ShTest(execute_external=False)
if sys.platform == "win32":
    config.available_features.add("system-windows")
config.suffixes = [".s", ".txt", ".test", ".ll", ".c", ".cpp"]
# run/ holds programs for utils/nuon-run-tests.py, not lit tests.
config.excludes = ["Inputs", "lit.cfg.py", "run"]
config.test_source_root = os.path.dirname(__file__)
config.test_exec_root = os.path.join(
    lit_config.params.get("build_dir", os.path.join(config.test_source_root, "..", "build")),
    "test")

tools_dir = lit_config.params.get("llvm_tools_dir")
if not tools_dir:
    lit_config.fatal("set --param llvm_tools_dir=<directory with llvm-mc etc.>")
tools_dir = os.path.abspath(tools_dir)

config.environment["PATH"] = os.pathsep.join(
    [tools_dir, config.environment.get("PATH", os.environ.get("PATH", ""))])
for name in ("clang", "llc", "llvm-mc", "llvm-objdump", "llvm-readobj", "nuon-elf2cof",
             "nuon-coffpack", "nuon-createcd", "nuon-vmstrip", "nuon-makeapp",
             "nuon-bmp2mbm", "nuon-mbminfo", "nuon-mbmpos", "nuon-mergembm",
             "nuon-tfn2mbm", "nuon-rgb2ycrcb", "nuon-mbm2bmp", "nuon-ycrcb2bmp", "nuon-m3dinfo",
             "nuon-mergemf", "nuon-splitmf",
             "nuon-blessdriver", "nuon-blessdisk", "nuon-hash-image",
             "nuon-authinfo", "nuon-h2i", "nuon-datatool",
             "nuon-cof2elf", "nuon-ld", "ld.lld",
             "FileCheck", "not", "count"):
    exe = name + (".exe" if sys.platform == "win32" else "")
    if not os.path.exists(os.path.join(tools_dir, exe)):
        lit_config.fatal("missing tool: " + os.path.join(tools_dir, exe))

# LLDB is optional in a local build.
if os.path.exists(os.path.join(tools_dir, "lldb" + (".exe" if sys.platform == "win32" else ""))):
    config.available_features.add("lldb")

config.substitutions.append(("%python", '"%s"' % sys.executable))
config.substitutions.append(
    ("%coffdump", '"%s" "%s"' % (sys.executable,
                                 os.path.join(config.test_source_root,
                                              "Inputs", "coffdump.py"))))
