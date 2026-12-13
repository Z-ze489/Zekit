









#include "ZeImageCodec.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace Kit {
namespace detail {
namespace {


const uint8_t kZigzag[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

constexpr int kMaxComponents = 4;





struct JpegBits {
    const uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t pos = 0;
    uint32_t buf = 0;
    int cnt = 0;
    std::size_t markerPos = 0;
    bool atMarker = false;

    void Fill() {
        while (cnt <= 24 && !atMarker) {
            if (pos >= size) {
                atMarker = true;
                markerPos = size;
                return;
            }
            const uint8_t b = data[pos];
            if (b == 0xFF) {
                if (pos + 1 >= size) {
                    atMarker = true;
                    markerPos = size;
                    return;
                }
                const uint8_t b2 = data[pos + 1];
                if (b2 == 0x00) { 
                    pos += 2;
                    buf = (buf << 8) | 0xFFu;
                    cnt += 8;
                } else { 
                    atMarker = true;
                    markerPos = pos;
                    return;
                }
            } else {
                ++pos;
                buf = (buf << 8) | b;
                cnt += 8;
            }
        }
    }

    int GetBit() {
        if (cnt == 0) Fill();
        if (cnt == 0) return 0; 
        --cnt;
        return int((buf >> cnt) & 1u);
    }

    int GetBits(int n) {
        if (n == 0) return 0;
        if (cnt < n) Fill();
        if (cnt < n) { 
            const int got = cnt;
            int v = got ? int(buf & ((1u << got) - 1u)) : 0;
            v <<= (n - got);
            cnt = 0;
            return v;
        }
        cnt -= n;
        return int((buf >> cnt) & ((1u << n) - 1u));
    }

    
    void Restart() {
        buf = 0;
        cnt = 0;
        std::size_t q = atMarker ? markerPos : pos;
        atMarker = false;
        while (q + 1 < size) {
            if (data[q] == 0xFF) {
                const uint8_t m = data[q + 1];
                if (m >= 0xD0 && m <= 0xD7) {
                    pos = q + 2;
                    return;
                }
                if (m != 0x00 && m != 0xFF) { 
                    pos = q;
                    return;
                }
            }
            ++q;
        }
        pos = size;
    }
};



struct HuffTable {
    uint8_t counts[17] = {0};
    std::vector<uint8_t> symbols;
};

int DecodeHuff(JpegBits& br, const HuffTable& t) {
    if (t.symbols.empty()) return -1;
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 16; ++len) {
        code |= br.GetBit();
        const int count = t.counts[len];
        if (code - count < first) {
            const int slot = index + (code - first);
            if (slot < 0 || std::size_t(slot) >= t.symbols.size()) return -1;
            return t.symbols[std::size_t(slot)];
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}


inline int Extend(int v, int n) {
    return (n == 0) ? 0 : ((v < (1 << (n - 1))) ? v - (1 << n) + 1 : v);
}



struct Component {
    int id = 0;
    int h = 1, v = 1;
    int tq = 0;
    int dcTbl = 0, acTbl = 0;
    int pred = 0;

    int blocksPerLine = 0;   
    int blocksPerColumn = 0;
    int blocksWide = 0;      
    int blocksHigh = 0;

    int planeStride = 0;

    std::vector<int16_t> coef;    
    std::vector<uint8_t> plane;   

    int16_t* Block(int bx, int by) {
        return coef.data() + (std::size_t(by) * blocksPerLine + bx) * 64;
    }
};

struct Decoder {
    uint32_t width = 0;
    uint32_t height = 0;
    int precision = 8;
    int progressive = 0;
    int maxH = 1, maxV = 1;
    int componentCount = 0;
    Component comps[kMaxComponents];
    uint16_t quant[4][64] = {};
    bool quantSet[4] = {false, false, false, false};
    HuffTable dcTables[4];
    HuffTable acTables[4];
    int restartInterval = 0;
    int adobeTransform = -1;

    std::size_t mcusX = 0, mcusY = 0;
};



void BuildQuantTable(uint16_t* dst, const uint8_t* src, int precision) {
    for (int i = 0; i < 64; ++i) {
        const uint16_t value = (precision == 0)
                                   ? uint16_t(src[i])
                                   : uint16_t((uint16_t(src[i * 2]) << 8) | src[i * 2 + 1]);
        dst[kZigzag[i]] = value;
    }
}



bool BuildHuffTable(HuffTable& t, const uint8_t* counts16, const uint8_t* symbols) {
    int total = 0;
    t.counts[0] = 0;
    for (int i = 0; i < 16; ++i) {
        t.counts[i + 1] = counts16[i];
        total += counts16[i];
    }
    if (total == 0 || total > 256) return false;
    t.symbols.assign(symbols, symbols + total);
    return true;
}



void DecodeBlockBaseline(JpegBits& br, Decoder& d, Component& c, int16_t* block) {
    std::memset(block, 0, 64 * sizeof(int16_t));

    const int t = DecodeHuff(br, d.dcTables[c.dcTbl]);
    if (t < 0 || t > 15) return;
    const int diff = Extend(br.GetBits(t), t);
    c.pred += diff;
    block[0] = int16_t(c.pred);

    for (int k = 1; k < 64;) {
        const int rs = DecodeHuff(br, d.acTables[c.acTbl]);
        if (rs < 0) return;
        const int s = rs & 15;
        const int r = rs >> 4;
        if (s == 0) {
            if (r != 15) return; 
            k += 16;
            continue;
        }
        k += r;
        if (k > 63) return;
        block[kZigzag[k]] = int16_t(Extend(br.GetBits(s), s));
        ++k;
    }
}

void DecodeBlockProgressive(JpegBits& br, Decoder& d, Component& c, int16_t* block, int ss,
                            int se, int ah, int al, int& eobrun) {
    if (ss == 0) { 
        if (ah == 0) {
            const int t = DecodeHuff(br, d.dcTables[c.dcTbl]);
            if (t < 0 || t > 15) return;
            const int diff = Extend(br.GetBits(t), t);
            c.pred += diff;
            block[0] = int16_t(c.pred * (1 << al));
        } else {
            if (br.GetBit()) block[0] = int16_t(block[0] | (1 << al));
        }
        return;
    }

    const int p1 = 1 << al;

    if (ah == 0) { 
        if (eobrun > 0) {
            --eobrun;
            return;
        }
        for (int k = ss; k <= se; ++k) {
            const int rs = DecodeHuff(br, d.acTables[c.acTbl]);
            if (rs < 0) return;
            const int s = rs & 15;
            const int r = rs >> 4;
            if (s == 0) {
                if (r < 15) {
                    eobrun = (1 << r) - 1;
                    if (r) eobrun += br.GetBits(r);
                    return;
                }
                k += 15; 
                continue;
            }
            k += r;
            if (k > se) return;
            block[kZigzag[k]] = int16_t(Extend(br.GetBits(s), s) * p1);
        }
        return;
    }

    
    int k = ss;
    if (eobrun == 0) {
        for (; k <= se; ++k) {
            const int rs = DecodeHuff(br, d.acTables[c.acTbl]);
            if (rs < 0) return;
            const int s = rs & 15;
            int r = rs >> 4;

            int16_t newCoef = 0;
            if (s == 0) {
                if (r < 15) {
                    eobrun = (1 << r);
                    if (r) eobrun += br.GetBits(r);
                    break;
                }
                
                
            } else {
                if (s != 1) return; 
                newCoef = br.GetBit() ? int16_t(p1) : int16_t(-p1);
            }

            
            while (k <= se) {
                int16_t& coef = block[kZigzag[k]];
                if (coef != 0) {
                    if (br.GetBit() && (std::abs(int(coef)) & p1) == 0) {
                        coef = int16_t(coef + (coef > 0 ? p1 : -p1));
                    }
                } else {
                    if (r == 0) break;
                    --r;
                }
                ++k;
            }
            if (newCoef != 0 && k <= se) block[kZigzag[k]] = newCoef;
        }
    }

    if (eobrun > 0) {
        for (; k <= se; ++k) {
            int16_t& coef = block[kZigzag[k]];
            if (coef != 0) {
                if (br.GetBit() && (std::abs(int(coef)) & p1) == 0) {
                    coef = int16_t(coef + (coef > 0 ? p1 : -p1));
                }
            }
        }
        --eobrun;
    }
}






struct IdctTables {
    float basis[8][8];

    IdctTables() {
        for (int x = 0; x < 8; ++x) {
            for (int u = 0; u < 8; ++u) {
                const float cu = (u == 0) ? 0.70710678f : 1.0f;
                basis[x][u] = 0.5f * cu * std::cos((2 * x + 1) * u * 3.14159265358979f / 16.0f);
            }
        }
    }
};

const IdctTables& Idct() {
    static const IdctTables tables;
    return tables;
}

inline uint8_t Clamp8(float v) {
    const int i = int(v + 128.5f);
    return uint8_t(i < 0 ? 0 : (i > 255 ? 255 : i));
}

void IdctBlock(const int32_t* src, uint8_t* dst, int stride) {
    const IdctTables& t = Idct();
    float tmp[64];

    for (int y = 0; y < 8; ++y) {
        const int32_t* row = src + y * 8;
        const float dc = float(row[0]);
        if (row[1] == 0 && row[2] == 0 && row[3] == 0 && row[4] == 0 && row[5] == 0 &&
            row[6] == 0 && row[7] == 0) {
            const float v = dc * 0.35355339f; 
            for (int x = 0; x < 8; ++x) tmp[y * 8 + x] = v;
            continue;
        }
        for (int x = 0; x < 8; ++x) {
            float sum = 0.0f;
            for (int u = 0; u < 8; ++u) sum += t.basis[x][u] * float(row[u]);
            tmp[y * 8 + x] = sum;
        }
    }

    for (int x = 0; x < 8; ++x) {
        float col[8];
        bool allZero = true;
        for (int v = 0; v < 8; ++v) {
            col[v] = tmp[v * 8 + x];
            if (v > 0 && col[v] != 0.0f) allZero = false;
        }
        if (allZero) {
            const float v0 = col[0] * 0.35355339f;
            for (int y = 0; y < 8; ++y) dst[std::size_t(y) * stride + x] = Clamp8(v0);
            continue;
        }
        for (int y = 0; y < 8; ++y) {
            float sum = 0.0f;
            for (int v = 0; v < 8; ++v) sum += t.basis[y][v] * col[v];
            dst[std::size_t(y) * stride + x] = Clamp8(sum);
        }
    }
}



bool ParseDqt(Decoder& d, const uint8_t* p, std::size_t n) {
    std::size_t pos = 0;
    while (pos < n) {
        const uint8_t pq = p[pos] >> 4;
        const uint8_t tq = p[pos] & 15;
        if (tq > 3) return false;
        ++pos;
        const std::size_t need = (pq ? 128u : 64u);
        if (pos + need > n) return false;
        BuildQuantTable(d.quant[tq], p + pos, pq);
        d.quantSet[tq] = true;
        pos += need;
    }
    return true;
}

bool ParseDht(Decoder& d, const uint8_t* p, std::size_t n) {
    std::size_t pos = 0;
    while (pos + 17 <= n) {
        const uint8_t tc = p[pos] >> 4;
        const uint8_t th = p[pos] & 15;
        if (tc > 1 || th > 3) return false;
        const uint8_t* counts = p + pos + 1;
        int total = 0;
        for (int i = 0; i < 16; ++i) total += counts[i];
        if (total == 0 || total > 256) return false;
        if (pos + 17 + std::size_t(total) > n) return false;

        HuffTable& table = (tc == 0) ? d.dcTables[th] : d.acTables[th];
        if (!BuildHuffTable(table, counts, p + pos + 17)) return false;
        pos += 17 + std::size_t(total);
    }
    return true;
}

bool ParseSof(Decoder& d, const uint8_t* p, std::size_t n) {
    if (n < 6) return false;
    d.precision = p[0];
    d.height = ReadBE16Img(p + 1);
    d.width = ReadBE16Img(p + 3);
    d.componentCount = p[5];
    if (d.precision != 8) return false;
    if (d.width == 0 || d.height == 0) return false;
    if (d.componentCount < 1 || d.componentCount > kMaxComponents) return false;
    if (n < 6 + std::size_t(d.componentCount) * 3) return false;

    d.maxH = d.maxV = 1;
    for (int i = 0; i < d.componentCount; ++i) {
        Component& c = d.comps[i];
        c.id = p[6 + i * 3];
        c.h = p[7 + i * 3] >> 4;
        c.v = p[7 + i * 3] & 15;
        c.tq = p[8 + i * 3];
        if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4) return false;
        if (c.tq > 3) return false;
        d.maxH = std::max(d.maxH, c.h);
        d.maxV = std::max(d.maxV, c.v);
    }
    return true;
}


bool AllocateComponents(Decoder& d, std::string& err) {
    const std::size_t mcusX = (d.width + std::size_t(8 * d.maxH) - 1) / std::size_t(8 * d.maxH);
    const std::size_t mcusY = (d.height + std::size_t(8 * d.maxV) - 1) / std::size_t(8 * d.maxV);
    d.mcusX = mcusX;
    d.mcusY = mcusY;

    for (int i = 0; i < d.componentCount; ++i) {
        Component& c = d.comps[i];
        const uint64_t compW = (uint64_t(d.width) * c.h + d.maxH - 1) / d.maxH;
        const uint64_t compH = (uint64_t(d.height) * c.v + d.maxV - 1) / d.maxV;

        c.blocksWide = int((compW + 7) / 8);
        c.blocksHigh = int((compH + 7) / 8);
        c.blocksPerLine = int(mcusX) * c.h;
        c.blocksPerColumn = int(mcusY) * c.v;
        c.planeStride = c.blocksPerLine * 8;

        const uint64_t blocks = uint64_t(c.blocksPerLine) * uint64_t(c.blocksPerColumn);
        if (blocks * 64 > (uint64_t(1) << 31)) {
            err = "JPEG component too large";
            return false;
        }
        c.coef.assign(std::size_t(blocks) * 64, 0);
    }
    return true;
}



struct ScanComponent {
    int comp = 0;
    int dcTbl = 0;
    int acTbl = 0;
};

bool DecodeScan(Decoder& d, JpegBits& br, const ScanComponent* sc, int ns, int ss, int se,
                int ah, int al) {
    int eobrun = 0;
    int mcuIndex = 0;

    for (int i = 0; i < ns; ++i) {
        d.comps[sc[i].comp].dcTbl = sc[i].dcTbl;
        d.comps[sc[i].comp].acTbl = sc[i].acTbl;
        d.comps[sc[i].comp].pred = 0;
    }

    if (ns == 1) { 
        Component& c = d.comps[sc[0].comp];
        for (int by = 0; by < c.blocksHigh; ++by) {
            for (int bx = 0; bx < c.blocksWide; ++bx) {
                if (d.restartInterval && mcuIndex > 0 && mcuIndex % d.restartInterval == 0) {
                    br.Restart();
                    c.pred = 0;
                    eobrun = 0;
                }
                int16_t* block = c.Block(bx, by);
                if (d.progressive) {
                    DecodeBlockProgressive(br, d, c, block, ss, se, ah, al, eobrun);
                } else {
                    DecodeBlockBaseline(br, d, c, block);
                }
                ++mcuIndex;
            }
        }
        return true;
    }

    for (std::size_t my = 0; my < d.mcusY; ++my) {
        for (std::size_t mx = 0; mx < d.mcusX; ++mx) {
            if (d.restartInterval && mcuIndex > 0 && mcuIndex % d.restartInterval == 0) {
                br.Restart();
                for (int i = 0; i < ns; ++i) d.comps[sc[i].comp].pred = 0;
                eobrun = 0;
            }
            for (int i = 0; i < ns; ++i) {
                Component& c = d.comps[sc[i].comp];
                for (int by = 0; by < c.v; ++by) {
                    for (int bx = 0; bx < c.h; ++bx) {
                        int16_t* block = c.Block(int(mx) * c.h + bx, int(my) * c.v + by);
                        if (d.progressive) {
                            DecodeBlockProgressive(br, d, c, block, ss, se, ah, al, eobrun);
                        } else {
                            DecodeBlockBaseline(br, d, c, block);
                        }
                    }
                }
            }
            ++mcuIndex;
        }
    }
    return true;
}



void Reconstruct(Decoder& d) {
    for (int i = 0; i < d.componentCount; ++i) {
        Component& c = d.comps[i];
        const uint16_t* q = d.quantSet[c.tq] ? d.quant[c.tq] : nullptr;

        c.plane.assign(std::size_t(c.planeStride) * c.blocksPerColumn * 8, 128);

        int32_t dequant[64];
        for (int by = 0; by < c.blocksPerColumn; ++by) {
            for (int bx = 0; bx < c.blocksPerLine; ++bx) {
                const int16_t* block = c.Block(bx, by);
                for (int k = 0; k < 64; ++k) {
                    dequant[k] = q ? int32_t(block[k]) * q[k] : int32_t(block[k]);
                }
                uint8_t* dst = c.plane.data() + std::size_t(by) * 8 * c.planeStride +
                               std::size_t(bx) * 8;
                IdctBlock(dequant, dst, c.planeStride);
            }
        }
    }
}

inline int ClampTo(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }



inline uint8_t ClampU8(int v) { return uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v)); }

} 



