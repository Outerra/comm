#pragma once
#include <intergen/ifc.h>
#include <comm/ref_i.h>
#include <comm/function.h>

//ifc{
#include "compound.h"
#include "test_enums.h"
#include "test_vectors.h"
#include "ifc/data_ifc.h"
//}ifc

namespace a
{
namespace b
{

namespace c
{
namespace d
{
struct data;
}; // end of namespace d
}; // end of namespace c

class parent_class : public coid::ref_intrusive_base
{
public: // interfaces only
    ifc_class_var(a::b::parent_class_ifc, "ifc", _client);

    ifc_fnx(ifc_struct = a::b::c::d::data_ifc) a::b::c::d::data* get_data();
    ifc_fnx(ifc_struct = a::b::c::d::data_ifc) a::b::c::d::data* get_data_w_params(int v0, int v1, int v2);

    ifc_fn static iref<parent_class> get_default();
    ifc_fn static iref<parent_class> get_value(int value);
    ifc_fn static iref<parent_class> _get(void* ptr);
    ifc_fn static parent_class* _create_dummy();
    ifc_fn int return_some_value_parent();
    ifc_fn void return_some_value_parent_multiret_0(ifc_out int& out_arg0);
    ifc_fn int return_some_value_parent_multiret_1(ifc_out int& out_arg1);
    ifc_fn int return_some_value_parent_multiret_2(ifc_out int& out_arg1, ifc_out int& out_arg2);
    ifc_fn int enumerate_values(int count, const coid::callback<void(int, const coid::token&)>& fn);
    ifc_fn int accumulate_values(int count, const coid::callback<int(int acc, int v)>& fn);
    ifc_fn int enum_value(ETestEnum v) { return int(v); }
    ifc_fn int flags_value(a::ETestFlags f) { return int(f); }
    ifc_fn float3 vec3_scale(const float3& v, float s) { return v * s; }
    ifc_fn ::c::vec_holder vec_holder_move(const ::c::vec_holder& h, const float3& d) {
        ::c::vec_holder r = h;
        r.pos += d;
        r.id++;
        for (float3& p : r.path)
            p += d;
        return r;
    }


    ifc_event void some_event_default() ifc_default_body(return;);
    ifc_event void some_event();

    ifc_event int some_event_int_default() ifc_default_body(return 0;);
    ifc_event int some_event_int();
    ifc_event void some_event_int_retvoid_out1(ifc_inout int &out_arg1);
    ifc_event void some_event_int_retvoid_out2(ifc_inout int &out_arg1, ifc_inout int &out_arg2);
    ifc_event int some_event_int_out1(ifc_inout int &out_arg1);
    ifc_event int some_event_int_out2(ifc_inout int &out_arg1, ifc_inout int &out_arg2);

    ifc_event float some_event_float_default() ifc_default_body(return 0.0f;);
    ifc_event float some_event_float();
    ifc_event void some_event_float_retvoid_out1(ifc_inout float& out_arg1);
    ifc_event void some_event_float_retvoid_out2(ifc_inout float& out_arg1, ifc_inout float& out_arg2);
    ifc_event float some_event_float_out1(ifc_inout float& out_arg1);
    ifc_event float some_event_float_out2(ifc_inout float& out_arg1, ifc_inout float& out_arg2);

    ifc_event bool some_event_bool_default() ifc_default_body(return true;);
    ifc_event bool some_event_bool();
    ifc_event void some_event_bool_retvoid_out1(ifc_inout bool& out_arg1);
    ifc_event void some_event_bool_retvoid_out2(ifc_inout bool& out_arg1, ifc_inout bool& out_arg2);
    ifc_event bool some_event_bool_out1(ifc_inout bool& out_arg1);
    ifc_event bool some_event_bool_out2(ifc_inout bool& out_arg1, ifc_inout bool& out_arg2);

    ifc_event coid::charstr some_event_string_default() ifc_default_body(return "default string";);
    ifc_event coid::charstr some_event_string();
    ifc_event void some_event_string_retvoid_out1(ifc_inout coid::charstr& out_arg1);
    ifc_event void some_event_string_retvoid_out2(ifc_inout coid::charstr& out_arg1, ifc_inout coid::charstr& out_arg2);
    ifc_event coid::charstr some_event_string_out1(ifc_inout coid::charstr& out_arg1);
    ifc_event coid::charstr some_event_string_out2(ifc_inout coid::charstr& out_arg1, ifc_inout coid::charstr& out_arg2);

    ifc_event coid::dynarray<int> some_event_int_arr_default() ifc_default_body(return coid::dynarray<int>(););
    ifc_event coid::dynarray<int> some_event_int_arr();
    ifc_event void some_event_int_arr_retvoid_out1(ifc_inout coid::dynarray<int>& out_arg1);
    ifc_event void some_event_int_arr_retvoid_out2(ifc_inout coid::dynarray<int>& out_arg1, ifc_inout coid::dynarray<int>& out_arg2);
    ifc_event coid::dynarray<int> some_event_int_arr_out1(ifc_inout coid::dynarray<int>& out_arg1);
    ifc_event coid::dynarray<int> some_event_int_arr_out2(ifc_inout coid::dynarray<int>& out_arg1, ifc_inout coid::dynarray<int>& out_arg2);

    ifc_event ::c::d::compound some_event_compound_default() ifc_default_body(return ::c::d::compound(););
    ifc_event ::c::d::compound some_event_compound();
    ifc_event void some_event_compound_retvoid_out1(ifc_inout ::c::d::compound&out_arg1);
    ifc_event void some_event_compound_retvoid_out2(ifc_inout ::c::d::compound&out_arg1, ifc_inout ::c::d::compound&out_arg2);
    ifc_event ::c::d::compound some_event_compound_out1(ifc_inout ::c::d::compound& out_arg1);
    ifc_event ::c::d::compound some_event_compound_out2(ifc_inout ::c::d::compound&out_arg1, ifc_inout ::c::d::compound&out_arg2);

    ifc_event coid::versionid some_event_versionid_in_out(coid::versionid in_arg1);

public: // methods only
    explicit parent_class(int some_value, int some_ohter_value, int some_another_value);
    static iref<parent_class> get_instance();
protected: //members only
    static inline iref<parent_class> _instance = nullptr;
    int _some_value;
    int _some_ohter_value;
    int _some_another_value;
};

}; // end of namespace b

}; // end of namespace a