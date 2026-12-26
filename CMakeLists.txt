cmake_minimum_required(VERSION 3.20)

# A parent's normal variables (XXBYTE_FAMILIES, XXBYTE_XXFCLIB_SOURCE_DIR)
# must win over the cache defaults on the first configure as well.
if(POLICY CMP0126)
    cmake_policy(SET CMP0126 NEW)
endif()

project(xxbyte
    VERSION 0.1.0
    DESCRIPTION "Pure C disassembler for virtual-machine bytecode"
    LANGUAGES C
)

include(GNUInstallDirs)

set(_xxbyte_top_level OFF)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(_xxbyte_top_level ON)
endif()

# Tests and command-line tools are development support trees. Release
# exports may contain only the library headers and sources.
set(_xxbyte_has_tests OFF)
if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    set(_xxbyte_has_tests ON)
    if(_xxbyte_top_level)
        include(CTest)
    endif()
endif()

set(_xxbyte_has_tools OFF)
if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tools")
    set(_xxbyte_has_tools ON)
endif()

option(BUILD_SHARED_LIBS "Build xxbyte as a shared library" OFF)
option(XXBYTE_INSTALL "Generate the xxbyte install rules" ${_xxbyte_top_level})
if(_xxbyte_has_tools)
    option(XXBYTE_BUILD_CLI "Build the xxbyte command-line disassembler" ${_xxbyte_top_level})
else()
    set(XXBYTE_BUILD_CLI OFF)
endif()
if(_xxbyte_has_tests)
    option(XXBYTE_BUILD_TESTS "Build xxbyte tests" ${_xxbyte_top_level})
else()
    set(XXBYTE_BUILD_TESTS OFF)
endif()

# Bytecode families. Each XXBYTE_USE_<FAMILY> option compiles one decoder.
# XXBYTE_FAMILIES, when not empty, overrides all of them with a list, e.g.
#   -DXXBYTE_FAMILIES="dotnet;dex"
# builds only the .NET and Dalvik decoders.
set(_xxbyte_all_families
    DOTNET DEX JAVA PYTHON VB WASM EBPF LUA LUAJIT NSIS IFPS EVM EBC YARV AVM2
    AVM1 AUTOIT INSTALLSHIELD HERMES BEAM OCAML GDSCRIPT SQUIRREL PHP QUICKJS V8 VBA XLM AMX ANGELSCRIPT BTCSCRIPT CBPF CFF DART ELC FAS GAMEMAKER GLULX HARBOUR HASHLINK JAVACARD JSC LINGO LLVMBC LUAU MOVE NEKO PICKLE SBPF SPIDERMONKEY SPIRV TCL TRUETYPE ZMACHINE AML FCODE IFR)
option(XXBYTE_USE_DOTNET "Build the .NET CIL (MSIL) decoder" ON)
option(XXBYTE_USE_DEX "Build the Dalvik (DEX) decoder" ON)
option(XXBYTE_USE_JAVA "Build the JVM (Java class) decoder" ON)
option(XXBYTE_USE_PYTHON "Build the CPython bytecode decoder" ON)
option(XXBYTE_USE_VB "Build the Visual Basic 5/6 P-code decoder" ON)
option(XXBYTE_USE_WASM "Build the WebAssembly decoder" ON)
option(XXBYTE_USE_EBPF "Build the eBPF decoder" ON)
option(XXBYTE_USE_LUA "Build the Lua 5.x bytecode decoder" ON)
option(XXBYTE_USE_LUAJIT "Build the LuaJIT bytecode decoder" ON)
option(XXBYTE_USE_NSIS "Build the NSIS script decoder" ON)
option(XXBYTE_USE_IFPS "Build the PascalScript (Inno Setup) decoder" ON)
option(XXBYTE_USE_EVM "Build the Ethereum EVM decoder" ON)
option(XXBYTE_USE_EBC "Build the EFI Byte Code decoder" ON)
option(XXBYTE_USE_YARV "Build the Ruby YARV decoder" ON)
option(XXBYTE_USE_AVM2 "Build the ActionScript 3 (AVM2) decoder" ON)
option(XXBYTE_USE_AVM1 "Build the ActionScript 1/2 (AVM1) decoder" ON)
option(XXBYTE_USE_AUTOIT "Build the AutoIt v3 compiled script (A3X) decoder" ON)
option(XXBYTE_USE_INSTALLSHIELD "Build the InstallShield compiled script (.inx) decoder" ON)
option(XXBYTE_USE_HERMES "Build the Hermes (React Native) bytecode decoder" ON)
option(XXBYTE_USE_BEAM "Build the Erlang/OTP BEAM decoder" ON)
option(XXBYTE_USE_OCAML "Build the OCaml bytecode decoder" ON)
option(XXBYTE_USE_GDSCRIPT "Build the Godot GDScript bytecode decoder" ON)
option(XXBYTE_USE_SQUIRREL "Build the Squirrel bytecode decoder" ON)
option(XXBYTE_USE_PHP "Build the PHP Zend opcodes (OPcache) decoder" ON)
option(XXBYTE_USE_QUICKJS "Build the QuickJS bytecode decoder" ON)
option(XXBYTE_USE_V8 "Build the V8 Ignition bytecode decoder" ON)
option(XXBYTE_USE_VBA "Build the VBA (Office macro) p-code decoder" ON)
option(XXBYTE_USE_XLM "Build the Excel 4.0 macro (XLM) formula decoder" ON)
option(XXBYTE_USE_IFR "UEFI HII IFR (forms package opcode) decoder" ON)
option(XXBYTE_USE_FCODE "Open Firmware FCode (IEEE 1275) decoder" ON)
option(XXBYTE_USE_AML "ACPI Machine Language (AML) decoder" ON)
option(XXBYTE_USE_ZMACHINE "Z-machine story file code decoder" ON)
option(XXBYTE_USE_TRUETYPE "TrueType hinting instruction decoder" ON)
option(XXBYTE_USE_TCL "Tcl 8.6/9.0 bytecode decoder" ON)
option(XXBYTE_USE_SPIRV "SPIR-V module decoder" ON)
option(XXBYTE_USE_SPIDERMONKEY "SpiderMonkey bytecode decoder" ON)
option(XXBYTE_USE_SBPF "Solana sBPF (SBPFv0-v4 instructions, programs and ELF executables) decoder" ON)
option(XXBYTE_USE_PICKLE "Python pickle (protocols 0-5) decoder" ON)
option(XXBYTE_USE_NEKO "Neko VM bytecode (.n modules)" ON)
option(XXBYTE_USE_MOVE "Move bytecode (Diem/Aptos/Sui CompiledModule and CompiledScript, binary versions 1-5) decoder" ON)
option(XXBYTE_USE_LUAU "Luau (Roblox) bytecode" ON)
option(XXBYTE_USE_LLVMBC "LLVM bitcode (bitstream) decoder" ON)
option(XXBYTE_USE_LINGO "Director Lingo bytecode decoder" ON)
option(XXBYTE_USE_JSC "JavaScriptCore bytecode decoder" ON)
option(XXBYTE_USE_JAVACARD "Java Card bytecode (CAP files)" ON)
option(XXBYTE_USE_HASHLINK "HashLink bytecode (Haxe .hl modules)" ON)
option(XXBYTE_USE_HARBOUR "Harbour p-code decoder" ON)
option(XXBYTE_USE_GLULX "Glulx game file code decoder" ON)
option(XXBYTE_USE_GAMEMAKER "GameMaker VM bytecode (data.win CODE, bytecode 13-17) decoder" ON)
option(XXBYTE_USE_FAS "AutoLISP FAS bytecode (FAS files, VLX bundles)" ON)
option(XXBYTE_USE_ELC "Emacs Lisp byte-code (.elc) decoder" ON)
option(XXBYTE_USE_DART "Dart bytecode (dart2bytecode) decoder" ON)
option(XXBYTE_USE_CFF "CFF Type 2 and CFF2 charstring decoder" ON)
option(XXBYTE_USE_CBPF "classic BPF (BSD bpf, Linux socket filter and seccomp) decoder" ON)
option(XXBYTE_USE_BTCSCRIPT "Bitcoin Script decoder" ON)
option(XXBYTE_USE_ANGELSCRIPT "AngelScript bytecode decoder" ON)
option(XXBYTE_USE_AMX "Pawn AMX bytecode decoder" ON)
set(XXBYTE_FAMILIES "" CACHE STRING
    "Families to build (e.g. dotnet;dex;wasm, or all); empty uses the XXBYTE_USE_<FAMILY> options")

