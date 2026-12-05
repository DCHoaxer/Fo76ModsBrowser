# Plugin DLLs use the dynamic CRT; the static libraries that tests and tools
# also link keep the static CRT. One library cannot be linked with both, so the
# plugin links a copy built from the same sources and settings.

# Adds ${target}_dynamic_crt, a static library with the sources, compile
# settings and IPO setting of ${target}, built with the dynamic CRT. Libraries
# that ${target} links and that already have a copy are replaced by the copy,
# also inside generator expressions such as $<LINK_ONLY:...>, so dependencies
# are copied first. REPLACE takes pairs of link items: the first of each pair
# is swapped for the second in the copy, for prebuilt libraries that ship one
# file per CRT. Call it after the last change to ${target}; the settings are
# read when it runs. Source file properties are shared because the copy is
# defined in the same directory.
function(xscal_add_dynamic_crt_copy target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "REPLACE")
    set(copy "${target}_dynamic_crt")
    get_target_property(sources ${target} SOURCES)
    add_library(${copy} STATIC ${sources})

    foreach(property IN ITEMS
            INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES
            INTERFACE_INCLUDE_DIRECTORIES INTERFACE_COMPILE_DEFINITIONS
            INTERFACE_COMPILE_OPTIONS INTERFACE_COMPILE_FEATURES
            INTERPROCEDURAL_OPTIMIZATION_RELEASE INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL)
        get_target_property(value ${target} ${property})
        if(NOT value STREQUAL "value-NOTFOUND")
            set_property(TARGET ${copy} PROPERTY ${property} "${value}")
        endif()
    endforeach()

    # target_include_directories(SYSTEM) keeps its own system flag outside the
    # properties above; the directories are listed here.
    get_target_property(system ${target} INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)
    if(NOT system STREQUAL "system-NOTFOUND")
        target_include_directories(${copy} SYSTEM PUBLIC ${system})
    endif()

    get_property(copied GLOBAL PROPERTY XSCAL_DYNAMIC_CRT_COPIES)
    foreach(property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
        get_target_property(libraries ${target} ${property})
        if(libraries STREQUAL "libraries-NOTFOUND")
            continue()
        endif()
        set(mapped "")
        foreach(library IN LISTS libraries)
            foreach(original IN LISTS copied)
                string(REGEX REPLACE "(^|[^A-Za-z0-9_])${original}($|[^A-Za-z0-9_])"
                    "\\1${original}_dynamic_crt\\2" library "${library}")
            endforeach()
            set(pairs ${arg_REPLACE})
            while(pairs)
                list(POP_FRONT pairs from to)
                string(REPLACE "${from}" "${to}" library "${library}")
            endwhile()
            list(APPEND mapped "${library}")
        endforeach()
        set_property(TARGET ${copy} PROPERTY ${property} "${mapped}")
    endforeach()

    set_property(TARGET ${copy} PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    set_property(GLOBAL APPEND PROPERTY XSCAL_DYNAMIC_CRT_COPIES ${target})
endfunction()
