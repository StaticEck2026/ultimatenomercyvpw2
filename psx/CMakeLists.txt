# Ultimate No Mercy PS1 -- built with PSn00bSDK (see psx/README.md)
cmake_minimum_required(VERSION 3.21)

# A Linux-target MIPS GCC (mipsel-linux-gnu, e.g. Debian / Ubuntu's gcc-mipsel-linux-gnu) adds a program header elf2x
# can't take: elf2x is then run through tools/elf2x_wrap.py. (Not needed with the SDK's usual mipsel-none-elf GCC.)
if(PSN00BSDK_TARGET MATCHES "linux-gnu" AND NOT ELF2X)
	find_program(REAL_ELF2X elf2x HINTS "$ENV{PSN00BSDK_LIBS}/../../bin" "${PSN00BSDK_TOOLS}")
	find_package(Python3 REQUIRED COMPONENTS Interpreter)
	configure_file(tools/elf2x_wrap.py.in "${CMAKE_BINARY_DIR}/elf2x_wrap.py" @ONLY
		FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
	set(ELF2X "${CMAKE_BINARY_DIR}/elf2x_wrap.py" CACHE FILEPATH "elf2x" FORCE)
endif()

project(unm_psx LANGUAGES C ASM VERSION 0.1.0 DESCRIPTION "Ultimate No Mercy PS1")

# The wrestler pack made from the player's own ROM by tools/psxconv.py. Without one, the disc has an empty pack and the
# game plays with its built-in wrestlers.
set(UNM_ROSTER "" CACHE FILEPATH "ROSTER.BIN made by psx/tools/psxconv.py (optional)")
if(UNM_ROSTER AND EXISTS "${UNM_ROSTER}")
	configure_file("${UNM_ROSTER}" "${CMAKE_CURRENT_BINARY_DIR}/ROSTER.BIN" COPYONLY)
else()
	# just the magic: the disc pads the sector with zeros, so it reads as a pack of 0 wrestlers
	file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ROSTER.BIN" "UNMR")
endif()

psn00bsdk_add_executable(unm GPREL
	src/main.c src/model.c src/mathx.c src/builtin.c src/anim.c src/fighter.c src/stage.c src/collide.c src/roster.c src/sound.c)
target_compile_options(unm PRIVATE -O2 -Wall -Wno-unused-function)

psn00bsdk_add_cd_image(iso unm_psx iso.xml DEPENDS unm system.cnf "${CMAKE_CURRENT_BINARY_DIR}/ROSTER.BIN")
