find_package(ViginityClients REQUIRED COMPONENTS audio)
target_link_libraries(settings-core PUBLIC Viginity::AudioClient)
