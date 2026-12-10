project(org_mitk_gui_qt_elastix_registration)

# Batch warping of ion images (one per centroid of an m2::IntervalVector) needs m2::SpectrumImage
# from M2aiaCore. Without it (mitk-elastix built without M2aia) the plugin builds without that feature.
set(_elastix_registration_module_depends MitkQtWidgetsExt MitkElastix org_mitk_gui_qt_elastix_common)
if(TARGET M2aiaCore)
  list(APPEND _elastix_registration_module_depends M2aiaCore)
endif()

mitk_create_plugin(
  EXPORT_DIRECTIVE ELASTIX_REGISTRATION_EXPORT
  EXPORTED_INCLUDE_SUFFIXES src
  MODULE_DEPENDS ${_elastix_registration_module_depends}
)

if(TARGET M2aiaCore)
  target_compile_definitions(${PLUGIN_TARGET} PRIVATE ELASTIX_REGISTRATION_WITH_M2AIA)
endif()
