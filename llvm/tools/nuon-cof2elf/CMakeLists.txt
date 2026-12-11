set(LLVM_LINK_COMPONENTS
  BinaryFormat
  Object
  Support
  )

add_llvm_tool(nuon-cof2elf
  nuon-cof2elf.cpp
  program.cpp
  )
