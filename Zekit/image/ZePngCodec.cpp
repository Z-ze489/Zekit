








#include "ZeImageCodec.h"

#include <algorithm>
#include <memory>
#include <cstring>

namespace Kit {
namespace detail {
namespace {



uint32_t ReadBE32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

uint16_t ReadBE16(const uint8_t* p) {
    return uint16_t((uint16_t(p[0]) << 8) | uint16_t(p[1]));
}



uint32_t Crc32(const uint8_t* data, std::size_t len) {
    
    
    
    static const struct Table {
        uint32_t v[256];
        Table() {
            for (uint32_t n = 0; n < 256; ++n) {
                uint32_t c = n;
                for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                v[n] = c;
            }
        }
    } table;
    uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < len; ++i) c = table.v[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}



struct BitReader {
    const uint8_t* data;
    std::size_t size;
    std::size_t pos = 0;
    uint32_t bitBuf = 0;
    int bitCnt = 0;
    bool error = false;

    BitReader(const uint8_t* d, std::size_t n) : data(d), size(n) {}

    void Refill() {
        while (bitCnt <= 24 && pos < size) {
            bitBuf |= uint32_t(data[pos++]) << bitCnt;
            bitCnt += 8;
        }
    }

    uint32_t GetBits(int n) {
        if (n == 0) return 0;
        if (bitCnt < n) Refill();
        if (bitCnt < n) {
            error = true;
            return 0;
        }
        const uint32_t v = bitBuf & ((1u << n) - 1u);
        bitBuf >>= n;
        bitCnt -= n;
        return v;
    }

    uint32_t GetBit() { return GetBits(1); }

    
    
    void AlignToByte() {
        const int r = bitCnt & 7;
        bitBuf >>= r;
        bitCnt -= r;
        pos -= std::size_t(bitCnt) / 8;
        bitBuf = 0;
        bitCnt = 0;
    }

    int ReadByte() {
        if (pos >= size) {
            error = true;
            return -1;
        }
        return data[pos++];
    }
};









constexpr int kFastBits = 10;

struct Huffman {
    int count[16] = {0};
    std::vector<uint16_t> symbol;
    int16_t fast[1 << kFastBits] = {};

    
    
    static int16_t Pack(int len, int sym) { return int16_t((len << 9) | sym); }

