#pragma once

//glm vector types used by parent_class_ifc methods: Luau vectors with comm_test_luau
// (registered by ot/glm/glm_meta_luau.h), tables with LuaJIT

#include <ot/glm/glm_meta.h>
#include <comm/dynarray.h>

namespace c {

///Struct with a float3 member and an array of float3
struct vec_holder
{
    float3 pos = float3(0);
    int id = 0;
    coid::dynarray<float3> path;

    friend coid::metastream& operator||(coid::metastream& m, vec_holder& v)
    {
        return m.compound_type(v, [&]()
        {
            m.member("pos", v.pos);
            m.member("id", v.id);
            m.member("path", v.path);
        });
    }
};

} //namespace c
