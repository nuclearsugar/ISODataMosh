// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>

namespace ffglitch_shader {
// Exact integer form of ff_convert_matrix's x64 qmat16/bias16 tables.
// The current live profile is linear with fixed matrices; rebuilding resources
// after resize/context replacement regenerates this table from those matrices.
// A future matrix/scale-profile setter must invalidate it at the same boundary.
using NativeQuantizerTable=std::array<std::int32_t,31*2*64*2>;
inline NativeQuantizerTable makeNativeQuantizerTable(const std::array<std::int32_t,256>& matrices) {
    NativeQuantizerTable table{};
    for(int q=1;q<=31;++q)for(int intra=0;intra<2;++intra)for(int k=0;k<64;++k) {
        const int matrix=matrices[(intra?0:64)+k];
        if(matrix<1 || matrix>255)throw std::invalid_argument("Native quantizer matrix must be in 1..255");
        int reciprocal=131072/(2*q*matrix);
        if(reciprocal==0 || reciprocal==32768)reciprocal=32767;
        const int bias=intra?24576:0;
        const std::size_t index=std::size_t(((q-1)*2+intra)*64+k)*2;
        table[index]=reciprocal;
        table[index+1]=(bias+reciprocal/2)/reciprocal;
    }
    return table;
}
static_assert(sizeof(NativeQuantizerTable)==31*1024,"Native table contract");
} // namespace ffglitch_shader
