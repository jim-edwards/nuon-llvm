set(LLVM_LINK_COMPONENTS
  BinaryFormat
  MC
  MCDisassembler
  NUONDesc
  NUONDisassembler
  NUONInfo
  Object
  Support
  TargetParser
  )

add_llvm_tool(nuon-ld
  nuon-ld.cpp
  )
