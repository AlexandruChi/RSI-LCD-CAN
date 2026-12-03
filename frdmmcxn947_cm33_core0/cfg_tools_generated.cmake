
# Added by cfg_resolve west command
mcux_add_include(
	BASE_PATH ${CMAKE_CURRENT_LIST_DIR}
	INCLUDES utilities
)

# Added by cfg_resolve west command
mcux_add_source(
	BASE_PATH ${CMAKE_CURRENT_LIST_DIR}
	SOURCES utilities/fsl_debug_console_conf.h
)
