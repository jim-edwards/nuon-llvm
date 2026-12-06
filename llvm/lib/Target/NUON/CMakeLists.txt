add_llvm_component_group(NUON)

set(LLVM_TARGET_DEFINITIONS NUON.td)

tablegen(LLVM NUONGenAsmMatcher.inc -gen-asm-matcher)
tablegen(LLVM NUONGenAsmWriter.inc -gen-asm-writer)
tablegen(LLVM NUONGenDisassemblerTables.inc -gen-disassembler)
tablegen(LLVM NUONGenInstrInfo.inc -gen-instr-info)
tablegen(LLVM NUONGenMCCodeEmitter.inc -gen-emitter)
tablegen(LLVM NUONGenRegisterInfo.inc -gen-register-info)
tablegen(LLVM NUONGenSubtargetInfo.inc -gen-subtarget)

add_public_tablegen_target(NUONCommonTableGen)

# There is no code generator yet. This library only provides the
# LLVMInitializeNUONTarget entry point that InitializeAllTargets() expects.
add_llvm_target(NUONCodeGen
  NUONTargetMachine.cpp

  LINK_COMPONENTS
  Support
  NUONInfo

  ADD_TO_COMPONENT
  NUON
  )

add_subdirectory(AsmParser)
add_subdirectory(Disassembler)
add_subdirectory(MCTargetDesc)
add_subdirectory(TargetInfo)
