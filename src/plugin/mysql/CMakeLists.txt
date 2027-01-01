if(NOT UNIX OR Boost_VERSION_STRING VERSION_LESS "1.82")
    message(FATAL_ERROR "MySQL plugin requires macOS/Linux and Boost.MySQL (Boost 1.82+)")
endif()

find_package(OpenSSL REQUIRED)
add_library(daoyu_mysql SHARED mysql.cpp)
target_compile_features(daoyu_mysql PRIVATE cxx_std_17)
target_include_directories(daoyu_mysql PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(daoyu_mysql PRIVATE Boost::headers OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
set_target_properties(daoyu_mysql PROPERTIES PREFIX "" OUTPUT_NAME "mysql"
                      LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/库")
configure_file("${PROJECT_SOURCE_DIR}/demo/mysql_pool.法" "${PROJECT_BINARY_DIR}/mysql_pool.法" COPYONLY)
