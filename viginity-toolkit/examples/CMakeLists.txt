add_executable(viginity-toolkit-demo
    demo/main.cpp
)

target_link_libraries(viginity-toolkit-demo PRIVATE viginity-toolkit)

add_executable(viginity-toolkit-gallery
    gallery/main.cpp
)

target_link_libraries(viginity-toolkit-gallery PRIVATE viginity-toolkit)
