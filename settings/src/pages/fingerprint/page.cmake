find_package(ViginityClients REQUIRED COMPONENTS fprint)
target_link_libraries(settings-core PUBLIC Viginity::FprintClient)
