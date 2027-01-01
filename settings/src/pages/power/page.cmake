find_package(ViginityClients REQUIRED COMPONENTS upower powerprofiles)
target_link_libraries(settings-core PUBLIC Viginity::UPowerClient Viginity::PowerProfilesClient)
