find_package(ViginityClients REQUIRED COMPONENTS appearance)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Xcursor REQUIRED IMPORTED_TARGET xcursor)
target_link_libraries(settings-core PUBLIC Viginity::AppearanceClient PkgConfig::Xcursor)
