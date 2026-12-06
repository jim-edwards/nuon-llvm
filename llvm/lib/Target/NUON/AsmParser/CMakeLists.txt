add_llvm_component_library(LLVMNUONAsmParser
  NUONAsmParser.cpp

  LINK_COMPONENTS
  MC
  MCParser
  Support
  NUONDesc
  NUONInfo

  ADD_TO_COMPONENT
  NUON
  )
