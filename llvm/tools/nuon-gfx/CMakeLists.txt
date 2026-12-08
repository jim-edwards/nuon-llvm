# The graphics tools: replacements for the SDK's converters and MBM tools,
# and tools that turn NUON pixel data back into BMP files. They share
# NUONGfx.cpp, so they live in one directory.
set(LLVM_LINK_COMPONENTS
  Support
  )

foreach(tool nuon-bmp2mbm nuon-mbminfo nuon-mbmpos nuon-mergembm
    nuon-tfn2mbm nuon-rgb2ycrcb nuon-mbm2bmp nuon-ycrcb2bmp nuon-m3dinfo)
  add_llvm_tool(${tool}
    ${tool}.cpp
    NUONGfx.cpp
    PARTIAL_SOURCES_INTENDED
    )
endforeach()
