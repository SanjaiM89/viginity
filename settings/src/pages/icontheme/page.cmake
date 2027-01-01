find_package(ViginityClients REQUIRED COMPONENTS appearance)
target_link_libraries(settings-core PUBLIC Viginity::AppearanceClient)
