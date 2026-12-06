set(LLVM_LINK_COMPONENTS
  BinaryFormat
  Object
  Support
  )

add_llvm_tool(nuon-ld
  nuon-ld.cpp
  )
