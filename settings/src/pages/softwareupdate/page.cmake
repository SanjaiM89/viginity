find_package(ViginityClients REQUIRED COMPONENTS packagekit)
target_link_libraries(settings-core PUBLIC Viginity::PackageKitClient)
