The texture encoders WolfOSP's game compresses textures with
(client/cl_texenc.c, client/cl_texenc_blocks.cpp): bc7enc.cpp (BC7) and
rgbcx.cpp (BC1/DXT1 and BC3/DXT5), with their headers and rgbcx's table,
unchanged from bc7enc_rdo, https://github.com/richgel999/bc7enc_rdo, at
commit b9438627eef73a1157e84201b6fa6eb2ffd6d9f0. By Richard Geldreich, Jr.,
under the MIT licence, or in the public domain, as one chooses (LICENSE,
whose words on bc7e.ispc and LodePNG are about files not here).

The Makefile builds them into the game with the C++ compiler, without
exceptions or RTTI, and with SSE2 maths on 32-bit x86.
