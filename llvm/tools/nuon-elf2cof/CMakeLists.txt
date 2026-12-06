set(LLVM_LINK_COMPONENTS
  BinaryFormat
  Object
  Support
  )

add_llvm_tool(nuon-elf2cof
  nuon-elf2cof.cpp
  )
