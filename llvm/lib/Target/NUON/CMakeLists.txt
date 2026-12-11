add_llvm_component_group(NUON)

set(LLVM_TARGET_DEFINITIONS NUON.td)

tablegen(LLVM NUONGenAsmMatcher.inc -gen-asm-matcher)
tablegen(LLVM NUONGenAsmWriter.inc -gen-asm-writer)
tablegen(LLVM NUONGenDAGISel.inc -gen-dag-isel)
tablegen(LLVM NUONGenDisassemblerTables.inc -gen-disassembler)
tablegen(LLVM NUONGenInstrInfo.inc -gen-instr-info)
tablegen(LLVM NUONGenMCCodeEmitter.inc -gen-emitter)
tablegen(LLVM NUONGenRegisterInfo.inc -gen-register-info)
tablegen(LLVM NUONGenSDNodeInfo.inc -gen-sd-node-info)
tablegen(LLVM NUONGenSubtargetInfo.inc -gen-subtarget)

add_public_tablegen_target(NUONCommonTableGen)

add_llvm_target(NUONCodeGen
  NUONAsmPrinter.cpp
  NUONFrameLowering.cpp
  NUONInstrInfo.cpp
  NUONISelDAGToDAG.cpp
  NUONInlineAsm.cpp
  NUONISelLowering.cpp
  NUONLoopCounter.cpp
  NUONPacketizer.cpp
  NUONRegisterInfo.cpp
  NUONSelectionDAGInfo.cpp
  NUONShrink.cpp
  NUONSubtarget.cpp
  NUONTargetMachine.cpp
  NUONTargetTransformInfo.cpp

  LINK_COMPONENTS
  Analysis
  AsmPrinter
  CodeGen
  CodeGenTypes
  Core
  MC
  NUONDesc
  NUONInfo
  SelectionDAG
  Support
  Target
  TargetParser
  TransformUtils

  ADD_TO_COMPONENT
  NUON
  )

add_subdirectory(AsmParser)
add_subdirectory(Disassembler)
add_subdirectory(MCTargetDesc)
add_subdirectory(TargetInfo)
