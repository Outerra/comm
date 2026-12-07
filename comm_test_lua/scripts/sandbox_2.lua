-- rawset must not bypass the read-only proxy of shared method tables
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    rawset(parent_class_ifc.__index, "return_some_value_parent", function() return -1 end);
    return 0;
end
