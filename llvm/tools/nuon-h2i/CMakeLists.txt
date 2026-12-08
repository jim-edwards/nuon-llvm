# nuon-h2i reads C with clang's front end, so it links clang's libraries.
set(LLVM_LINK_COMPONENTS
  Option
  Support
  TargetParser
  )

add_llvm_tool(nuon-h2i
  nuon-h2i.cpp
  )
target_include_directories(nuon-h2i PRIVATE
  ${LLVM_MAIN_SRC_DIR}/../clang/include
  ${LLVM_BINARY_DIR}/tools/clang/include
  )
target_link_libraries(nuon-h2i PRIVATE
  clangAST
  clangBasic
  clangDriver
  clangFrontend
  clangLex
  clangParse
  clangSema
  clangSerialization
  )
add_dependencies(nuon-h2i clang-tablegen-targets)