bool ProbeJpeg(const uint8_t* data, std::size_t size, ImageInfo& info) {
    if (!data || size < 4 || data[0] != 0xFF || data[1] != 0xD8) return false;

    std::size_t pos = 2;
    while (pos + 4 <= size) {
        if (data[pos] != 0xFF) return false;
        const uint8_t marker = data[pos + 1];
        if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
            pos += 2;
            continue;
        }
        if (marker == 0xD9) break;
        const uint16_t len = ReadBE16Img(data + pos + 2);
        if (len < 2 || pos + 2 + len > size) return false;

        
        const bool isSof = (marker >= 0xC0 && marker <= 0xCF) && marker != 0xC4 &&
                           marker != 0xC8 && marker != 0xCC;
        if (isSof) {
            const uint8_t* p = data + pos + 4;
            if (len < 8) return false;
            const int precision = p[0];
            const uint32_t h = ReadBE16Img(p + 1);
            const uint32_t w = ReadBE16Img(p + 3);
            const int nc = p[5];
            if (w == 0 || h == 0 || nc < 1 || nc > 4) return false;
            if (precision != 8) return false;

            info.format = ImageFormat::Jpeg;
            info.width = w;
            info.height = h;
            info.channels = uint32_t(nc);
            info.bitDepth = uint32_t(precision);
            info.interlaced = false;
            return true;
        }
        pos += 2 + len;
    }
    return false;
}



