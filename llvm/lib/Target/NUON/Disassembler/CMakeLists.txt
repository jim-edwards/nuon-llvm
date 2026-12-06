add_llvm_component_library(LLVMNUONDisassembler
  NUONDisassembler.cpp

  LINK_COMPONENTS
  MC
  MCDisassembler
  Support
  NUONDesc
  NUONInfo

  ADD_TO_COMPONENT
  NUON
  )
