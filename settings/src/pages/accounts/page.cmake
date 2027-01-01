find_package(ViginityClients REQUIRED COMPONENTS accounts)
find_library(SETTINGS_CRYPT_LIBRARY crypt REQUIRED)
target_link_libraries(settings-core PUBLIC Viginity::AccountsClient ${SETTINGS_CRYPT_LIBRARY})
