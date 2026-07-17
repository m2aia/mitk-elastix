mitk_create_module(
  DEPENDS MitkCore MitkMultilabel
  PACKAGES PRIVATE Poco
)

if(BUILD_TESTING)
add_subdirectory(testing)
endif()
