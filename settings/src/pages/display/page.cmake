find_package(ViginityClients REQUIRED COMPONENTS display)
target_link_libraries(settings-core PUBLIC Viginity::DisplayClient)