if(XXBYTE_FAMILIES)
    foreach(_family IN LISTS _xxbyte_all_families)
        set(_xxbyte_enable_${_family} OFF)
    endforeach()
    foreach(_item IN LISTS XXBYTE_FAMILIES)
        string(STRIP "${_item}" _item)
        string(TOUPPER "${_item}" _item)
        if(_item STREQUAL "ALL")
            foreach(_family IN LISTS _xxbyte_all_families)
                set(_xxbyte_enable_${_family} ON)
            endforeach()
        elseif(_item STREQUAL "CIL" OR _item STREQUAL "MSIL" OR _item STREQUAL "NET")
            set(_xxbyte_enable_DOTNET ON)
        elseif(_item STREQUAL "DALVIK")
            set(_xxbyte_enable_DEX ON)
        elseif(_item STREQUAL "JVM")
            set(_xxbyte_enable_JAVA ON)
        elseif(_item STREQUAL "PYC")
            set(_xxbyte_enable_PYTHON ON)
        elseif(_item STREQUAL "PCODE" OR _item STREQUAL "P-CODE")
            set(_xxbyte_enable_VB ON)
        elseif(_item STREQUAL "WEBASSEMBLY")
            set(_xxbyte_enable_WASM ON)
        elseif(_item STREQUAL "BPF")
            set(_xxbyte_enable_EBPF ON)
        elseif(_item STREQUAL "INNOSETUP" OR _item STREQUAL "PASCALSCRIPT")
            set(_xxbyte_enable_IFPS ON)
        elseif(_item STREQUAL "ETHEREUM")
            set(_xxbyte_enable_EVM ON)
        elseif(_item STREQUAL "EFI")
            set(_xxbyte_enable_EBC ON)
        elseif(_item STREQUAL "RUBY")
            set(_xxbyte_enable_YARV ON)
        elseif(_item STREQUAL "ABC" OR _item STREQUAL "ACTIONSCRIPT")
            set(_xxbyte_enable_AVM2 ON)
        elseif(_item STREQUAL "SWF" OR _item STREQUAL "AS2")
            set(_xxbyte_enable_AVM1 ON)
        elseif(_item STREQUAL "A3X" OR _item STREQUAL "AU3")
            set(_xxbyte_enable_AUTOIT ON)
        elseif(_item STREQUAL "INX" OR _item STREQUAL "ISSCRIPT")
            set(_xxbyte_enable_INSTALLSHIELD ON)
        elseif(_item STREQUAL "HBC")
            set(_xxbyte_enable_HERMES ON)
        elseif(_item STREQUAL "ERLANG")
            set(_xxbyte_enable_BEAM ON)
        elseif(_item STREQUAL "OCAMLRUN")
            set(_xxbyte_enable_OCAML ON)
        elseif(_item STREQUAL "GODOT")
            set(_xxbyte_enable_GDSCRIPT ON)
        elseif(_item STREQUAL "CNUT")
            set(_xxbyte_enable_SQUIRREL ON)
        elseif(_item STREQUAL "OPCACHE" OR _item STREQUAL "ZEND")
            set(_xxbyte_enable_PHP ON)
        elseif(_item STREQUAL "QJS")
            set(_xxbyte_enable_QUICKJS ON)
        elseif(_item STREQUAL "IGNITION")
            set(_xxbyte_enable_V8 ON)
        elseif(_item IN_LIST _xxbyte_all_families)
            set(_xxbyte_enable_${_item} ON)
        else()
            message(FATAL_ERROR "XXBYTE_FAMILIES: unknown family '${_item}'")
        endif()
    endforeach()
else()
    foreach(_family IN LISTS _xxbyte_all_families)
        if(XXBYTE_USE_${_family})
            set(_xxbyte_enable_${_family} ON)
        else()
            set(_xxbyte_enable_${_family} OFF)
        endif()
    endforeach()
endif()

set(_xxbyte_enabled_families "")
foreach(_family IN LISTS _xxbyte_all_families)
    if(_xxbyte_enable_${_family})
        list(APPEND _xxbyte_enabled_families ${_family})
        set(XXBYTE_CONFIG_USE_${_family} 1)
    else()
        set(XXBYTE_CONFIG_USE_${_family} 0)
    endif()
endforeach()
if(NOT _xxbyte_enabled_families)
    message(FATAL_ERROR "xxbyte needs at least one enabled bytecode family")
endif()
string(REPLACE ";" ", " _xxbyte_family_text "${_xxbyte_enabled_families}")
message(STATUS "xxbyte families: ${_xxbyte_family_text}")

set(XXBYTE_XXFCLIB_SOURCE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../xxfclib"
    CACHE PATH "Path to the xxfclib source tree")