    bool Build(const uint8_t* lengths, int n) {
        for (int i = 0; i < 16; ++i) count[i] = 0;
        for (int i = 0; i < n; ++i) {
            if (lengths[i] > 15) return false;
            count[lengths[i]]++;
        }
        count[0] = 0;

        int offs[16] = {0};
        for (int i = 1; i < 15; ++i) offs[i + 1] = offs[i] + count[i];

        symbol.assign(std::size_t(n), 0);
        for (int i = 0; i < n; ++i) {
            if (lengths[i]) symbol[std::size_t(offs[lengths[i]]++)] = uint16_t(i);
        }

        
        
        std::memset(fast, 0, sizeof(fast));
        int code = 0;      
        int index = 0;     
        for (int len = 1; len <= 15 && len <= kFastBits; ++len) {
            for (int i = 0; i < count[len]; ++i) {
                const int sym = symbol[std::size_t(index + i)];
                int rev = 0;
                int c = code + i;
                for (int b = 0; b < len; ++b) {
                    rev = (rev << 1) | (c & 1);
                    c >>= 1;
                }
                const int entry = Pack(len, sym);
                for (int fill = rev; fill < (1 << kFastBits); fill += (1 << len)) {
                    fast[fill] = int16_t(entry);
                }
            }
            index += count[len];
            code = (code + count[len]) << 1;
        }
        return true;
    }
};



int DecodeSymbolSlow(BitReader& br, const Huffman& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; ++len) {
        code |= int(br.GetBit());
        if (br.error) return -1;
        const int count = h.count[len];
        if (code - count < first) {
            const int slot = index + (code - first);
            if (slot < 0 || std::size_t(slot) >= h.symbol.size()) return -1;
            return int(h.symbol[std::size_t(slot)]);
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

inline int DecodeSymbol(BitReader& br, const Huffman& h) {
    if (br.bitCnt < kFastBits) br.Refill();
    if (br.bitCnt >= kFastBits) {
        const int16_t e = h.fast[br.bitBuf & ((1u << kFastBits) - 1u)];
        if (e != 0) {
            const int len = e >> 9;
            br.bitBuf >>= len;
            br.bitCnt -= len;
            return e & 0x1FF;
        }
    }
    return DecodeSymbolSlow(br, h);
}



bool InflateRaw(const uint8_t* data, std::size_t size, std::vector<uint8_t>& out,
                std::size_t expectedSize) {
    static const uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27,
                                          31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195,
                                          227, 258};
    static const uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                          2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
                                           193, 257, 385, 513, 769, 1025, 1537, 2049, 3073,
                                           4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                           6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

    BitReader br(data, size);
    
    
    
    out.assign(expectedSize, 0);
    std::size_t op = 0;

    bool finalBlock = false;
    while (!finalBlock) {
        finalBlock = br.GetBit() != 0;
        const int btype = int(br.GetBits(2));
        if (br.error) return false;

        if (btype == 0) { 
            br.AlignToByte();
            if (br.pos + 4 > br.size) return false;
            const uint8_t* p = br.data + br.pos;
            const uint32_t len = uint32_t(p[0]) | (uint32_t(p[1]) << 8);
            const uint32_t nlen = uint32_t(p[2]) | (uint32_t(p[3]) << 8);
            if ((len ^ 0xFFFFu) != nlen) return false;
            br.pos += 4;
            if (op + len > expectedSize) return false;
            if (br.pos + len > br.size) return false;
            std::memcpy(out.data() + op, br.data + br.pos, len);
            br.pos += len;
            op += len;
            continue;
        }
        if (btype != 1 && btype != 2) return false;

        Huffman lit, dist;
        if (btype == 1) { 
            uint8_t ll[288];
            for (int i = 0; i < 144; ++i) ll[i] = 8;
            for (int i = 144; i < 256; ++i) ll[i] = 9;
            for (int i = 256; i < 280; ++i) ll[i] = 7;
            for (int i = 280; i < 288; ++i) ll[i] = 8;
            if (!lit.Build(ll, 288)) return false;

            uint8_t dl[30];
            for (int i = 0; i < 30; ++i) dl[i] = 5;
            if (!dist.Build(dl, 30)) return false;
        } else { 
            const int hlit = int(br.GetBits(5)) + 257;
            const int hdist = int(br.GetBits(5)) + 1;
            const int hclen = int(br.GetBits(4)) + 4;
            if (br.error || hlit > 286 || hdist > 30) return false;

            static const int kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5,
                                           11, 4, 12, 3, 13, 2, 14, 1, 15};
            uint8_t cl[19] = {0};
            for (int i = 0; i < hclen; ++i) cl[kOrder[i]] = uint8_t(br.GetBits(3));
            if (br.error) return false;

            Huffman clh;
            if (!clh.Build(cl, 19)) return false;

            
            uint8_t lengths[320] = {0};
            int i = 0;
            while (i < hlit + hdist) {
                const int sym = DecodeSymbol(br, clh);
                if (sym < 0) return false;
                if (sym < 16) {
                    lengths[i++] = uint8_t(sym);
                } else if (sym == 16) {
                    if (i == 0) return false;
                    const int prev = lengths[i - 1];
                    int rep = 3 + int(br.GetBits(2));
                    while (rep-- && i < hlit + hdist) lengths[i++] = uint8_t(prev);
                } else if (sym == 17) {
                    int rep = 3 + int(br.GetBits(3));
                    while (rep-- && i < hlit + hdist) lengths[i++] = 0;
                } else { 
                    int rep = 11 + int(br.GetBits(7));
                    while (rep-- && i < hlit + hdist) lengths[i++] = 0;
                }
                if (br.error) return false;
            }
            if (!lit.Build(lengths, hlit)) return false;
            if (!dist.Build(lengths + hlit, hdist)) return false;
        }

        for (;;) {
            const int sym = DecodeSymbol(br, lit);
            if (sym < 0) return false;
            if (sym < 256) {
                if (op >= expectedSize) return false;
                out[op++] = uint8_t(sym);
                continue;
            }
            if (sym == 256) break;

            const int lenIdx = sym - 257;
            if (lenIdx >= 29) return false;
            const int len = int(kLenBase[lenIdx]) + int(br.GetBits(kLenExtra[lenIdx]));

            const int dSym = DecodeSymbol(br, dist);
            if (dSym < 0 || dSym >= 30) return false;
            const int back = int(kDistBase[dSym]) + int(br.GetBits(kDistExtra[dSym]));
            if (br.error) return false;
            if (std::size_t(back) > op) return false;
            if (op + std::size_t(len) > expectedSize) return false;

            uint8_t* dst = out.data() + op;
            const uint8_t* src = dst - back;
            if (back >= len) {
                std::memcpy(dst, src, std::size_t(len));
            } else if (back == 1) {
                std::memset(dst, *src, std::size_t(len));
            } else {
                
                for (int k = 0; k < len; ++k) dst[k] = src[k];
            }
            op += std::size_t(len);
        }
    }
    out.resize(op);
    return true;
}

bool ZlibInflate(const uint8_t* data, std::size_t size, std::vector<uint8_t>& out,
                 std::size_t expectedSize) {
    if (size < 6) return false;

    const uint8_t cmf = data[0], flg = data[1];
    if ((cmf & 0x0F) != 8) return false;                                 
    if (((uint32_t(cmf) << 8) | flg) % 31 != 0) return false;            
    if (flg & 0x20) return false;                                        

    
    
    
    return InflateRaw(data + 2, size - 6, out, expectedSize);
}



int Paeth(int a, int b, int c) {
    
    
    
    
    
    const int pbc = b - c;
    const int pac = a - c;
    const int pa = pbc < 0 ? -pbc : pbc;
    const int pb = pac < 0 ? -pac : pac;
    const int sum = pbc + pac;
    const int pc = sum < 0 ? -sum : sum;
    const int near = pa <= pb ? a : b;
    const int nearDist = pa <= pb ? pa : pb;
    return nearDist <= pc ? near : c;
}








template <int BPP>
void UnfilterRow(int filter, uint8_t* cur, const uint8_t* in, const uint8_t* prev,
                 std::size_t n) {
    if (filter == 0) {
        std::memcpy(cur, in, n);
        return;
    }
    if (filter == 2) { 
        if (!prev) {
            std::memcpy(cur, in, n);
            return;
        }
        for (std::size_t x = 0; x < n; ++x) cur[x] = uint8_t(in[x] + prev[x]);
        return;
    }

    uint8_t a[BPP] = {}; 
    uint8_t c[BPP] = {}; 
    std::size_t x = 0;

    if (filter == 1 || (filter == 4 && !prev)) {
        
        for (; x + BPP <= n; x += BPP) {
            for (int i = 0; i < BPP; ++i) {
                const uint8_t v = uint8_t(in[x + i] + a[i]);
                cur[x + i] = v;
                a[i] = v;
            }
        }
        for (int i = 0; x + std::size_t(i) < n; ++i) {
            const uint8_t v = uint8_t(in[x + i] + a[i]);
            cur[x + i] = v;
            a[i] = v;
        }
        return;
    }

    if (filter == 3) { 
        if (prev) {
            for (; x + BPP <= n; x += BPP) {
                for (int i = 0; i < BPP; ++i) {
                    const uint8_t b = prev[x + i];
                    const uint8_t v = uint8_t(in[x + i] + ((a[i] + b) >> 1));
                    cur[x + i] = v;
                    a[i] = v;
                }
            }
            for (int i = 0; x + std::size_t(i) < n; ++i) {
                cur[x + i] = uint8_t(in[x + i] + ((a[i] + prev[x + i]) >> 1));
            }
            return;
        }
        
        for (; x + BPP <= n; x += BPP) {
            for (int i = 0; i < BPP; ++i) {
                const uint8_t v = uint8_t(in[x + i] + (a[i] >> 1));
                cur[x + i] = v;
                a[i] = v;
            }
        }
        for (int i = 0; x + std::size_t(i) < n; ++i) {
            cur[x + i] = uint8_t(in[x + i] + (a[i] >> 1));
        }
        return;
    }

    
    for (; x + BPP <= n; x += BPP) {
        for (int i = 0; i < BPP; ++i) {
            const uint8_t b = prev[x + i];
            const uint8_t v = uint8_t(in[x + i] + Paeth(a[i], b, c[i]));
            cur[x + i] = v;
            a[i] = v;
            c[i] = b;
        }
    }
    for (int i = 0; x + std::size_t(i) < n; ++i) {
        const uint8_t b = prev[x + i];
        cur[x + i] = uint8_t(in[x + i] + Paeth(a[i], b, c[i]));
    }
}


void UnfilterRowWide(int filter, uint8_t* cur, const uint8_t* in, const uint8_t* prev,
                     std::size_t n, std::size_t left) {
    if (filter == 0) {
        std::memcpy(cur, in, n);
        return;
    }
    for (std::size_t x = 0; x < n; ++x) {
        const int a = (x >= left) ? cur[x - left] : 0;
        const int b = prev ? prev[x] : 0;
        int v = in[x];
        switch (filter) {
            case 1: v += a; break;
            case 2: v += b; break;
            case 3: {
                const int c = (prev && x >= left) ? prev[x - left] : 0;
                (void)c;
                v += (a + b) >> 1;
                break;
            }
            default: {
                const int c = (prev && x >= left) ? prev[x - left] : 0;
                v += Paeth(a, b, c);
                break;
            }
        }
        cur[x] = uint8_t(v & 0xFF);
    }
}




bool Unfilter(uint8_t* dst, std::size_t dstStride, const uint8_t* src, std::size_t rowBytes,
              std::size_t height, int bpp) {
    for (std::size_t y = 0; y < height; ++y) {
        const int filter = src[0];
        const uint8_t* in = src + 1;
        uint8_t* cur = dst + y * dstStride;
        const uint8_t* prev = (y > 0) ? dst + (y - 1) * dstStride : nullptr;
        if (filter > 4) return false;

        switch (bpp) {
            case 1: UnfilterRow<1>(filter, cur, in, prev, rowBytes); break;
            case 2: UnfilterRow<2>(filter, cur, in, prev, rowBytes); break;
            case 3: UnfilterRow<3>(filter, cur, in, prev, rowBytes); break;
            case 4: UnfilterRow<4>(filter, cur, in, prev, rowBytes); break;
            default: UnfilterRowWide(filter, cur, in, prev, rowBytes, std::size_t(bpp)); break;
        }
        src += rowBytes + 1;
    }
    return true;
}




uint32_t GetSample(const uint8_t* row, std::size_t sampleIndex, int bitDepth) {
    if (bitDepth == 8) return row[sampleIndex];
    if (bitDepth == 16) return (uint32_t(row[sampleIndex * 2]) << 8) | row[sampleIndex * 2 + 1];

    const std::size_t bitPos = sampleIndex * std::size_t(bitDepth);
    const uint8_t byte = row[bitPos >> 3];
    const int shift = 8 - bitDepth - int(bitPos & 7);
    return (uint32_t(byte) >> shift) & ((1u << bitDepth) - 1u);
}

uint8_t ScaleTo8(uint32_t v, int bitDepth) {
    switch (bitDepth) {
        case 1: return v ? 255 : 0;          
        case 2: return uint8_t(v * 85);      
        case 4: return uint8_t(v * 17);      
        case 8: return uint8_t(v);
        case 16: return uint8_t(v >> 8);     
        default: return 0;
    }
}



struct PngHeader {
    uint32_t width = 0;
    uint32_t height = 0;
    int bitDepth = 0;
    int colorType = -1;
    int interlace = 0;

