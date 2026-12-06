add_llvm_component_library(LLVMNUONInfo
  NUONTargetInfo.cpp

  LINK_COMPONENTS
  MC
  Support

  ADD_TO_COMPONENT
  NUON
  )
