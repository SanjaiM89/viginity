find_package(ViginityClients REQUIRED COMPONENTS upower)
target_link_libraries(settings-core PUBLIC Viginity::UPowerClient)
