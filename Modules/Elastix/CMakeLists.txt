

mitk_create_module(
  DEPENDS PUBLIC MitkCore MitkMultilabel
  PACKAGE_DEPENDS PUBLIC Poco Boost
)


if(BUILD_TESTING)
add_subdirectory(testing)
endif()
