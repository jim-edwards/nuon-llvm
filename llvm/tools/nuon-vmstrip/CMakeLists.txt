set(LLVM_LINK_COMPONENTS
  Support
  )

add_llvm_tool(nuon-vmstrip
  nuon-vmstrip.cpp
  )
