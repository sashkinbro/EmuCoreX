add_library(ecx-lz4
	lz4/lib/lz4.c
	lz4/lib/lz4.h
)

target_include_directories(ecx-lz4 PUBLIC lz4/lib)
target_compile_definitions(ecx-lz4 PUBLIC
	LZ4LIB_VISIBILITY=
)

add_library(LZ4::LZ4 ALIAS ecx-lz4)
