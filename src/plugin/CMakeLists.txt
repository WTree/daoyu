option(DAOYU_BUILD_MYSQL "Build the optional MySQL plugin" OFF)
if(DAOYU_BUILD_MYSQL)
    add_subdirectory(mysql)
endif()
