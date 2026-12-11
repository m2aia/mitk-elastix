mitk_create_module(
  DEPENDS MitkCore MitkMultilabel
  PACKAGES PRIVATE Poco
)

if(MITK_USE_Elastix AND WIN32)
  # elastix.exe/transformix.exe import the ANN DLL shipped in the Elastix archive
  # (ANNlib-5.2.dll, elxANNlib.dll in other releases). It is not a target
  # dependency, so the runtime dependency set does not pick it up.
  foreach(_bindir IN LISTS MITK_INSTALL_BINDIR)
    install(DIRECTORY "${MITK_EXTERNAL_PROJECT_PREFIX}/bin/"
      DESTINATION ${_bindir}
      FILES_MATCHING PATTERN "*ANNlib*.dll"
    )
  endforeach()
endif()

if(BUILD_TESTING)
add_subdirectory(testing)
endif()
