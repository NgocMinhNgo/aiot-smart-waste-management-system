# Lets an ESP-IDF project (firmware/camera-espdl) use this library as a component.
# The Arduino projects do not read this file: PlatformIO builds them from library.json.
idf_component_register(SRC_DIRS "src" INCLUDE_DIRS "src")

# The image resize must match Pillow bit for bit: never fuse a multiply with an add.
target_compile_options(${COMPONENT_LIB} PRIVATE -ffp-contract=off)
