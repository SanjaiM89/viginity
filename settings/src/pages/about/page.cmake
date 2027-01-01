find_package(ViginityClients REQUIRED COMPONENTS bluez)
target_link_libraries(settings-core PUBLIC Viginity::BluezClient)
