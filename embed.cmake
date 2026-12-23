# IRX files
set(IRX_FILES
    ppctty
    iomanX
    fileXio
    sio2man
    mcman
    mcserv
    freepad
    ps2dev9
    bdm
    bdmfs_fatfs
    ata_bd
    usbd_mini
    usbmass_bd_mini
    mx4sio_bd_mini
    iLinkman
    IEEE1394_bd_mini
    ps2hdd-osd
    ps2fs
    dvrdrv
    dvrmisc
    rmmanx
)

# Local IRX files
set(LOCAL_IRX_FILES
    mmceman
    smap
    dhcp
    ministack
    udpfs_ioman
    smb_ioman
    nfs_ioman
    dvrfile
)

# mmceman
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/mmceman.irx
    COMMAND make -C ${CMAKE_CURRENT_SOURCE_DIR}/iop/mmceman/mmceman
    COMMAND ${CMAKE_COMMAND} -E rename
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/mmceman/mmceman/irx/mmceman.irx
        ${CMAKE_CURRENT_BINARY_DIR}/mmceman.irx
    WORKING_DIRECTORY
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/mmceman/mmceman
    COMMENT "Building mmceman"
)

# smap, dhcp, ministack, udpfs_ioman, smb_ioman, nfs_ioman
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/smap.irx
    COMMAND make -C ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/smap
    COMMAND ${CMAKE_COMMAND} -E rename
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/smap/irx/smap.irx
        ${CMAKE_CURRENT_BINARY_DIR}/smap.irx
    WORKING_DIRECTORY
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/smap
    COMMENT "Building smap"
)
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/dhcp.irx
    COMMAND make -C ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/dhcp
    COMMAND ${CMAKE_COMMAND} -E rename
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/dhcp/irx/dhcp.irx
        ${CMAKE_CURRENT_BINARY_DIR}/dhcp.irx
    WORKING_DIRECTORY
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/dhcp
    COMMENT "Building dhcp"
)
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/ministack.irx
    COMMAND make -C ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/ministack
    COMMAND ${CMAKE_COMMAND} -E rename
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/ministack/irx/ministack.irx
        ${CMAKE_CURRENT_BINARY_DIR}/ministack.irx
    WORKING_DIRECTORY
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/ministack
    COMMENT "Building ministack"
)
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/udpfs_ioman.irx
    COMMAND make -C ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/udpfs UDPFS_IOMAN=1
    COMMAND ${CMAKE_COMMAND} -E rename
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/udpfs/irx/udpfs_ioman.irx
        ${CMAKE_CURRENT_BINARY_DIR}/udpfs_ioman.irx
    WORKING_DIRECTORY
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/udpfs
    COMMENT "Building udpfs"
)
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/nfs_ioman.irx
    COMMAND make -C ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/nfs NFS_IOMAN=1
    COMMAND ${CMAKE_COMMAND} -E rename
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/nfs/irx/nfs_ioman.irx
        ${CMAKE_CURRENT_BINARY_DIR}/nfs_ioman.irx
    WORKING_DIRECTORY
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/nfs
    COMMENT "Building nfs"
)
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/smb_ioman.irx
    COMMAND make -C ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/smb SMB_IOMAN=1
    COMMAND ${CMAKE_COMMAND} -E rename
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/smb/irx/smb_ioman.irx
        ${CMAKE_CURRENT_BINARY_DIR}/smb_ioman.irx
    WORKING_DIRECTORY
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/net/smb
    COMMENT "Building smb"
)
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/dvrfile.irx
    COMMAND make -C ${CMAKE_CURRENT_SOURCE_DIR}/iop/dvrfile DVRFILE_FS=1
    COMMAND ${CMAKE_COMMAND} -E rename
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/dvrfile/irx/dvrfile.irx
        ${CMAKE_CURRENT_BINARY_DIR}/dvrfile.irx
    WORKING_DIRECTORY
        ${CMAKE_CURRENT_SOURCE_DIR}/iop/dvrfile
    COMMENT "Building dvrfile"
)


foreach(IRX_FILE ${IRX_FILES})
    string(REPLACE "-" "_" irx_name_clean ${IRX_FILE})
    add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${irx_name_clean}_irx.c"
        COMMAND ${PS2SDK}/bin/bin2c ${PS2SDK}/iop/irx/${IRX_FILE}.irx
                "${CMAKE_CURRENT_BINARY_DIR}/${irx_name_clean}_irx.c"
                "${irx_name_clean}_irx"
        DEPENDS ${PS2SDK}/iop/irx/${IRX_FILE}.irx
        COMMENT "Converting ${IRX_FILE} with bin2c"
    )

    list(APPEND SOURCES "${CMAKE_CURRENT_BINARY_DIR}/${irx_name_clean}_irx.c")
endforeach()
foreach(IRX_FILE ${LOCAL_IRX_FILES})
    add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${IRX_FILE}_irx.c"
        COMMAND ${PS2SDK}/bin/bin2c ${CMAKE_CURRENT_BINARY_DIR}/${IRX_FILE}.irx
                "${CMAKE_CURRENT_BINARY_DIR}/${IRX_FILE}_irx.c"
                "${IRX_FILE}_irx"
        DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/${IRX_FILE}.irx
        COMMENT "Converting ${IRX_FILE} with bin2c"
    )

    list(APPEND SOURCES "${CMAKE_CURRENT_BINARY_DIR}/${IRX_FILE}_irx.c")
endforeach()

# Embedded UI font
set(FONT_TTF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/res/font/font.ttf")
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/font_ttf.c"
    COMMAND ${PS2SDK}/bin/bin2c ${FONT_TTF_PATH}
            "${CMAKE_CURRENT_BINARY_DIR}/font_ttf.c"
            font_ttf
    DEPENDS ${FONT_TTF_PATH}
    COMMENT "Embedding default font (font.ttf)"
)
list(APPEND SOURCES "${CMAKE_CURRENT_BINARY_DIR}/font_ttf.c")

# Embedded UI icons
set(ICON_NAMES circle cross square triangle L1 R1 select start splash)
foreach(ICON_NAME ${ICON_NAMES})
  add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/icon_${ICON_NAME}.c"
    COMMAND ${PS2SDK}/bin/bin2c "${CMAKE_CURRENT_SOURCE_DIR}/res/icons/${ICON_NAME}.png"
            "${CMAKE_CURRENT_BINARY_DIR}/icon_${ICON_NAME}.c"
            icon_${ICON_NAME}
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/icons/${ICON_NAME}.png"
    COMMENT "Embedding icon ${ICON_NAME}.png"
  )
  list(APPEND SOURCES "${CMAKE_CURRENT_BINARY_DIR}/icon_${ICON_NAME}.c")
  set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/icon_${ICON_NAME}.c" PROPERTIES GENERATED 1)
endforeach()