bool DecodeJpeg(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
                Bitmap& out, std::string& err) {
    if (!data || size < 4 || data[0] != 0xFF || data[1] != 0xD8) {
        err = "not a JPEG file";
        return false;
    }

    Decoder d;
    bool sawSof = false;
    std::size_t pos = 2;

    while (pos + 1 < size) {
        if (data[pos] != 0xFF) { 
            ++pos;
            continue;
        }
        const uint8_t marker = data[pos + 1];
        if (marker == 0xFF) { 
            ++pos;
            continue;
        }
        pos += 2;

        if (marker == 0xD8) continue;                  
        if (marker == 0xD9) break;                     
        if (marker == 0x01) continue;                  
        if (marker >= 0xD0 && marker <= 0xD7) continue; 

        if (pos + 2 > size) break;
        const uint16_t segLen = ReadBE16Img(data + pos);
        if (segLen < 2 || pos + segLen > size) {
            err = "JPEG segment truncated";
            return false;
        }
        const uint8_t* seg = data + pos + 2;
        const std::size_t segSize = std::size_t(segLen) - 2;

        switch (marker) {
            case 0xDB: 
                if (!ParseDqt(d, seg, segSize)) {
                    err = "bad JPEG quantization table";
                    return false;
                }
                break;

            case 0xC4: 
                if (!ParseDht(d, seg, segSize)) {
                    err = "bad JPEG Huffman table";
                    return false;
                }
                break;

            case 0xDD: 
                if (segSize < 2) {
                    err = "bad JPEG restart interval";
                    return false;
                }
                d.restartInterval = ReadBE16Img(seg);
                break;

            case 0xEE: 
                if (segSize >= 12 && std::memcmp(seg, "Adobe", 5) == 0) {
                    d.adobeTransform = seg[11];
                }
                break;

            case 0xC0: 
            case 0xC1: 
            case 0xC2: 
                if (!ParseSof(d, seg, segSize)) {
                    err = "unsupported JPEG frame header (only 8-bit sequential/progressive)";
                    return false;
                }
                d.progressive = (marker == 0xC2) ? 1 : 0;
                sawSof = true;
                
                
                
                if (d.componentCount == 2) {
                    err = "unsupported JPEG with two components";
                    return false;
                }
                if (!AllocateComponents(d, err)) return false;
                break;

            case 0xC3:
            case 0xC5:
            case 0xC6:
            case 0xC7:
            case 0xC9:
            case 0xCA:
            case 0xCB:
            case 0xCD:
            case 0xCE:
            case 0xCF:
                err = "unsupported JPEG process (lossless / hierarchical / arithmetic)";
                return false;

            case 0xDA: { 
                if (!sawSof) {
                    err = "JPEG scan before frame header";
                    return false;
                }
                if (segSize < 1) {
                    err = "bad JPEG scan header";
                    return false;
                }
                const int ns = seg[0];
                if (ns < 1 || ns > 4 || segSize < 1 + std::size_t(ns) * 2 + 3) {
                    err = "bad JPEG scan header";
                    return false;
                }
                ScanComponent sc[4];
                for (int i = 0; i < ns; ++i) {
                    const int id = seg[1 + i * 2];
                    const int tables = seg[2 + i * 2];
                    int found = -1;
                    for (int c = 0; c < d.componentCount; ++c) {
                        if (d.comps[c].id == id) found = c;
                    }
                    if (found < 0) {
                        err = "JPEG scan references an unknown component";
                        return false;
                    }
                    sc[i].comp = found;
                    sc[i].dcTbl = tables >> 4;
                    sc[i].acTbl = tables & 15;
                    if (sc[i].dcTbl > 3 || sc[i].acTbl > 3) { 
                        err = "bad JPEG scan table selector";
                        return false;
                    }
                }
                const uint8_t* tail = seg + 1 + ns * 2;
                const int ss = tail[0];
                const int se = tail[1];
                const int ah = tail[2] >> 4;
                const int al = tail[2] & 15;
                if (se > 63 || ss > se) {
                    err = "bad JPEG spectral selection";
                    return false;
                }

                JpegBits br;
                br.data = data;
                br.size = size;
                br.pos = pos + segLen;

                if (!DecodeScan(d, br, sc, ns, ss, se, ah, al)) {
                    err = "JPEG entropy decode failed";
                    return false;
                }

                
                pos = br.atMarker ? br.markerPos : br.pos;
                continue;
            }

            default:
                break; 
        }

        pos += segLen;
    }

    if (!sawSof) {
        err = "JPEG has no frame header";
        return false;
    }

    
    
    for (int i = 0; i < d.componentCount; ++i) {
        if (!d.quantSet[d.comps[i].tq]) {
            err = "JPEG component has no quantization table";
            return false;
        }
    }

    if (!AllocateRgba(out, d.width, d.height, options, err)) return false;

    Reconstruct(d);

    
    struct Axis {
        std::vector<int> idx0, idx1, w0;
    };
    Axis axesX[kMaxComponents], axesY[kMaxComponents];
    for (int i = 0; i < d.componentCount; ++i) {
        const Component& c = d.comps[i];
        const int srcW = c.planeStride;
        const int srcH = c.blocksPerColumn * 8;

        axesX[i].idx0.resize(d.width);
        axesX[i].idx1.resize(d.width);
        axesX[i].w0.resize(d.width);
        for (uint32_t x = 0; x < d.width; ++x) {
            if (c.h == d.maxH) {
                axesX[i].idx0[x] = axesX[i].idx1[x] = int(x);
                axesX[i].w0[x] = 256;
                continue;
            }
            if (d.maxH >= 3 * c.h) {
                
                
                
                const int i0 = std::min(srcW - 1, int(x) * c.h / d.maxH);
                axesX[i].idx0[x] = axesX[i].idx1[x] = i0;
                axesX[i].w0[x] = 256;
                continue;
            }
            
            
            
            float s = (float(x) + 0.5f) * float(c.h) / float(d.maxH) - 0.5f;
            if (s < 0.0f) s = 0.0f;
            if (s > float(srcW - 1)) s = float(srcW - 1);
            const int i0 = int(std::floor(s));
            const float frac = s - float(i0);
            const int i1 = (i0 + 1 < srcW) ? i0 + 1 : srcW - 1;
            axesX[i].idx0[x] = i0;
            axesX[i].idx1[x] = i1;
            axesX[i].w0[x] = int(frac * 256.0f + 0.5f);
        }

        axesY[i].idx0.resize(d.height);
        axesY[i].idx1.resize(d.height);
        axesY[i].w0.resize(d.height);
        for (uint32_t y = 0; y < d.height; ++y) {
            if (c.v == d.maxV) {
                axesY[i].idx0[y] = axesY[i].idx1[y] = int(y);
                axesY[i].w0[y] = 256;
                continue;
            }
            if (d.maxV >= 3 * c.v) { 
                const int i0 = std::min(srcH - 1, int(y) * c.v / d.maxV);
                axesY[i].idx0[y] = axesY[i].idx1[y] = i0;
                axesY[i].w0[y] = 256;
                continue;
            }
            float s = (float(y) + 0.5f) * float(c.v) / float(d.maxV) - 0.5f;
            if (s < 0.0f) s = 0.0f;
            if (s > float(srcH - 1)) s = float(srcH - 1);
            const int i0 = int(std::floor(s));
            const float frac = s - float(i0);
            const int i1 = (i0 + 1 < srcH) ? i0 + 1 : srcH - 1;
            axesY[i].idx0[y] = i0;
            axesY[i].idx1[y] = i1;
            axesY[i].w0[y] = int(frac * 256.0f + 0.5f);
        }
    }

    const bool ycbcr = (d.componentCount == 3) && (d.adobeTransform != 0);
    
    
    
    
    
    const bool ycck = (d.componentCount == 4) && (d.adobeTransform == 2);

    
    
    
    
    bool scaled[kMaxComponents] = {};
    std::vector<uint8_t> rowBuf[kMaxComponents];
    for (int i = 0; i < d.componentCount; ++i) {
        const Component& c = d.comps[i];
        scaled[i] = (c.h != d.maxH || c.v != d.maxV);
        if (scaled[i]) rowBuf[i].resize(d.width);
    }

    const uint8_t* row[kMaxComponents] = {};

    auto prepareRow = [&](uint32_t y) {
        for (int i = 0; i < d.componentCount; ++i) {
            const Component& c = d.comps[i];
            if (!scaled[i]) {
                row[i] = c.plane.data() + std::size_t(y) * std::size_t(c.planeStride);
                continue;
            }
            const Axis& ax = axesX[i];
            const Axis& ay = axesY[i];
            const int ya = ay.idx0[y], yb = ay.idx1[y], wy = ay.w0[y];
            const uint8_t* ra = c.plane.data() + std::size_t(ya) * std::size_t(c.planeStride);
            const uint8_t* rb = c.plane.data() + std::size_t(yb) * std::size_t(c.planeStride);
            uint8_t* dstRow = rowBuf[i].data();
            for (uint32_t x = 0; x < d.width; ++x) {
                const int xa = ax.idx0[x], xb = ax.idx1[x], wx = ax.w0[x];
                const int top = ra[xa] * (256 - wx) + ra[xb] * wx;
                const int bot = rb[xa] * (256 - wx) + rb[xb] * wx;
                dstRow[x] = uint8_t((top * (256 - wy) + bot * wy) >> 16);
            }
            row[i] = dstRow;
        }
    };

    if (d.componentCount == 1) {
        for (uint32_t y = 0; y < d.height; ++y) {
            prepareRow(y);
            uint8_t* dst = out.pixels.data() + std::size_t(y) * out.stride;
            const uint8_t* g = row[0];
            for (uint32_t x = 0; x < d.width; ++x) {
                uint8_t* p = dst + std::size_t(x) * 4;
                p[0] = p[1] = p[2] = g[x];
                p[3] = 255;
            }
        }
        return true;
    }

    if (d.componentCount == 4) {
        
        
        
        
        
        for (uint32_t y = 0; y < d.height; ++y) {
            prepareRow(y);
            uint8_t* dst = out.pixels.data() + std::size_t(y) * out.stride;
            const uint8_t* c0 = row[0];
            const uint8_t* c1 = row[1];
            const uint8_t* c2 = row[2];
            const uint8_t* ck = row[3];
            for (uint32_t x = 0; x < d.width; ++x) {
                uint8_t* p = dst + std::size_t(x) * 4;
                const int k = ck[x];
                int cy, cm, cmy;
                if (ycck) {
                    const int yv = c0[x];
                    const int cb = c1[x] - 128;
                    const int cr = c2[x] - 128;
                    cy = 255 - ClampU8(yv + ((91881 * cr) >> 16));
                    cm = 255 - ClampU8(yv - ((22554 * cb + 46802 * cr) >> 16));
                    cmy = 255 - ClampU8(yv + ((116130 * cb) >> 16));
                } else {
                    cy = c0[x];
                    cm = c1[x];
                    cmy = c2[x];
                }
                p[0] = uint8_t((cy * k + 127) / 255);
                p[1] = uint8_t((cm * k + 127) / 255);
                p[2] = uint8_t((cmy * k + 127) / 255);
                p[3] = 255;
            }
        }
        return true;
    }

    if (!ycbcr) { 
        for (uint32_t y = 0; y < d.height; ++y) {
            prepareRow(y);
            uint8_t* dst = out.pixels.data() + std::size_t(y) * out.stride;
            const uint8_t* c0 = row[0];
            const uint8_t* c1 = row[1];
            const uint8_t* c2 = row[2];
            for (uint32_t x = 0; x < d.width; ++x) {
                uint8_t* p = dst + std::size_t(x) * 4;
                p[0] = c0[x];
                p[1] = c1[x];
                p[2] = c2[x];
                p[3] = 255;
            }
        }
        return true;
    }

    for (uint32_t y = 0; y < d.height; ++y) {
        prepareRow(y);
        uint8_t* dst = out.pixels.data() + std::size_t(y) * out.stride;
        const uint8_t* cy = row[0];
        const uint8_t* cbRow = row[1];
        const uint8_t* crRow = row[2];
        for (uint32_t x = 0; x < d.width; ++x) {
            uint8_t* p = dst + std::size_t(x) * 4;
            const int yv = cy[x];
            const int cb = cbRow[x] - 128;
            const int cr = crRow[x] - 128;
            p[0] = ClampU8(yv + ((91881 * cr) >> 16));
            p[1] = ClampU8(yv - ((22554 * cb + 46802 * cr) >> 16));
            p[2] = ClampU8(yv + ((116130 * cb) >> 16));
            p[3] = 255;
        }
    }
    return true;
}

} 
} 