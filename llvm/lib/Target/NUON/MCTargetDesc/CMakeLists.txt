add_llvm_component_library(LLVMNUONDesc
  NUONAsmBackend.cpp
  NUONBaseInfo.cpp
  NUONELFObjectWriter.cpp
  NUONInstPrinter.cpp
  NUONMCAsmInfo.cpp
  NUONMCCodeEmitter.cpp
  NUONMCTargetDesc.cpp
  NUONPacket.cpp

  LINK_COMPONENTS
  MC
  Support
  TargetParser
  NUONInfo

  ADD_TO_COMPONENT
  NUON
  )
