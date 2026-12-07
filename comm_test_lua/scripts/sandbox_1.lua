-- interface method tables are shared by all contexts and must be read-only
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    local shared = parent_class_ifc.__index;
    shared.return_some_value_parent = function() return -1 end;
    return 0;
end
