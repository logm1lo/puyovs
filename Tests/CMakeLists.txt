add_executable(test_netmessage test_netmessage.cpp)
target_link_libraries(test_netmessage Puyolib::Puyolib)
target_compile_features(test_netmessage PRIVATE cxx_std_17)
add_test(NAME netmessage COMMAND test_netmessage)

add_executable(test_packet test_packet.cpp)
target_link_libraries(test_packet PVS_ENet)
target_compile_features(test_packet PRIVATE cxx_std_17)
add_test(NAME packet COMMAND test_packet)
