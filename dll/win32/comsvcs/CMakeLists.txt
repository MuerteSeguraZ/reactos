spec2def(comsvcs.dll comsvcs.spec)

list(APPEND SOURCE
    svcactivity.cpp
    context.cpp
    dispenser.c
    main.c
    spm.c
    serviceconfig.cpp
    typelib.c
    comsvcs_private.h)

add_library(comsvcs MODULE
    ${SOURCE}
    comsvcs.rc
    ${CMAKE_CURRENT_BINARY_DIR}/comsvcs.def)

set_module_type(comsvcs win32dll)
add_idl_reg_scripts(comsvcs regtypelib ${REACTOS_SOURCE_DIR}/sdk/include/psdk/comsvcs.idl)
target_link_libraries(comsvcs uuid)
add_importlibs(comsvcs combase oleaut32 ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET comsvcs DESTINATION reactos/system32 FOR all)