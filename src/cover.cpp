#include "cover.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <png.h>
#include <turbojpeg.h>
#include <webp/decode.h>

namespace cover {
namespace {
bool jpeg(const Pixels &src,Pixels &pixels,int &w,int &h) {
    auto handle=tjInitDecompress();
    if (!handle) return false;
    int sub=0,color=0;
    bool ok=false;
    if (!tjDecompressHeader3(handle,src.data(),src.size(),&w,&h,&sub,&color) &&
        w>0 && h>0 && w<=4096 && h<=4096) {
        int factor=1;
        while (factor<8 && std::min(w,h)>=size*factor*2) factor*=2;
        w=(w+factor-1)/factor;
        h=(h+factor-1)/factor;
        if (w*h<=2048*2048) {
            pixels.resize(w*h*4);
            ok=tjDecompress2(handle,src.data(),src.size(),pixels.data(),w,w*4,h,TJPF_RGBA,
                             TJFLAG_FASTDCT|TJFLAG_FASTUPSAMPLE)==0;
        }
    }
    tjDestroy(handle);
    return ok;
}

bool png(const Pixels &src,Pixels &pixels,int &w,int &h) {
    png_image im{};
    im.version=PNG_IMAGE_VERSION;
    bool ok=false;
    if (png_image_begin_read_from_memory(&im,src.data(),src.size()) &&
        im.width && im.height && im.width<=2048 && im.height<=2048) {
        im.format=PNG_FORMAT_RGBA;
        w=im.width; h=im.height;
        pixels.resize(PNG_IMAGE_SIZE(im));
        ok=png_image_finish_read(&im,nullptr,pixels.data(),0,nullptr)!=0;
    }
    png_image_free(&im);
    return ok;
}
bool webp(const Pixels &src,Pixels &pixels,int &w,int &h) {
    WebPDecoderConfig config{};
    if (!WebPInitDecoderConfig(&config) || !WebPGetInfo(src.data(),src.size(),&w,&h) ||
        w<=0 || h<=0 || w>4096 || h>4096) return false;
    int side=std::min(w,h);
    config.options.use_cropping=1;
    config.options.crop_left=(w-side)/2;
    config.options.crop_top=(h-side)/2;
    config.options.crop_width=config.options.crop_height=side;
    config.options.use_scaling=1;
    config.options.scaled_width=config.options.scaled_height=size;
    pixels.resize(size*size*4);
    config.output.colorspace=MODE_RGBA;
    config.output.is_external_memory=1;
    config.output.u.RGBA.rgba=pixels.data();
    config.output.u.RGBA.stride=size*4;
    config.output.u.RGBA.size=pixels.size();
    w=h=size;
    bool ok=WebPDecode(src.data(),src.size(),&config)==VP8_STATUS_OK;
    WebPFreeDecBuffer(&config.output);
    return ok;
}
} // namespace

bool decode(const Pixels &src,Pixels &thumb) {
    thumb.clear();
    if (src.size()<16 || src.size()>2*1024*1024) return false;
    int w=0,h=0;
    Pixels pixels;
    bool ok=false;
    if (src[0]==0xff && src[1]==0xd8) ok=jpeg(src,pixels,w,h);
    else if (!png_sig_cmp(src.data(),0,8)) ok=png(src,pixels,w,h);
    else if (!std::memcmp(src.data()+8,"WEBP",4)) ok=webp(src,pixels,w,h);
    if (!ok) return false;
    const int side=std::min(w,h);
    thumb.resize(size*size*4);
    // Recadrage carré et masque des coins, sans stocker l'image originale.
    for (int y=0;y<size;++y) for (int x=0;x<size;++x) {
        int u=(w-side)/2+(2*x+1)*side/(2*size);
        int v=(h-side)/2+(2*y+1)*side/(2*size);
        auto *dest=thumb.data()+4*(y*size+x);
        std::memcpy(dest,pixels.data()+4*(v*w+u),4);
        float dx=std::max(0.f,12.5f-std::min(x,size-1-x));
        float dy=std::max(0.f,12.5f-std::min(y,size-1-y));
        if (dx>0 && dy>0) dest[3]*=std::clamp(13.5f-std::sqrt(dx*dx+dy*dy),0.f,1.f);
    }
    return true;
}
} // namespace cover
