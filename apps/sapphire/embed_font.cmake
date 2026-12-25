# Reads a TrueType font file and generates a C header with the data as a byte array.
# Usage: cmake -DFONT_TTF=<input.ttf> -DFONT_HEADER=<output.h> -P embed_font.cmake

file(READ "${FONT_TTF}" FONT_HEX HEX)

# Convert the hex string into a C array: "0xXX,0xXX,..."
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," FONT_ARRAY "${FONT_HEX}")

# Calculate the size (hex string length / 2)
string(LENGTH "${FONT_HEX}" HEX_LEN)
math(EXPR FONT_SIZE "${HEX_LEN} / 2")

file(WRITE "${FONT_HEADER}" "/* Generated from Atascii-Basic.ttf — do not edit. */\n")
file(APPEND "${FONT_HEADER}" "#ifndef SAPPHIRE_FONT_DATA_H\n#define SAPPHIRE_FONT_DATA_H\n\n")
file(APPEND "${FONT_HEADER}" "#include <stddef.h>\n\n")
file(APPEND "${FONT_HEADER}" "static const unsigned char atascii_ttf[] = {\n${FONT_ARRAY}};\n\n")
file(APPEND "${FONT_HEADER}" "static const size_t atascii_ttf_size = ${FONT_SIZE};\n\n")
file(APPEND "${FONT_HEADER}" "#endif  // SAPPHIRE_FONT_DATA_H\n")
