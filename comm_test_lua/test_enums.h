#pragma once

//enums used by parent_class_ifc methods, found by intergen through the include in parent.hpp

namespace a {
namespace b {

/// @brief Scoped enum with implicit and computed values
enum class ETestEnum : int
{
    First = 1,                          //< first value
    Second,                             //< implicit value
    Third = Second * 2,                 //< expression referencing an earlier value
    Negative = -(1 << 2),
    _Count                              //< internal, not exposed to scripts
};

} //namespace b

///Unscoped flags enum, referenced in parent.hpp with a qualified name
enum ETestFlags
{
    TF_NONE = 0,
    TF_A = 1 << 0,
    TF_B = 1 << 1,
    TF_C = 1 << 2,
    TF_AB = TF_A | TF_B,
};

} //namespace a
