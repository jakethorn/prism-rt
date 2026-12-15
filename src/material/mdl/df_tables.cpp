// BSDF data tables of the native texture runtime: validated copies of the
// compiler's tables, shared between programs with identical contents.

#include "texture_runtime.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace mdl {
namespace {
bool CheckedMultiply(size_t a,size_t b,size_t* result)
{
    if(a && b>std::numeric_limits<size_t>::max()/a)return false;
    *result=a*b;return true;
}

uint64_t HashFloats(const float* values,size_t count)
{
    uint64_t hash=1469598103934665603ull;
    auto bytes=reinterpret_cast<const unsigned char*>(values);
    for(size_t i=0;i<count*sizeof(float);++i){hash^=bytes[i];hash*=1099511628211ull;}
    return hash;
}

}

std::shared_ptr<const NativeTextureRuntime::DfData> NativeTextureRuntime::CopyDfData(
    mi::neuraylib::Df_data_kind kind,mi::Size width,mi::Size height,mi::Size depth,
    const char* pixelType,const float* data,std::string* error)
{
    auto fail=[&](std::string message)->std::shared_ptr<const DfData>{
        if(error)*error=std::move(message);return {};
    };
    // MDL SDK 2025.0.3 can classify compiler-injected MaterialX microflake
    // sheen tables as DFK_INVALID while still providing a complete shape-5
    // payload. The callback ABI treats these resources as generic 3D textures,
    // so capability is determined by the concrete layout validated below.
    if(!width||!height||!depth||!data||!pixelType)
        return fail("empty BSDF data table");
    size_t components=0;
    if(std::strcmp(pixelType,"Float32")==0)components=1;
    else if(std::strcmp(pixelType,"Float32<3>")==0)components=3;
    else return fail("unsupported BSDF data pixel type: "+std::string(pixelType));
    if(width>size_t(std::numeric_limits<int>::max()) ||
       height>size_t(std::numeric_limits<int>::max()) ||
       depth>size_t(std::numeric_limits<int>::max()))
        return fail("BSDF data extent exceeds native callback limits");
    size_t texels=0,count=0;
    if(!CheckedMultiply(size_t(width),size_t(height),&texels) ||
       !CheckedMultiply(texels,size_t(depth),&texels) ||
       !CheckedMultiply(texels,components,&count) ||
       count>std::vector<float>().max_size())
        return fail("BSDF data extent overflows address space");
    const uint64_t digest=HashFloats(data,count);
    std::ostringstream keyBuilder;
    keyBuilder<<unsigned(kind)<<':'<<width<<':'<<height<<':'<<depth<<':'
              <<pixelType<<':'<<std::hex<<digest;
    const std::string key=keyBuilder.str();
    static std::mutex mutex;
    static std::unordered_map<std::string,std::weak_ptr<const DfData>> tables;
    std::lock_guard lock(mutex);
    if(auto found=tables.find(key);found!=tables.end())
        if(auto existing=found->second.lock())
            if(existing->values.size()==count &&
               std::equal(existing->values.begin(),existing->values.end(),data))return existing;
    auto copied=std::make_shared<DfData>();
    copied->kind=kind;copied->width=size_t(width);copied->height=size_t(height);
    copied->depth=size_t(depth);copied->components=components;copied->pixelType=pixelType;
    copied->values.assign(data,data+count);
    tables[key]=copied;
    return copied;
}

std::shared_ptr<NativeTextureRuntime> NativeTextureRuntime::CreateDfDataForTesting(
    mi::neuraylib::Df_data_kind kind,mi::Size width,mi::Size height,mi::Size depth,
    const char* pixelType,const float* data)
{
    std::string error;
    auto table=CopyDfData(kind,width,height,depth,pixelType,data,&error);
    if(!table)return {};
    auto result=std::shared_ptr<NativeTextureRuntime>(new NativeTextureRuntime);
    result->m_textures.resize(2);result->m_textures[1].dfData=std::move(table);
    return result;
}
} // namespace mdl
