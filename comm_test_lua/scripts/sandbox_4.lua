-- a fresh context is not affected by what sandbox_3 changed
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    if string.upper == nil or table.insert == nil or math == nil or print == nil then return -1 end
    if sandbox_marker ~= nil then return -2 end
    return 77;
end
