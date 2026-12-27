spec2def(mtxdm.dll mtxdm.spec)

add_library(mtxdm MODULE
    main.c
    mtxdm.rc
    ${CMAKE_CURRENT_BINARY_DIR}/mtxdm.def)

set_module_type(mtxdm win32dll)
target_link_libraries(mtxdm uuid)
add_importlibs(mtxdm ole32 msvcrt kernel32 ntdll)
add_cd_file(TARGET mtxdm DESTINATION reactos/system32 FOR all)