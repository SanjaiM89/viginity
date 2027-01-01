find_package(ViginityClients REQUIRED COMPONENTS accounts)

add_library(viginity-shell-app-menus STATIC
    src/shell/menubar/app_menus_model.cpp
    src/shell/menubar/app_menus_model.h
    src/shell/menubar/app_menus_view.cpp
    src/shell/menubar/app_menus_view.h
)
target_link_libraries(viginity-shell-app-menus PUBLIC viginity-shell viginity-shell-menubar
    viginity-shell-menubar-view Viginity::AccountsClient)
target_link_libraries(viginity-compositor PRIVATE viginity-shell-app-menus)
