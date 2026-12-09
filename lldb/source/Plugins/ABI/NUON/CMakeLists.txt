add_lldb_library(lldbPluginABINUON PLUGIN
  ABISysV_nuon.cpp

  LINK_COMPONENTS
    Support
    TargetParser
  LINK_LIBS
    lldbCore
    lldbSymbol
    lldbTarget
    lldbValueObject
  )
