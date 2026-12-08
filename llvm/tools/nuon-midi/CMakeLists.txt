# The MIDI tools: nuon-mergemf, which replaces the SDK's mergemf, and
# nuon-splitmf, which goes the other way. They share MIDI.cpp.
set(LLVM_LINK_COMPONENTS
  Support
  )

foreach(tool nuon-mergemf nuon-splitmf)
  add_llvm_tool(${tool}
    ${tool}.cpp
    MIDI.cpp
    PARTIAL_SOURCES_INTENDED
    )
endforeach()