set(_xxbyte_added_xxfclib OFF)
if(NOT TARGET xxfclib::xxfclib)
    set(_xxbyte_added_xxfclib ON)
    if(NOT EXISTS "${XXBYTE_XXFCLIB_SOURCE_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "xxfclib was not found at ${XXBYTE_XXFCLIB_SOURCE_DIR}")
    endif()
    set(XXFC_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(XXFC_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
    set(_xxbyte_build_testing "${BUILD_TESTING}")
    set(BUILD_TESTING OFF)
    add_subdirectory(
        "${XXBYTE_XXFCLIB_SOURCE_DIR}"
        "${CMAKE_CURRENT_BINARY_DIR}/_deps/xxfclib"
        EXCLUDE_FROM_ALL)
    set(BUILD_TESTING "${_xxbyte_build_testing}")
    unset(_xxbyte_build_testing)
endif()

# The installed config header records the selected families; the build tree
# passes the same values as compile definitions.
set(_xxbyte_generated_include_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/include")
configure_file(
    cmake/xxbyte_config.h.in
    "${_xxbyte_generated_include_dir}/xxbyte/xxbyte_config.h"
    @ONLY)

set(XXBYTE_PUBLIC_HEADERS
    include/xxbyte/xxbyte.h
    include/xxbyte/xxbyte_common.h
    include/xxbyte/xxbyte_config.h
    include/xxbyte/xxbyte_xxfc.h
)
set(XXBYTE_SOURCES
    src/xxbyte_internal.h
    src/xxbyte.c
    src/xxbyte_float.c
    src/xxbyte_xxfc.c
    src/xxbyte_inflate.c
)
foreach(_family IN LISTS _xxbyte_all_families)
    string(TOLOWER "${_family}" _xxbyte_family_${_family})
endforeach()
foreach(_family IN LISTS _xxbyte_enabled_families)
    set(_name ${_xxbyte_family_${_family}})
    list(APPEND XXBYTE_PUBLIC_HEADERS include/xxbyte/xxbyte_${_name}.h)
    file(GLOB _xxbyte_family_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/xxbyte_${_name}.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/xxbyte_${_name}_*.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/xxbyte_${_name}_*.h")
    list(APPEND XXBYTE_SOURCES ${_xxbyte_family_sources})
endforeach()

add_library(xxbyte ${XXBYTE_PUBLIC_HEADERS} ${XXBYTE_SOURCES})
add_library(xxbyte::xxbyte ALIAS xxbyte)

target_compile_features(xxbyte PRIVATE c_std_11)
set_target_properties(xxbyte PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO
    C_VISIBILITY_PRESET hidden
    POSITION_INDEPENDENT_CODE ON
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
)
target_compile_definitions(xxbyte PRIVATE XXBYTE_BUILDING_LIBRARY)
foreach(_family IN LISTS _xxbyte_all_families)
    target_compile_definitions(xxbyte PUBLIC
        XXBYTE_USE_${_family}=${XXBYTE_CONFIG_USE_${_family}})
endforeach()
target_include_directories(xxbyte
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)
# xxbyte_xxfc.h exposes xxfclib buffers and devices.
target_link_libraries(xxbyte PUBLIC $<BUILD_INTERFACE:xxfclib::xxfclib> $<INSTALL_INTERFACE:xxfclib::xxfclib>)
set_target_properties(xxbyte PROPERTIES XXBYTE_VB_RECIPE_API 1 XXBYTE_VB_ENABLED ${XXBYTE_CONFIG_USE_VB})
set_target_properties(xxbyte PROPERTIES XXBYTE_VBA_API 1 XXBYTE_VBA_ENABLED ${XXBYTE_CONFIG_USE_VBA})
set_target_properties(xxbyte PROPERTIES XXBYTE_XLM_API 1 XXBYTE_XLM_ENABLED ${XXBYTE_CONFIG_USE_XLM})
set_target_properties(xxbyte PROPERTIES XXBYTE_IFR_API 1 XXBYTE_IFR_ENABLED ${XXBYTE_CONFIG_USE_IFR})
set_target_properties(xxbyte PROPERTIES XXBYTE_FCODE_API 1 XXBYTE_FCODE_ENABLED ${XXBYTE_CONFIG_USE_FCODE})
set_target_properties(xxbyte PROPERTIES XXBYTE_AML_API 1 XXBYTE_AML_ENABLED ${XXBYTE_CONFIG_USE_AML})
set_target_properties(xxbyte PROPERTIES XXBYTE_ZMACHINE_API 1 XXBYTE_ZMACHINE_ENABLED ${XXBYTE_CONFIG_USE_ZMACHINE})
set_target_properties(xxbyte PROPERTIES XXBYTE_TRUETYPE_API 1 XXBYTE_TRUETYPE_ENABLED ${XXBYTE_CONFIG_USE_TRUETYPE})
set_target_properties(xxbyte PROPERTIES XXBYTE_TCL_API 1 XXBYTE_TCL_ENABLED ${XXBYTE_CONFIG_USE_TCL})
set_target_properties(xxbyte PROPERTIES XXBYTE_SPIRV_API 1 XXBYTE_SPIRV_ENABLED ${XXBYTE_CONFIG_USE_SPIRV})
set_target_properties(xxbyte PROPERTIES XXBYTE_SPIDERMONKEY_API 1 XXBYTE_SPIDERMONKEY_ENABLED ${XXBYTE_CONFIG_USE_SPIDERMONKEY})
set_target_properties(xxbyte PROPERTIES XXBYTE_SBPF_API 1 XXBYTE_SBPF_ENABLED ${XXBYTE_CONFIG_USE_SBPF})
set_target_properties(xxbyte PROPERTIES XXBYTE_PICKLE_API 1 XXBYTE_PICKLE_ENABLED ${XXBYTE_CONFIG_USE_PICKLE})
set_target_properties(xxbyte PROPERTIES XXBYTE_NEKO_API 1 XXBYTE_NEKO_ENABLED ${XXBYTE_CONFIG_USE_NEKO})
set_target_properties(xxbyte PROPERTIES XXBYTE_MOVE_API 1 XXBYTE_MOVE_ENABLED ${XXBYTE_CONFIG_USE_MOVE})
set_target_properties(xxbyte PROPERTIES XXBYTE_LUAU_API 1 XXBYTE_LUAU_ENABLED ${XXBYTE_CONFIG_USE_LUAU})
set_target_properties(xxbyte PROPERTIES XXBYTE_LLVMBC_API 1 XXBYTE_LLVMBC_ENABLED ${XXBYTE_CONFIG_USE_LLVMBC})
set_target_properties(xxbyte PROPERTIES XXBYTE_LINGO_API 1 XXBYTE_LINGO_ENABLED ${XXBYTE_CONFIG_USE_LINGO})
set_target_properties(xxbyte PROPERTIES XXBYTE_JSC_API 1 XXBYTE_JSC_ENABLED ${XXBYTE_CONFIG_USE_JSC})
set_target_properties(xxbyte PROPERTIES XXBYTE_JAVACARD_API 1 XXBYTE_JAVACARD_ENABLED ${XXBYTE_CONFIG_USE_JAVACARD})
set_target_properties(xxbyte PROPERTIES XXBYTE_HASHLINK_API 1 XXBYTE_HASHLINK_ENABLED ${XXBYTE_CONFIG_USE_HASHLINK})
set_target_properties(xxbyte PROPERTIES XXBYTE_HARBOUR_API 1 XXBYTE_HARBOUR_ENABLED ${XXBYTE_CONFIG_USE_HARBOUR})
set_target_properties(xxbyte PROPERTIES XXBYTE_GLULX_API 1 XXBYTE_GLULX_ENABLED ${XXBYTE_CONFIG_USE_GLULX})
set_target_properties(xxbyte PROPERTIES XXBYTE_GAMEMAKER_API 1 XXBYTE_GAMEMAKER_ENABLED ${XXBYTE_CONFIG_USE_GAMEMAKER})
set_target_properties(xxbyte PROPERTIES XXBYTE_FAS_API 1 XXBYTE_FAS_ENABLED ${XXBYTE_CONFIG_USE_FAS})
set_target_properties(xxbyte PROPERTIES XXBYTE_ELC_API 1 XXBYTE_ELC_ENABLED ${XXBYTE_CONFIG_USE_ELC})
set_target_properties(xxbyte PROPERTIES XXBYTE_DART_API 1 XXBYTE_DART_ENABLED ${XXBYTE_CONFIG_USE_DART})
set_target_properties(xxbyte PROPERTIES XXBYTE_CFF_API 1 XXBYTE_CFF_ENABLED ${XXBYTE_CONFIG_USE_CFF})
set_target_properties(xxbyte PROPERTIES XXBYTE_CBPF_API 1 XXBYTE_CBPF_ENABLED ${XXBYTE_CONFIG_USE_CBPF})
set_target_properties(xxbyte PROPERTIES XXBYTE_BTCSCRIPT_API 1 XXBYTE_BTCSCRIPT_ENABLED ${XXBYTE_CONFIG_USE_BTCSCRIPT})
set_target_properties(xxbyte PROPERTIES XXBYTE_ANGELSCRIPT_API 1 XXBYTE_ANGELSCRIPT_ENABLED ${XXBYTE_CONFIG_USE_ANGELSCRIPT})
set_target_properties(xxbyte PROPERTIES XXBYTE_AMX_API 1 XXBYTE_AMX_ENABLED ${XXBYTE_CONFIG_USE_AMX})

if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(xxbyte PUBLIC XXBYTE_STATIC)
endif()

if(MSVC)
    target_compile_options(xxbyte PRIVATE /W4 /permissive-)
else()
    target_compile_options(xxbyte PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(XXBYTE_BUILD_CLI)
    add_executable(xxbyte_cli tools/xxbyte_cli.c)
    target_compile_features(xxbyte_cli PRIVATE c_std_11)
    target_link_libraries(xxbyte_cli PRIVATE xxbyte::xxbyte)
    if(XXBYTE_INSTALL)
        install(TARGETS xxbyte_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
endif()

# Windows has no RUNPATH: keep a shared xxfclib that xxbyte added itself next
# to the test and tool executables.
if(WIN32 AND _xxbyte_added_xxfclib)
    get_target_property(_xxbyte_xxfclib_target xxfclib::xxfclib ALIASED_TARGET)
    if(_xxbyte_xxfclib_target)
        get_target_property(_xxbyte_xxfclib_type ${_xxbyte_xxfclib_target} TYPE)
        if(_xxbyte_xxfclib_type STREQUAL "SHARED_LIBRARY")
            set_target_properties(${_xxbyte_xxfclib_target} PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
        endif()
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_has_tests
   AND (BUILD_TESTING OR NOT _xxbyte_top_level))
    if(NOT _xxbyte_top_level)
        enable_testing()
    endif()
    add_executable(xxbyte_test_api tests/test_api.c)
    target_compile_features(xxbyte_test_api PRIVATE c_std_11)
    target_link_libraries(xxbyte_test_api PRIVATE xxbyte::xxbyte)
    add_test(NAME xxbyte_api COMMAND xxbyte_test_api)
    # The inflater is internal (hidden in shared builds): test its sources.
    add_executable(xxbyte_test_inflate tests/test_inflate.c src/xxbyte_inflate.c)
    target_compile_features(xxbyte_test_inflate PRIVATE c_std_11)
    target_include_directories(xxbyte_test_inflate PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(xxbyte_test_inflate PRIVATE xxbyte::xxbyte)
    add_test(NAME xxbyte_inflate COMMAND xxbyte_test_inflate)
    foreach(_family IN LISTS _xxbyte_enabled_families)
        set(_name ${_xxbyte_family_${_family}})
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_${_name}.c")
            add_executable(xxbyte_test_${_name} tests/test_${_name}.c)
            target_compile_features(xxbyte_test_${_name} PRIVATE c_std_11)
            target_link_libraries(xxbyte_test_${_name} PRIVATE xxbyte::xxbyte)
            add_test(NAME xxbyte_${_name} COMMAND xxbyte_test_${_name})
        endif()
    endforeach()
    if(_xxbyte_enable_PYTHON)
        # The family source glob above includes python_stack, positions and
        # validate. These test targets exercise their public interfaces.
        add_executable(xxbyte_python_foundations_driver tests/python_foundations_driver.c)
        target_compile_features(xxbyte_python_foundations_driver PRIVATE c_std_11)
        target_link_libraries(xxbyte_python_foundations_driver PRIVATE xxbyte::xxbyte)
        add_executable(xxbyte_test_python_foundations tests/test_python_foundations.c)
        target_compile_features(xxbyte_test_python_foundations PRIVATE c_std_11)
        target_link_libraries(xxbyte_test_python_foundations PRIVATE xxbyte::xxbyte)
        add_test(NAME xxbyte_python_foundations_unit COMMAND xxbyte_test_python_foundations)
        set(XXBYTE_PYTHON_INTERPRETERS "" CACHE STRING
            "Compile-only Python oracle interpreters (semicolon-separated executables)")
        set(XXBYTE_PYTHON_FIXTURES "${CMAKE_CURRENT_SOURCE_DIR}/../xxdecompiler/tests/python/fixtures/compiled" CACHE PATH
            "Own compiled fixtures for Python foundations tests")
        set(_xxbyte_python_number 0)
        set(_xxbyte_python_interpreters "${XXBYTE_PYTHON_INTERPRETERS}")
        if(NOT _xxbyte_python_interpreters)
            set(_xxbyte_python_interpreters "${XXDECOMPILER_PYTHON_INTERPRETERS}")
        endif()
        foreach(_interpreter IN LISTS _xxbyte_python_interpreters)
            math(EXPR _xxbyte_python_number "${_xxbyte_python_number} + 1")
            add_test(NAME xxbyte_python_foundations_${_xxbyte_python_number}
                COMMAND "${_interpreter}" -I -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_python_foundations.py"
                    --driver $<TARGET_FILE:xxbyte_python_foundations_driver>
                    --fixtures "${XXBYTE_PYTHON_FIXTURES}"
                    --output "${CMAKE_CURRENT_BINARY_DIR}/python-foundations-${_xxbyte_python_number}.json")
            set_tests_properties(xxbyte_python_foundations_${_xxbyte_python_number} PROPERTIES
                TIMEOUT 1800 LABELS "python;compile-only;stdlib")
        endforeach()
    endif()
endif()

# Local-only Radare2 bytecode corpus. Published source trees omit
# private_tests, and embedding xxbyte must not pull it in.
if(_xxbyte_top_level AND BUILD_TESTING AND
   IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/private_tests")
    if(_xxbyte_enable_DEX AND _xxbyte_enable_JAVA AND _xxbyte_enable_WASM AND
       _xxbyte_enable_EBPF AND _xxbyte_enable_EVM AND _xxbyte_enable_EBC)
        add_subdirectory(private_tests)
    else()
        message(STATUS "Private radare2 bytecode test needs DEX, JAVA, WASM, EBPF, EVM and EBC")
    endif()
endif()

# Installation covers xxbyte only; install xxfclib (and its cdisasm) from
# its own tree. A static consumer links libxxfclib and libcdisasm as well.
if(XXBYTE_INSTALL)
    include(CMakePackageConfigHelpers)
    configure_package_config_file(cmake/xxbyteConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/xxbyteConfig.cmake"
        INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/xxbyte")
    write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/xxbyteConfigVersion.cmake"
        VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
    install(EXPORT xxbyteTargets NAMESPACE xxbyte:: DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/xxbyte")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/xxbyteConfig.cmake" "${CMAKE_CURRENT_BINARY_DIR}/xxbyteConfigVersion.cmake"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/xxbyte")
    install(TARGETS xxbyte EXPORT xxbyteTargets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    )
    # Only the enabled families' headers, and the configured xxbyte_config.h.
    set(_xxbyte_install_headers ${XXBYTE_PUBLIC_HEADERS})
    list(REMOVE_ITEM _xxbyte_install_headers include/xxbyte/xxbyte_config.h)
    install(FILES ${_xxbyte_install_headers}
        "${_xxbyte_generated_include_dir}/xxbyte/xxbyte_config.h"
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/xxbyte)
    install(FILES LICENSE README.md
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/xxbyte)
    install(FILES docs/BUILD.md docs/VB_RECIPES.md
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/xxbyte/docs)
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_PYTHON)
    add_executable(xxbyte_test_python_py27 tests/test_python_py27.c)
    target_compile_features(xxbyte_test_python_py27 PRIVATE c_std_11)
    target_link_libraries(xxbyte_test_python_py27 PRIVATE xxbyte::xxbyte)
    add_test(NAME xxbyte_python_py27 COMMAND xxbyte_test_python_py27)
    set(XXBYTE_PYTHON314 "$ENV{XXDECOMPILER_PYTHON314}" CACHE FILEPATH "CPython 3.14 compile-only oracle")
    if(XXBYTE_PYTHON314)
        add_test(NAME xxbyte_python_foundations_314
            COMMAND "${XXBYTE_PYTHON314}" -I -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_python_foundations.py"
            --driver $<TARGET_FILE:xxbyte_python_foundations_driver> --fixtures "${XXBYTE_PYTHON_FIXTURES}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/python-foundations-314.json")
        set_tests_properties(xxbyte_python_foundations_314 PROPERTIES TIMEOUT 1800 LABELS "python;compile-only;stdlib;3.14")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_VB AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/vb/generate_catalog.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_vb_catalog_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/vb/generate_catalog.py" --check)
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_VBA AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/vba/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_vba_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/vba/generate_tables.py" --check)
    endif()
    # pcodedmp (GPL) runs only as an external oracle: point this at a Python
    # that has it installed (python -m venv V && V/bin/pip install pcodedmp).
    set(XXBYTE_VBA_ORACLE_PYTHON "" CACHE FILEPATH "Python with pcodedmp, for the VBA p-code differential tests")
    set(XXBYTE_VBA_SAMPLES "" CACHE PATH "Directory of Office files with VBA projects, compared with pcodedmp's listing")
    if(XXBYTE_VBA_ORACLE_PYTHON)
        add_executable(xxbyte_vba_sweep tools/vba/vba_sweep.c)
        target_compile_features(xxbyte_vba_sweep PRIVATE c_std_11)
        target_link_libraries(xxbyte_vba_sweep PRIVATE xxbyte::xxbyte)
        add_test(NAME xxbyte_vba_pcodedmp_differential COMMAND "${XXBYTE_VBA_ORACLE_PYTHON}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/vba/vba_pcodedmp_diff.py"
            --sweep $<TARGET_FILE:xxbyte_vba_sweep> --python "${XXBYTE_VBA_ORACLE_PYTHON}")
        set_tests_properties(xxbyte_vba_pcodedmp_differential PROPERTIES TIMEOUT 1800 LABELS "vba;oracle")
        add_test(NAME xxbyte_vba_vectors_current COMMAND "${XXBYTE_VBA_ORACLE_PYTHON}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/vba/generate_vba_tests.py" --check)
        set_tests_properties(xxbyte_vba_vectors_current PROPERTIES LABELS "vba;oracle")
        if(XXBYTE_VBA_SAMPLES AND XXBYTE_BUILD_CLI)
            get_filename_component(_xxbyte_vba_oracle_dir "${XXBYTE_VBA_ORACLE_PYTHON}" DIRECTORY)
            file(GLOB _xxbyte_vba_samples "${XXBYTE_VBA_SAMPLES}/*")
            add_test(NAME xxbyte_vba_pcodedmp_files COMMAND "${XXBYTE_VBA_ORACLE_PYTHON}" -I
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/vba/vba_pcodedmp_files.py"
                --cli $<TARGET_FILE:xxbyte_cli> --pcodedmp "${_xxbyte_vba_oracle_dir}/pcodedmp" ${_xxbyte_vba_samples})
            set_tests_properties(xxbyte_vba_pcodedmp_files PROPERTIES TIMEOUT 900 LABELS "vba;oracle")
        endif()
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_AMX)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_amx_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/amx/generate_tables.py" --check)
        set_tests_properties(xxbyte_amx_tables_current PROPERTIES LABELS "amx")
    endif()
    add_executable(xxbyte_amx_sweep tools/amx/amx_sweep.c)
    target_compile_features(xxbyte_amx_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_amx_sweep PRIVATE xxbyte::xxbyte)
    # Differential checks against the Pawn compilers and pawndisasm (built
    # from github.com/compuphase/pawn; see tools/amx/README.md).
    set(XXBYTE_AMX_ORACLE_DIR "" CACHE PATH "Directory with pawncc41, pawndisasm41, pawncc32-*/pawncc33-* (optional)")
    if(XXBYTE_AMX_ORACLE_DIR AND Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_amx_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/amx/amx_oracle_diff.py" --sweep $<TARGET_FILE:xxbyte_amx_sweep>
            --oracle "${XXBYTE_AMX_ORACLE_DIR}" --work "${CMAKE_CURRENT_BINARY_DIR}/amx_oracle")
        set_tests_properties(xxbyte_amx_oracle PROPERTIES TIMEOUT 3600 LABELS "amx;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_ANGELSCRIPT AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/angelscript/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_angelscript_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/angelscript/generate_tables.py" --check)
    endif()
    # The AngelScript SDK (zlib) runs only as an external oracle: build
    # tools/angelscript/as_oracle_host.cpp against it (see tools/angelscript/README.md).
    set(XXBYTE_ANGELSCRIPT_ORACLE_HOST "" CACHE FILEPATH "as_oracle_host built against the AngelScript SDK, for the differential test")
    add_executable(xxbyte_angelscript_sweep tools/angelscript/as_sweep.c)
    target_compile_features(xxbyte_angelscript_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_angelscript_sweep PRIVATE xxbyte::xxbyte)
    if(XXBYTE_ANGELSCRIPT_ORACLE_HOST AND Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_angelscript_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/angelscript/as_oracle_diff.py" --host "${XXBYTE_ANGELSCRIPT_ORACLE_HOST}"
            --sweep $<TARGET_FILE:xxbyte_angelscript_sweep> --work "${CMAKE_CURRENT_BINARY_DIR}/angelscript_oracle")
        set_tests_properties(xxbyte_angelscript_oracle PROPERTIES TIMEOUT 3600 LABELS "angelscript;oracle")
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_BTCSCRIPT AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/btcscript/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_btcscript_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/btcscript/generate_tables.py" --check)
    endif()
    add_executable(xxbyte_btcscript_sweep tools/btcscript/btcscript_sweep.c)
    target_compile_features(xxbyte_btcscript_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_btcscript_sweep PRIVATE xxbyte::xxbyte)
    # python-bitcoinlib (LGPL) runs only as an external oracle, in the Python given here.
    set(XXBYTE_BTCSCRIPT_ORACLE_PYTHON "" CACHE FILEPATH "Python with python-bitcoinlib, for the Bitcoin Script differential test")
    if(XXBYTE_BTCSCRIPT_ORACLE_PYTHON)
        add_test(NAME xxbyte_btcscript_bitcoinlib_differential COMMAND "${XXBYTE_BTCSCRIPT_ORACLE_PYTHON}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/btcscript/btcscript_diff.py" --sweep $<TARGET_FILE:xxbyte_btcscript_sweep>)
        set_tests_properties(xxbyte_btcscript_bitcoinlib_differential PROPERTIES TIMEOUT 3600 LABELS "btcscript;oracle")
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_CBPF AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/cbpf/cbpf_sweep.c")
    add_executable(xxbyte_cbpf_sweep tools/cbpf/cbpf_sweep.c)
    target_compile_features(xxbyte_cbpf_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_cbpf_sweep PRIVATE xxbyte::xxbyte)
    # libpcap runs only as an external oracle (bpf_image through ctypes, and
    # "tcpdump -d" / "-ddd" for compiled filter expressions).
    set(XXBYTE_CBPF_ORACLE_LIBPCAP "" CACHE FILEPATH "libpcap shared library, for the classic BPF bpf_image differential test")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(XXBYTE_CBPF_ORACLE_LIBPCAP AND Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_cbpf_bpf_image_differential COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/cbpf/cbpf_pcap_diff.py" --libpcap "${XXBYTE_CBPF_ORACLE_LIBPCAP}"
            --sweep $<TARGET_FILE:xxbyte_cbpf_sweep> --cli $<TARGET_FILE:xxbyte_cli>
            --filters "${CMAKE_CURRENT_SOURCE_DIR}/tools/cbpf/filters.txt")
        set_tests_properties(xxbyte_cbpf_bpf_image_differential PROPERTIES TIMEOUT 3600 LABELS "cbpf;oracle")
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_CFF AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/cff/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_cff_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/cff/generate_tables.py" --check)
    endif()
    add_executable(xxbyte_cff_sweep tools/cff/cff_sweep.c)
    target_compile_features(xxbyte_cff_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_cff_sweep PRIVATE xxbyte::xxbyte)
    # fontTools (cffLib, psCharStrings) runs only as an external oracle: a Python with fontTools.
    set(XXBYTE_CFF_ORACLE_PYTHON "" CACHE FILEPATH "Python with fontTools, for the CFF differential test")
    set(XXBYTE_CFF_ORACLE_FONTS "/usr/share/fonts" CACHE STRING "Font files or directories for the CFF differential test")
    if(XXBYTE_CFF_ORACLE_PYTHON AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_cff_fonttools_differential COMMAND "${XXBYTE_CFF_ORACLE_PYTHON}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/cff/cff_diff.py" --cli $<TARGET_FILE:xxbyte_cli>
            --sweep $<TARGET_FILE:xxbyte_cff_sweep> --work "${CMAKE_CURRENT_BINARY_DIR}/cff-diff"
            --fonts "${XXBYTE_CFF_ORACLE_FONTS}")
        set_tests_properties(xxbyte_cff_fonttools_differential PROPERTIES TIMEOUT 3600 LABELS "cff;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_DART AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/dart/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_dart_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/dart/generate_tables.py" --check)
        # dart2bytecode of a Dart SDK runs only as an external oracle: point
        # XXBYTE_DART_SDK at an unpacked dart-sdk (3.14.x).
        set(XXBYTE_DART_SDK "" CACHE PATH "Dart SDK (dart-sdk directory), for the Dart bytecode differential test")
        if(XXBYTE_DART_SDK AND TARGET xxbyte_cli)
            add_test(NAME xxbyte_dart_oracle COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/dart/dart_diff.py" --cli $<TARGET_FILE:xxbyte_cli>
                --sdk "${XXBYTE_DART_SDK}" --work "${CMAKE_CURRENT_BINARY_DIR}/dart-oracle")
            set_tests_properties(xxbyte_dart_oracle PROPERTIES TIMEOUT 3600 LABELS "dart;oracle")
        endif()
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_ELC AND TARGET xxbyte_cli)
    # Emacs runs only as a black-box oracle: byte-compile and disassemble.
    find_program(XXBYTE_ELC_EMACS NAMES emacs emacs-nox)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(XXBYTE_ELC_EMACS AND Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_elc_emacs_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/elc/elc_oracle.py" --emacs "${XXBYTE_ELC_EMACS}"
            --cli $<TARGET_FILE:xxbyte_cli> --work "${CMAKE_CURRENT_BINARY_DIR}/elc_oracle" --random 500)
        set_tests_properties(xxbyte_elc_emacs_oracle PROPERTIES TIMEOUT 3600 LABELS "elc;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_FAS)
    # tools/fas/fas_diff.py: the independent Python decoder (fas_ref.py)
    # against xxbyte_cli on generated streams and containers. Spec-only:
    # both implement the same reconstruction; there is no FAS oracle.
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_fas_refdiff COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/fas/fas_diff.py" --cli $<TARGET_FILE:xxbyte_cli>
            --work "${CMAKE_CURRENT_BINARY_DIR}/fas-refdiff" --streams 400 --files 300)
        set_tests_properties(xxbyte_fas_refdiff PROPERTIES TIMEOUT 1800 LABELS "fas;oracle")
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_GAMEMAKER AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/gamemaker/gm_fuzz.c")
    add_executable(xxbyte_gamemaker_fuzz tools/gamemaker/gm_fuzz.c)
    target_compile_features(xxbyte_gamemaker_fuzz PRIVATE c_std_11)
    target_link_libraries(xxbyte_gamemaker_fuzz PRIVATE xxbyte::xxbyte)
    add_test(NAME xxbyte_gamemaker_fuzz COMMAND xxbyte_gamemaker_fuzz 20000)
    # UndertaleModTool's CLI runs only as an external oracle (black box: it
    # loads generated data files and prints its disassembly).
    set(XXBYTE_GAMEMAKER_ORACLE_UTMT "" CACHE FILEPATH "UndertaleModCli executable, for the GameMaker disassembly differential test")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(XXBYTE_GAMEMAKER_ORACLE_UTMT AND Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_gamemaker_utmt_differential COMMAND "${Python3_EXECUTABLE}" -I -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/gamemaker/gm_diff.py" --utmt "${XXBYTE_GAMEMAKER_ORACLE_UTMT}"
            --cli $<TARGET_FILE:xxbyte_cli> --work "${CMAKE_CURRENT_BINARY_DIR}/gamemaker-diff")
        set_tests_properties(xxbyte_gamemaker_utmt_differential PROPERTIES TIMEOUT 3600 LABELS "gamemaker;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_GLULX)
    add_executable(xxbyte_glulx_sweep tools/glulx/glulx_sweep.c)
    target_compile_features(xxbyte_glulx_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_glulx_sweep PRIVATE xxbyte::xxbyte)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    # Differential check against glulxa (0.51, GPL, run as a black box; see
    # tools/glulx/README.md) on generated assembler sources.
    set(XXBYTE_GLULX_GLULXA "" CACHE FILEPATH "glulxa executable (optional)")
    if(XXBYTE_GLULX_GLULXA AND Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_glulx_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/glulx/glulx_oracle_diff.py" --sweep $<TARGET_FILE:xxbyte_glulx_sweep>
            --glulxa "${XXBYTE_GLULX_GLULXA}" --work "${CMAKE_CURRENT_BINARY_DIR}/glulx_oracle" --files 40)
        set_tests_properties(xxbyte_glulx_oracle PROPERTIES TIMEOUT 3600 LABELS "glulx;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_HARBOUR AND XXBYTE_HARBOUR_COMPILER AND EXISTS "${XXBYTE_HARBOUR_COMPILER}" AND TARGET xxbyte_cli)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        # Black-box oracle: the Harbour compiler's -gc2 listing against xxbyte_cli -F of its -gh output.
        add_test(NAME xxbyte_harbour_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/harbour/hb_oracle.py" --harbour "${XXBYTE_HARBOUR_COMPILER}"
            --cli $<TARGET_FILE:xxbyte_cli> --corpus "${CMAKE_CURRENT_SOURCE_DIR}/tools/harbour/corpus")
        set_tests_properties(xxbyte_harbour_oracle PROPERTIES TIMEOUT 3600 LABELS "harbour;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_HASHLINK)
    # tools/hashlink/hl_diff.py: modules written by make_hl.py, read by HashLink's own
    # reader (hl_oracle.c, built against a HashLink source tree) and by xxbyte_cli -F.
    set(XXBYTE_HASHLINK_SOURCE "" CACHE PATH "Built HashLink source tree (src/code.o, libhl.so, hl), for the HashLink oracle test")
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(XXBYTE_HASHLINK_SOURCE AND Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_hashlink_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/hashlink/hl_diff.py" --cli $<TARGET_FILE:xxbyte_cli>
            --hashlink "${XXBYTE_HASHLINK_SOURCE}" --work "${CMAKE_CURRENT_BINARY_DIR}/hashlink-oracle")
        set_tests_properties(xxbyte_hashlink_oracle PROPERTIES TIMEOUT 1800 LABELS "hashlink;oracle")
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_JAVACARD AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/javacard/make_cap.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_javacard_samples_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/javacard/make_cap.py" --check "${CMAKE_CURRENT_SOURCE_DIR}/tests/javacard_sample_caps.inc")
        add_executable(xxbyte_javacard_sweep tools/javacard/jc_sweep.c)
        target_compile_features(xxbyte_javacard_sweep PRIVATE c_std_11)
        target_link_libraries(xxbyte_javacard_sweep PRIVATE xxbyte::xxbyte)
        add_test(NAME xxbyte_javacard_reference_diff COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/javacard/jc_ref.py" --sweep $<TARGET_FILE:xxbyte_javacard_sweep>)
        set_tests_properties(xxbyte_javacard_reference_diff PROPERTIES TIMEOUT 1800 LABELS "javacard;spec")
        if(TARGET xxbyte_cli)
            add_test(NAME xxbyte_javacard_cap_files COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/javacard/cap_files.py" --cli $<TARGET_FILE:xxbyte_cli>)
            set_tests_properties(xxbyte_javacard_cap_files PROPERTIES TIMEOUT 1800 LABELS "javacard;spec")
        endif()
    endif()
    # The JCVMS text (pdftotext -layout of the Oracle PDF, not shipped): checks
    # the opcode table and operand sizes against the specification itself.
    set(XXBYTE_JAVACARD_SPEC_TEXT "" CACHE FILEPATH "pdftotext -layout output of the JCVMS 3.1 PDF")
    if(XXBYTE_JAVACARD_SPEC_TEXT AND Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_javacard_spec_table COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/javacard/jc_ref.py" --spec "${XXBYTE_JAVACARD_SPEC_TEXT}" --sweep $<TARGET_FILE:xxbyte_javacard_sweep>)
        set_tests_properties(xxbyte_javacard_spec_table PROPERTIES LABELS "javacard;spec")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_JSC AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/jsc/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_jsc_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/jsc/generate_tables.py" --check)
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_LINGO AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/lingo/lingo_sweep.c")
    add_executable(xxbyte_lingo_sweep tools/lingo/lingo_sweep.c)
    target_compile_features(xxbyte_lingo_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_lingo_sweep PRIVATE xxbyte::xxbyte)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        # random bytes and damaged synthetic movies: no crash, no error leak
        add_test(NAME xxbyte_lingo_fuzz COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/lingo/lingo_fuzz.py" --sweep $<TARGET_FILE:xxbyte_lingo_sweep>
            --work "${CMAKE_CURRENT_BINARY_DIR}/lingo-fuzz")
        set_tests_properties(xxbyte_lingo_fuzz PROPERTIES TIMEOUT 1800 LABELS "lingo")
    endif()
    # ProjectorRays runs only as an external oracle: its CLI ("projectorrays")
    # and/or tools/lingo/lingo_lasm.cpp built against it (see tools/lingo/README.md)
    set(XXBYTE_LINGO_ORACLE_LASM "" CACHE FILEPATH "lingo_lasm (ProjectorRays' reader), for the Lingo listing differential test")
    set(XXBYTE_LINGO_ORACLE_PROJECTORRAYS "" CACHE FILEPATH "the projectorrays executable, for the Lingo .lasm differential test")
    if(Python3_Interpreter_FOUND AND TARGET xxbyte_cli AND (XXBYTE_LINGO_ORACLE_LASM OR XXBYTE_LINGO_ORACLE_PROJECTORRAYS))
        set(_xxbyte_lingo_oracle_args)
        if(XXBYTE_LINGO_ORACLE_LASM)
            list(APPEND _xxbyte_lingo_oracle_args --lasm "${XXBYTE_LINGO_ORACLE_LASM}")
        endif()
        if(XXBYTE_LINGO_ORACLE_PROJECTORRAYS)
            list(APPEND _xxbyte_lingo_oracle_args --projectorrays "${XXBYTE_LINGO_ORACLE_PROJECTORRAYS}")
        endif()
        add_test(NAME xxbyte_lingo_projectorrays_differential COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/lingo/lingo_diff.py" ${_xxbyte_lingo_oracle_args}
            --cli $<TARGET_FILE:xxbyte_cli> --work "${CMAKE_CURRENT_BINARY_DIR}/lingo-diff")
        set_tests_properties(xxbyte_lingo_projectorrays_differential PROPERTIES TIMEOUT 3600 LABELS "lingo;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_LLVMBC AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/llvmbc/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_llvmbc_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/llvmbc/generate_tables.py" --check)
    endif()
    add_executable(xxbyte_llvmbc_dump tools/llvmbc/llvmbc_dump.c)
    target_compile_features(xxbyte_llvmbc_dump PRIVATE c_std_11)
    target_link_libraries(xxbyte_llvmbc_dump PRIVATE xxbyte::xxbyte)
    add_executable(xxbyte_llvmbc_fuzz tools/llvmbc/llvmbc_fuzz.c)
    target_compile_features(xxbyte_llvmbc_fuzz PRIVATE c_std_11)
    target_link_libraries(xxbyte_llvmbc_fuzz PRIVATE xxbyte::xxbyte)
    add_test(NAME xxbyte_llvmbc_fuzz COMMAND xxbyte_llvmbc_fuzz 20000)
    set_tests_properties(xxbyte_llvmbc_fuzz PROPERTIES TIMEOUT 1800 LABELS "llvmbc;fuzz")
    # llvm-bcanalyzer / llvm-dis / clang / llvm-as of LLVM run only as external
    # oracles (black boxes) on a generated corpus.
    find_program(XXBYTE_LLVMBC_BCANALYZER NAMES llvm-bcanalyzer-21 llvm-bcanalyzer)
    if(XXBYTE_LLVMBC_BCANALYZER AND Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_llvmbc_bcanalyzer_differential COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/llvmbc/llvmbc_diff.py" --bcanalyzer "${XXBYTE_LLVMBC_BCANALYZER}"
            --dump $<TARGET_FILE:xxbyte_llvmbc_dump> --work "${CMAKE_CURRENT_BINARY_DIR}/llvmbc-diff")
        set_tests_properties(xxbyte_llvmbc_bcanalyzer_differential PROPERTIES TIMEOUT 3600 LABELS "llvmbc;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_LUAU)
    # luau-compile of a Luau release runs only as an external oracle.
    set(XXBYTE_LUAU_COMPILE "" CACHE FILEPATH "luau-compile (Luau release), for the Luau differential test")
    if(XXBYTE_LUAU_COMPILE AND TARGET xxbyte_cli)
        find_package(Python3 QUIET COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_test(NAME xxbyte_luau_oracle COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/luau/luau_diff.py" --cli $<TARGET_FILE:xxbyte_cli>
                --luau-compile "${XXBYTE_LUAU_COMPILE}" --work "${CMAKE_CURRENT_BINARY_DIR}/luau-oracle")
            set_tests_properties(xxbyte_luau_oracle PROPERTIES TIMEOUT 1800 LABELS "luau;oracle")
        endif()
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_MOVE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/move/move_fuzz.c")
    add_executable(xxbyte_move_fuzz tools/move/move_fuzz.c)
    target_compile_features(xxbyte_move_fuzz PRIVATE c_std_11)
    target_link_libraries(xxbyte_move_fuzz PRIVATE xxbyte::xxbyte)
    add_test(NAME xxbyte_move_fuzz COMMAND xxbyte_move_fuzz 20000)
    # The mv-binary-format crate runs only as an external oracle
    # (tools/move/oracle, built with cargo outside this tree).
    set(XXBYTE_MOVE_ORACLE_DIR "" CACHE PATH "directory with move-oracle-16/-20/-32 (tools/move/README.md), for the Move differential test")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(XXBYTE_MOVE_ORACLE_DIR AND Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_move_crate_differential COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/move/move_diff.py" --oracle-dir "${XXBYTE_MOVE_ORACLE_DIR}"
            --cli $<TARGET_FILE:xxbyte_cli> --work "${CMAKE_CURRENT_BINARY_DIR}/move_diff" --count 200)
        set_tests_properties(xxbyte_move_crate_differential PROPERTIES TIMEOUT 3600 LABELS "move;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_NEKO)
    # tools/neko/neko_diff.py: .neko sources compiled by nekoc, its own dump (nekoc -d)
    # against xxbyte_cli -F, and nekovm runs them. Only when nekoc is installed.
    find_program(XXBYTE_NEKOC nekoc)
    find_program(XXBYTE_NEKOVM nekovm)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(XXBYTE_NEKOC AND Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_neko_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/neko/neko_diff.py" --cli $<TARGET_FILE:xxbyte_cli>
            --nekoc "${XXBYTE_NEKOC}" --nekovm "${XXBYTE_NEKOVM}" --work "${CMAKE_CURRENT_BINARY_DIR}/neko-oracle")
        set_tests_properties(xxbyte_neko_oracle PROPERTIES TIMEOUT 1800 LABELS "neko;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_PICKLE)
    # pickletools of a CPython 3 runs only as an external oracle.
    find_package(Python3 QUIET COMPONENTS Interpreter)
    set(XXBYTE_PICKLE_ORACLE_PYTHON "${Python3_EXECUTABLE}" CACHE FILEPATH "Python 3 whose pickletools is the pickle oracle")
    add_executable(xxbyte_pickle_sweep tools/pickle/pickle_sweep.c)
    target_compile_features(xxbyte_pickle_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_pickle_sweep PRIVATE xxbyte::xxbyte)
    if(XXBYTE_PICKLE_ORACLE_PYTHON)
        add_test(NAME xxbyte_pickle_oracle COMMAND "${XXBYTE_PICKLE_ORACLE_PYTHON}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/pickle/pickle_diff.py" --sweep $<TARGET_FILE:xxbyte_pickle_sweep>
            --work "${CMAKE_CURRENT_BINARY_DIR}/pickle-oracle" --count 3000)
        set_tests_properties(xxbyte_pickle_oracle PROPERTIES TIMEOUT 1800 LABELS "pickle;oracle")
        # random and damaged pickles and ZIPs (no oracle); meant for ASAN/UBSAN builds
        add_test(NAME xxbyte_pickle_fuzz COMMAND "${XXBYTE_PICKLE_ORACLE_PYTHON}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/pickle/pickle_fuzz.py" --sweep $<TARGET_FILE:xxbyte_pickle_sweep>
            --work "${CMAKE_CURRENT_BINARY_DIR}/pickle-fuzz" --count 5000)
        set_tests_properties(xxbyte_pickle_fuzz PROPERTIES TIMEOUT 1800 LABELS "pickle;fuzz")
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_SBPF AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/sbpf/sbpf_fuzz.c")
    add_executable(xxbyte_sbpf_fuzz tools/sbpf/sbpf_fuzz.c)
    target_compile_features(xxbyte_sbpf_fuzz PRIVATE c_std_11)
    target_link_libraries(xxbyte_sbpf_fuzz PRIVATE xxbyte::xxbyte)
    add_test(NAME xxbyte_sbpf_fuzz COMMAND xxbyte_sbpf_fuzz 20000)
    # The solana-sbpf crate runs only as an external oracle
    # (tools/sbpf/oracle, built with cargo outside this tree).
    set(XXBYTE_SBPF_ORACLE "" CACHE FILEPATH "sbpf-oracle binary (tools/sbpf/README.md), for the sBPF differential test")
    set(XXBYTE_SBPF_ELF_DIR "" CACHE PATH "directory of sBPF ELF files (the crate's tests/elfs) for the sBPF differential test")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(XXBYTE_SBPF_ORACLE AND Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_sbpf_crate_differential COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/sbpf/sbpf_diff.py" --oracle "${XXBYTE_SBPF_ORACLE}" --elf-dir "${XXBYTE_SBPF_ELF_DIR}"
            --cli $<TARGET_FILE:xxbyte_cli> --work "${CMAKE_CURRENT_BINARY_DIR}/sbpf_diff" --count 200)
        set_tests_properties(xxbyte_sbpf_crate_differential PROPERTIES TIMEOUT 3600 LABELS "sbpf;oracle")
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_SPIDERMONKEY AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/spidermonkey/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_spidermonkey_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/spidermonkey/generate_tables.py" --check)
    endif()
    # The reference js shell (a Firefox jsshell build of the mode's release)
    # runs only as an external black-box oracle.
    set(XXBYTE_SPIDERMONKEY_JS "" CACHE FILEPATH "SpiderMonkey js shell, for the JSOp differential test")
    if(XXBYTE_SPIDERMONKEY_JS AND Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_spidermonkey_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/spidermonkey/sm_oracle_diff.py" --js "${XXBYTE_SPIDERMONKEY_JS}"
            --cli $<TARGET_FILE:xxbyte_cli> --programs 600)
        set_tests_properties(xxbyte_spidermonkey_oracle PROPERTIES TIMEOUT 1800 LABELS "spidermonkey;oracle")
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_SPIRV)
    add_executable(xxbyte_spirv_tests tests/test_spirv.c)
    target_compile_features(xxbyte_spirv_tests PRIVATE c_std_11)
    target_link_libraries(xxbyte_spirv_tests PRIVATE xxbyte::xxbyte)
    add_test(NAME xxbyte_spirv_tests COMMAND xxbyte_spirv_tests)
    set_tests_properties(xxbyte_spirv_tests PROPERTIES TIMEOUT 1800 LABELS "spirv")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/spirv/generate_tables.py")
        add_test(NAME xxbyte_spirv_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/spirv/generate_tables.py" --check)
        set_tests_properties(xxbyte_spirv_tables_current PROPERTIES LABELS "spirv")
    endif()
    # spirv-dis (SPIRV-Tools) runs only as an external oracle.
    find_program(XXBYTE_SPIRV_DIS spirv-dis)
    if(Python3_Interpreter_FOUND AND XXBYTE_SPIRV_DIS AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_spirv_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/spirv/spirv_diff.py" --cli $<TARGET_FILE:xxbyte_cli>
            --spirv-dis "${XXBYTE_SPIRV_DIS}" --work "${CMAKE_CURRENT_BINARY_DIR}/spirv-oracle" --count 300)
        set_tests_properties(xxbyte_spirv_oracle PROPERTIES TIMEOUT 3600 LABELS "spirv;oracle")
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_TCL AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/tcl/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_tcl_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/tcl/generate_tables.py" --check)
    endif()
    add_executable(xxbyte_tcl_sweep tools/tcl/tcl_sweep.c)
    target_compile_features(xxbyte_tcl_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_tcl_sweep PRIVATE xxbyte::xxbyte)
    # The Tcl interpreters run only as external oracles (their own
    # disassembler, tcl::unsupported::disassemble): a list of tclsh 8.6/9.0.
    set(XXBYTE_TCL_ORACLE_TCLSH "" CACHE STRING "tclsh 8.6 and/or 9.0 executables, for the Tcl disassembler differential tests")
    if(XXBYTE_TCL_ORACLE_TCLSH AND Python3_Interpreter_FOUND AND TARGET xxbyte_cli)
        set(_xxbyte_tcl_n 0)
        foreach(_xxbyte_tclsh IN LISTS XXBYTE_TCL_ORACLE_TCLSH)
            math(EXPR _xxbyte_tcl_n "${_xxbyte_tcl_n} + 1")
            add_test(NAME xxbyte_tcl_disassembler_differential_${_xxbyte_tcl_n} COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/tcl/tcl_diff.py" --tclsh "${_xxbyte_tclsh}"
                --cli $<TARGET_FILE:xxbyte_cli> --sweep $<TARGET_FILE:xxbyte_tcl_sweep>
                --work "${CMAKE_CURRENT_BINARY_DIR}/tcl-diff-${_xxbyte_tcl_n}")
            set_tests_properties(xxbyte_tcl_disassembler_differential_${_xxbyte_tcl_n} PROPERTIES TIMEOUT 3600 LABELS "tcl;oracle")
        endforeach()
    endif()
endif()


if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_TRUETYPE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/truetype/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_truetype_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/truetype/generate_tables.py" --check)
    endif()
    add_executable(xxbyte_truetype_sweep tools/truetype/truetype_sweep.c)
    target_compile_features(xxbyte_truetype_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_truetype_sweep PRIVATE xxbyte::xxbyte)
    # fontTools (ttProgram) runs only as an external oracle: a Python with fontTools.
    set(XXBYTE_TRUETYPE_ORACLE_PYTHON "" CACHE FILEPATH "Python with fontTools, for the TrueType differential test")
    set(XXBYTE_TRUETYPE_ORACLE_FONTS "/usr/share/fonts" CACHE STRING "Font files or directories for the TrueType differential test")
    if(XXBYTE_TRUETYPE_ORACLE_PYTHON AND TARGET xxbyte_cli)
        add_test(NAME xxbyte_truetype_fonttools_differential COMMAND "${XXBYTE_TRUETYPE_ORACLE_PYTHON}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/truetype/truetype_diff.py" --cli $<TARGET_FILE:xxbyte_cli>
            --sweep $<TARGET_FILE:xxbyte_truetype_sweep> --work "${CMAKE_CURRENT_BINARY_DIR}/truetype-diff"
            --fonts "${XXBYTE_TRUETYPE_ORACLE_FONTS}")
        set_tests_properties(xxbyte_truetype_fonttools_differential PROPERTIES TIMEOUT 3600 LABELS "truetype;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_ZMACHINE)
    add_executable(xxbyte_zmachine_sweep tools/zmachine/zmachine_sweep.c)
    target_compile_features(xxbyte_zmachine_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_zmachine_sweep PRIVATE xxbyte::xxbyte)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    # Differential check against txd (ztools 7/3.1, ifarchive.org; see
    # tools/zmachine/README.md) on generated story files.
    set(XXBYTE_ZMACHINE_TXD "" CACHE FILEPATH "txd executable (optional)")
    if(XXBYTE_ZMACHINE_TXD AND Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_zmachine_oracle COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/zmachine/zmachine_oracle_diff.py" --sweep $<TARGET_FILE:xxbyte_zmachine_sweep>
            --txd "${XXBYTE_ZMACHINE_TXD}" --work "${CMAKE_CURRENT_BINARY_DIR}/zmachine_oracle" --stories 40)
        set_tests_properties(xxbyte_zmachine_oracle PROPERTIES TIMEOUT 3600 LABELS "zmachine;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_AML)
    add_executable(xxbyte_aml_sweep tools/aml/aml_sweep.c)
    target_compile_features(xxbyte_aml_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_aml_sweep PRIVATE xxbyte::xxbyte)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        # spec-only: tables built by tools/aml/make_aml.py straight from the ACPI 6.5 grammar
        add_test(NAME xxbyte_aml_generated COMMAND "${Python3_EXECUTABLE}" -I -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/aml/aml_check.py" --sweep $<TARGET_FILE:xxbyte_aml_sweep>
            --work "${CMAKE_CURRENT_BINARY_DIR}/aml_generated" --tables 300)
        set_tests_properties(xxbyte_aml_generated PROPERTIES TIMEOUT 1800 LABELS "aml")
        # random and damaged tables (no oracle); meant for ASAN/UBSAN builds
        add_test(NAME xxbyte_aml_fuzz COMMAND "${Python3_EXECUTABLE}" -I -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/aml/aml_check.py" --sweep $<TARGET_FILE:xxbyte_aml_sweep>
            --work "${CMAKE_CURRENT_BINARY_DIR}/aml_fuzz" --fuzz 4000)
        set_tests_properties(xxbyte_aml_fuzz PROPERTIES TIMEOUT 1800 LABELS "aml;fuzz")
    endif()
    # Differential check against iasl (ACPICA, run as a black box; see tools/aml/README.md).
    set(XXBYTE_AML_IASL "" CACHE FILEPATH "iasl executable (optional)")
    if(XXBYTE_AML_IASL AND Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_aml_iasl COMMAND "${Python3_EXECUTABLE}" -I -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/aml/aml_iasl_diff.py" --sweep $<TARGET_FILE:xxbyte_aml_sweep>
            --iasl "${XXBYTE_AML_IASL}" --work "${CMAKE_CURRENT_BINARY_DIR}/aml_iasl" --files 60)
        set_tests_properties(xxbyte_aml_iasl PROPERTIES TIMEOUT 3600 LABELS "aml;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_FCODE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/fcode/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_fcode_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/fcode/generate_tables.py" --check)
    endif()
    add_executable(xxbyte_fcode_sweep tools/fcode/fcode_sweep.c)
    target_compile_features(xxbyte_fcode_sweep PRIVATE c_std_11)
    target_link_libraries(xxbyte_fcode_sweep PRIVATE xxbyte::xxbyte)
    # random and damaged FCode programs and PCI ROM images (no oracle); meant for ASAN/UBSAN builds
    add_executable(xxbyte_fcode_fuzz tools/fcode/fcode_fuzz.c)
    target_compile_features(xxbyte_fcode_fuzz PRIVATE c_std_11)
    target_link_libraries(xxbyte_fcode_fuzz PRIVATE xxbyte::xxbyte)
    add_test(NAME xxbyte_fcode_fuzz COMMAND xxbyte_fcode_fuzz 40000)
    set_tests_properties(xxbyte_fcode_fuzz PROPERTIES TIMEOUT 1800 LABELS "fcode;fuzz")
    # fcode-utils' detok and toke (GPL) run only as external black-box checkers.
    set(XXBYTE_FCODE_DETOK "" CACHE FILEPATH "fcode-utils detok executable (optional)")
    set(XXBYTE_FCODE_TOKE "" CACHE FILEPATH "fcode-utils toke executable (optional)")
    if(XXBYTE_FCODE_DETOK AND Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_fcode_detok_differential COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/fcode/fcode_detok_diff.py" --sweep $<TARGET_FILE:xxbyte_fcode_sweep>
            --detok "${XXBYTE_FCODE_DETOK}" --toke "${XXBYTE_FCODE_TOKE}" --work "${CMAKE_CURRENT_BINARY_DIR}/fcode-detok" --count 2000)
        set_tests_properties(xxbyte_fcode_detok_differential PROPERTIES TIMEOUT 3600 LABELS "fcode;oracle")
    endif()
endif()

if(XXBYTE_BUILD_TESTS AND _xxbyte_enable_XLM AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/xlm/generate_tables.py")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME xxbyte_xlm_tables_current COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/xlm/generate_tables.py" --check)
    endif()
    # oletools' plugin_biff (public domain) runs only as an external oracle:
    # point this at a Python that has oletools installed.
    set(XXBYTE_XLM_ORACLE_PYTHON "" CACHE FILEPATH "Python with oletools, for the XLM formula differential test")
    if(XXBYTE_XLM_ORACLE_PYTHON)
        add_executable(xxbyte_xlm_sweep tools/xlm/xlm_sweep.c)
        target_compile_features(xxbyte_xlm_sweep PRIVATE c_std_11)
        target_link_libraries(xxbyte_xlm_sweep PRIVATE xxbyte::xxbyte)
        add_test(NAME xxbyte_xlm_biff_differential COMMAND "${XXBYTE_XLM_ORACLE_PYTHON}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/xlm/xlm_biff_diff.py" --sweep $<TARGET_FILE:xxbyte_xlm_sweep>)
        set_tests_properties(xxbyte_xlm_biff_differential PROPERTIES TIMEOUT 1800 LABELS "xlm;oracle")
        if(TARGET xxbyte_cli)
            add_test(NAME xxbyte_xlm_biff_files COMMAND "${XXBYTE_XLM_ORACLE_PYTHON}" -I
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/xlm/xlm_biff_files.py" --cli $<TARGET_FILE:xxbyte_cli>
                --python "${XXBYTE_XLM_ORACLE_PYTHON}")
            set_tests_properties(xxbyte_xlm_biff_files PROPERTIES TIMEOUT 1800 LABELS "xlm;oracle")
        endif()
    endif()
endif()
