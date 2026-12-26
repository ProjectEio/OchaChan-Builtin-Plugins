#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string_view>

namespace fusion64 {
// Public metadata accessors of this pinned build only. These fields are
// immutable after class publication. In diagnostics check the fast path
// against the exported Win64 function on its first 32 uses per thread.
template<class T> static inline T loadAt(uintptr_t base,size_t offset=0) {
    T value;
    std::memcpy(&value,reinterpret_cast<const void *>(base+offset),sizeof(value));
    return value;
}
constexpr bool scalarField(std::string_view name) {
    return name=="class_get_name" || name=="class_get_namespace" || name=="class_get_type" ||
           name=="class_get_element_class" || name=="class_get_parent" || name=="class_is_valuetype" ||
           name=="class_is_enum" || name=="class_enum_basetype" || name=="field_get_name" || name=="field_get_type" ||
           name=="field_get_offset" || name=="field_get_parent" || name=="field_get_flags" ||
           name=="type_get_type" || name=="method_get_name" || name=="method_is_instance" ||
           name=="type_is_byref" || name=="class_get_flags" || name=="class_get_rank" ||
           name=="class_get_image" || name=="class_get_declaring_type" || name=="class_num_fields" ||
           name=="class_is_generic" || name=="class_is_inflated" || name=="type_get_attrs" ||
           name=="method_get_class" || name=="method_is_generic" || name=="method_is_inflated" ||
           name=="object_get_class";
}
__attribute__((always_inline)) static inline uintptr_t readScalar(std::string_view key,uintptr_t a) {
    if(key=="field_get_name" || key=="class_get_image" || key=="object_get_class")
        return loadAt<uintptr_t>(a);
    if(key=="class_enum_basetype") {
        uintptr_t elem = loadAt<uintptr_t>(a, 0x40);
        return elem == a ? 0 : elem + 0x20;
    }
    if(key=="class_get_flags") return loadAt<uint32_t>(a,0x118);
    if(key=="class_get_rank") return loadAt<uint8_t>(a,0x132);
    if(key=="class_get_declaring_type") return loadAt<uintptr_t>(a,0x50);
    if(key=="class_num_fields") return loadAt<uint16_t>(a,0x124);
    if(key=="class_is_generic") return (loadAt<uint8_t>(a,0x135)>>4)&1;
    if(key=="class_is_inflated") return loadAt<uintptr_t>(a,0x60)!=0;
    if(key=="type_get_attrs") return loadAt<uint16_t>(a,8);
    if(key=="method_get_class") return loadAt<uintptr_t>(a,0x20);
    if(key=="method_is_generic") return loadAt<uint8_t>(a,0x53)&1;
    if(key=="method_is_inflated") return (loadAt<uint8_t>(a,0x53)>>1)&1;
    if(key=="field_get_type") return loadAt<uintptr_t>(a,8);
    if(key=="field_get_parent" || key=="class_get_name") return loadAt<uintptr_t>(a,16);
    if(key=="class_get_namespace" || key=="method_get_name") return loadAt<uintptr_t>(a,24);
    if(key=="class_get_type") return a+0x20;
    if(key=="class_get_element_class") return loadAt<uintptr_t>(a,0x40);
    if(key=="class_get_parent") return loadAt<uintptr_t>(a,0x58);
    if(key=="class_is_valuetype") return loadAt<uint32_t>(a,0x28)>>31;
    if(key=="class_is_enum") return (loadAt<uint8_t>(a,0x135)>>2)&1;
    if(key=="field_get_offset") return uintptr_t(intptr_t(loadAt<int32_t>(a,24)));
    if(key=="field_get_flags") return loadAt<uint16_t>(loadAt<uintptr_t>(a,8),8);
    if(key=="type_get_type") return uint32_t(int32_t(loadAt<int8_t>(a,10)));
    if(key=="type_is_byref") return (loadAt<uint32_t>(a,8)>>29)&1;
    if(key=="method_is_instance") return 1-((loadAt<uint8_t>(a,0x4c)>>4)&1);
    return 0;
}
struct MetadataCache {
    static constexpr size_t kSize = 16384;
    struct Record { uint64_t a,b,c,value; };
    std::unique_ptr<Record[]> slots{new Record[kSize]{}};
    template<class F> uint64_t get(uint64_t a,uint64_t b,uint64_t c,F compute) {
        auto &slot=slots[((a>>4)^(b>>3)^(a>>16)^(b>>13)^(c<<8))&(kSize-1)];
        if(a && slot.a==a && slot.b==b && slot.c==c) return slot.value;
        auto value=compute();
        slot={a,b,c,value};
        return value;
    }
};
struct IterMetadataCache {
    static constexpr size_t kSize = 16384;
    struct Record { uint64_t a, oldIter, nextIter, value; };
    std::unique_ptr<Record[]> slots{new Record[kSize]{}};
    template<class F> uint64_t get(uint64_t a, uint64_t *iterPtr, F compute) {
        const uint64_t old = *iterPtr;
        auto &slot = slots[((a>>4)^(old>>3)^(a>>16)^(old>>13))&(kSize-1)];
        if(a && slot.a==a && slot.oldIter==old) {
            *iterPtr = slot.nextIter;
            return slot.value;
        }
        const uint64_t value = compute();
        const uint64_t next = *iterPtr;
        slot = {a, old, next, value};
        return value;
    }
};
} // namespace fusion64