    int channels = 0; 

    std::vector<uint8_t> palette;      
    std::vector<uint8_t> paletteAlpha; 

    
    bool hasColorKey = false;
    uint16_t keyGray = 0;
    uint16_t keyR = 0, keyG = 0, keyB = 0;
};

int ChannelsOfColorType(int colorType) {
    switch (colorType) {
        case 0: return 1; 
        case 2: return 3; 
        case 3: return 1; 
        case 4: return 2; 
        case 6: return 4; 
        default: return 0;
    }
}

bool IsDepthLegal(int colorType, int bitDepth) {
    switch (colorType) {
        case 0: return bitDepth == 1 || bitDepth == 2 || bitDepth == 4 || bitDepth == 8 || bitDepth == 16;
        case 3: return bitDepth == 1 || bitDepth == 2 || bitDepth == 4 || bitDepth == 8;
        case 2:
        case 4:
        case 6: return bitDepth == 8 || bitDepth == 16;
        default: return false;
    }
}



bool ParseChunks(const uint8_t* data, std::size_t size, bool collectIdat, bool verifyCrc,
                 PngHeader& h, std::vector<uint8_t>& idat, std::string& err) {
    static const uint8_t kSignature[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    if (!data || size < 8 || std::memcmp(data, kSignature, 8) != 0) {
        err = "not a PNG file";
        return false;
    }

    bool hasIhdr = false;
    std::size_t pos = 8;

    while (pos + 12 <= size) {
        const uint32_t len = ReadBE32(data + pos);
        if (len > 0x7FFFFFFFu) {
            err = "PNG chunk too large";
            return false;
        }
        if (size - pos - 12 < std::size_t(len)) {
            err = "truncated PNG chunk";
            return false;
        }

        const uint8_t* payload = data + pos + 8;
        char type[5] = {char(data[pos + 4]), char(data[pos + 5]), char(data[pos + 6]),
                        char(data[pos + 7]), 0};

        if (verifyCrc) {
            const uint32_t stored = ReadBE32(data + pos + 8 + len);
            if (Crc32(data + pos + 4, std::size_t(len) + 4) != stored) {
                err = std::string("CRC mismatch in chunk ") + type;
                return false;
            }
        }

        if (std::strcmp(type, "IHDR") == 0) {
            if (len != 13) {
                err = "bad IHDR length";
                return false;
            }
            h.width = ReadBE32(payload);
            h.height = ReadBE32(payload + 4);
            h.bitDepth = payload[8];
            h.colorType = payload[9];
            const int compression = payload[10];
            const int filterMethod = payload[11];
            h.interlace = payload[12];
            if (compression != 0 || filterMethod != 0 || h.interlace > 1) {
                err = "unsupported PNG compression/filter/interlace";
                return false;
            }
            h.channels = ChannelsOfColorType(h.colorType);
            hasIhdr = true;
        } else if (std::strcmp(type, "PLTE") == 0) {
            if (len % 3 != 0 || len == 0 || len > 256 * 3) {
                err = "bad PLTE length";
                return false;
            }
            h.palette.assign(payload, payload + len);
        } else if (std::strcmp(type, "tRNS") == 0) {
            if (h.colorType == 3) {
                if (len > 256) {
                    err = "bad tRNS length";
                    return false;
                }
                h.paletteAlpha.assign(payload, payload + len);
            } else if (h.colorType == 0) {
                if (len < 2) {
                    err = "bad tRNS length";
                    return false;
                }
                h.hasColorKey = true;
                h.keyGray = ReadBE16(payload);
            } else if (h.colorType == 2) {
                if (len < 6) {
                    err = "bad tRNS length";
                    return false;
                }
                h.hasColorKey = true;
                h.keyR = ReadBE16(payload + 0);
                h.keyG = ReadBE16(payload + 2);
                h.keyB = ReadBE16(payload + 4);
            }
            
        } else if (std::strcmp(type, "IDAT") == 0) {
            if (collectIdat && len > 0) idat.insert(idat.end(), payload, payload + len);
        } else if (std::strcmp(type, "IEND") == 0) {
            break;
        } else if (!(type[0] & 0x20)) {
            
            
            err = std::string("unknown critical PNG chunk ") + type;
            return false;
        }

        pos += 12 + std::size_t(len);
    }

    if (!hasIhdr) {
        err = "missing IHDR";
        return false;
    }
    return true;
}



struct PassGrid {
    uint32_t x0, y0, dx, dy;
};

const PassGrid kAdam7[7] = {
    {0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
    {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2},
};

uint32_t PassSpan(uint32_t total, uint32_t start, uint32_t step) {
    return total > start ? (total - start + step - 1) / step : 0;
}



bool EmitPass(const PngHeader& h, const uint8_t* passRaw, std::size_t pw, std::size_t ph,
              const PassGrid& grid, std::vector<uint8_t>& rgba, std::string& err) {
    if (pw == 0 || ph == 0) return true;

    const std::size_t rowBytes = (pw * std::size_t(h.channels) * std::size_t(h.bitDepth) + 7) / 8;
    
    const int bpp = std::max(1, (h.channels * h.bitDepth + 7) / 8);

    
    
    std::unique_ptr<uint8_t[]> lines(new uint8_t[rowBytes * ph]);
    if (!Unfilter(lines.get(), rowBytes, passRaw, rowBytes, ph, bpp)) {
        err = "bad PNG filter type";
        return false;
    }

    const std::size_t imageWidth = h.width;

    
    
    if (h.bitDepth == 8 && h.colorType == 6) {
        for (std::size_t y = 0; y < ph; ++y) {
            const std::size_t oy = grid.y0 + y * grid.dy;
            const uint8_t* srcRow = lines.get() + y * rowBytes;
            if (grid.dx == 1) {
                std::memcpy(&rgba[(oy * imageWidth + grid.x0) * 4], srcRow, pw * 4);
            } else {
                for (std::size_t x = 0; x < pw; ++x) {
                    const std::size_t ox = grid.x0 + x * grid.dx;
                    std::memcpy(&rgba[(oy * imageWidth + ox) * 4], srcRow + x * 4, 4);
                }
            }
        }
        return true;
    }

    
    if (h.bitDepth == 8 && h.colorType == 2) {
        for (std::size_t y = 0; y < ph; ++y) {
            const uint8_t* srcRow = lines.get() + y * rowBytes;
            const std::size_t oy = grid.y0 + y * grid.dy;
            for (std::size_t x = 0; x < pw; ++x) {
                const std::size_t ox = grid.x0 + x * grid.dx;
                uint8_t* dst = &rgba[(oy * imageWidth + ox) * 4];
                dst[0] = srcRow[x * 3 + 0];
                dst[1] = srcRow[x * 3 + 1];
                dst[2] = srcRow[x * 3 + 2];
                dst[3] = (h.hasColorKey && dst[0] == h.keyR && dst[1] == h.keyG &&
                          dst[2] == h.keyB)
                             ? 0
                             : 255;
            }
        }
        return true;
    }

    for (std::size_t y = 0; y < ph; ++y) {
        const uint8_t* src = lines.get() + y * rowBytes;
        const std::size_t oy = grid.y0 + y * grid.dy;

        for (std::size_t x = 0; x < pw; ++x) {
            const std::size_t ox = grid.x0 + x * grid.dx;
            uint8_t* dst = &rgba[(oy * imageWidth + ox) * 4];

            switch (h.colorType) {
                case 0: { 
                    const uint32_t v = GetSample(src, x, h.bitDepth);
                    const uint8_t g = ScaleTo8(v, h.bitDepth);
                    dst[0] = dst[1] = dst[2] = g;
                    dst[3] = (h.hasColorKey && v == h.keyGray) ? 0 : 255;
                    break;
                }
                case 2: { 
                    const uint32_t r = GetSample(src, x * 3 + 0, h.bitDepth);
                    const uint32_t g = GetSample(src, x * 3 + 1, h.bitDepth);
                    const uint32_t b = GetSample(src, x * 3 + 2, h.bitDepth);
                    dst[0] = ScaleTo8(r, h.bitDepth);
                    dst[1] = ScaleTo8(g, h.bitDepth);
                    dst[2] = ScaleTo8(b, h.bitDepth);
                    const bool key = h.hasColorKey && r == h.keyR && g == h.keyG && b == h.keyB;
                    dst[3] = key ? 0 : 255;
                    break;
                }
                case 3: { 
                    const uint32_t idx = GetSample(src, x, h.bitDepth);
                    if ((idx + 1) * 3 <= h.palette.size()) {
                        dst[0] = h.palette[idx * 3 + 0];
                        dst[1] = h.palette[idx * 3 + 1];
                        dst[2] = h.palette[idx * 3 + 2];
                    } else {
                        
                        dst[0] = dst[1] = dst[2] = 0;
                    }
                    dst[3] = (idx < h.paletteAlpha.size()) ? h.paletteAlpha[idx] : 255;
                    break;
                }
                case 4: { 
                    const uint8_t g = ScaleTo8(GetSample(src, x * 2 + 0, h.bitDepth), h.bitDepth);
                    dst[0] = dst[1] = dst[2] = g;
                    dst[3] = ScaleTo8(GetSample(src, x * 2 + 1, h.bitDepth), h.bitDepth);
                    break;
                }
                default: { 
                    dst[0] = ScaleTo8(GetSample(src, x * 4 + 0, h.bitDepth), h.bitDepth);
                    dst[1] = ScaleTo8(GetSample(src, x * 4 + 1, h.bitDepth), h.bitDepth);
                    dst[2] = ScaleTo8(GetSample(src, x * 4 + 2, h.bitDepth), h.bitDepth);
                    dst[3] = ScaleTo8(GetSample(src, x * 4 + 3, h.bitDepth), h.bitDepth);
                    break;
                }
            }
        }
    }
    return true;
}

} 



bool ProbePng(const uint8_t* data, std::size_t size, ImageInfo& info) {
    PngHeader h;
    std::vector<uint8_t> idat; 
    std::string err;
    if (!ParseChunks(data, size, false, false, h, idat, err)) return false;
    if (h.width == 0 || h.height == 0 || h.channels == 0) return false;

    info.format = ImageFormat::Png;
    info.width = h.width;
    info.height = h.height;
    info.channels = uint32_t(h.channels);
    info.bitDepth = uint32_t(h.bitDepth);
    info.interlaced = h.interlace != 0;
    return true;
}



bool DecodePng(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& err) {
    PngHeader h;
    std::vector<uint8_t> idat;
    if (!ParseChunks(data, size, true, options.verifyCrc, h, idat, err)) return false;

    if (h.width == 0 || h.height == 0) {
        err = "bad PNG dimensions";
        return false;
    }
    if (h.channels == 0 || !IsDepthLegal(h.colorType, h.bitDepth)) {
        err = "bad PNG color type / bit depth";
        return false;
    }
    if (h.colorType == 3 && h.palette.empty()) {
        err = "PNG palette image without PLTE";
        return false;
    }
    
    
    const uint64_t pixels = uint64_t(h.width) * uint64_t(h.height);
    if (options.maxPixels != 0 && pixels > options.maxPixels) {
        err = "image exceeds the pixel limit";
        return false;
    }
    if (pixels > (uint64_t(1) << 30)) {
        err = "image too large";
        return false;
    }
    if (idat.empty()) {
        err = "PNG has no IDAT";
        return false;
    }


    
    uint64_t expectedRaw = 0;
    if (h.interlace == 0) {
        const uint64_t rowBytes = (uint64_t(h.width) * h.channels * h.bitDepth + 7) / 8;
        expectedRaw = (rowBytes + 1) * h.height;
    } else {
        for (const PassGrid& g : kAdam7) {
            const uint64_t pw = PassSpan(h.width, g.x0, g.dx);
            const uint64_t ph = PassSpan(h.height, g.y0, g.dy);
            if (pw == 0 || ph == 0) continue;
            const uint64_t rowBytes = (pw * h.channels * h.bitDepth + 7) / 8;
            expectedRaw += (rowBytes + 1) * ph;
        }
    }
    if (expectedRaw > (uint64_t(2) << 30)) { 
        err = "PNG scanline data too large";
        return false;
    }

    std::vector<uint8_t> raw;
    if (!ZlibInflate(idat.data(), idat.size(), raw, std::size_t(expectedRaw))) {
        err = "PNG inflate failed";
        return false;
    }
    if (raw.size() < expectedRaw) {
        err = "PNG decompressed data too short";
        return false;
    }

    if (!AllocateRgba(out, h.width, h.height, options, err)) return false;

    if (h.interlace == 0) {
        
        
        if (h.bitDepth == 8 && h.colorType == 6) {
            if (!Unfilter(out.pixels.data(), out.stride, raw.data(), std::size_t(h.width) * 4,
                          h.height, 4)) {
                err = "bad PNG filter type";
                return false;
            }
            return true;
        }
        const PassGrid whole = {0, 0, 1, 1};
        if (!EmitPass(h, raw.data(), h.width, h.height, whole, out.pixels, err)) return false;
    } else {
        std::size_t offset = 0;
        for (int p = 0; p < 7; ++p) {
            const PassGrid& g = kAdam7[p];
            const std::size_t pw = PassSpan(h.width, g.x0, g.dx);
            const std::size_t ph = PassSpan(h.height, g.y0, g.dy);
            if (pw == 0 || ph == 0) continue;

            if (!EmitPass(h, raw.data() + offset, pw, ph, g, out.pixels, err)) return false;
            const std::size_t rowBytes = (pw * std::size_t(h.channels) * std::size_t(h.bitDepth) + 7) / 8;
            offset += (rowBytes + 1) * ph;
        }
    }

    return true;
}

} 
} 