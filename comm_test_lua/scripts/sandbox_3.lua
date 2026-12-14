-- changes to libraries and globals stay in this context (checked by sandbox_4)
-- LuaJIT gives each context its own library copies, Luau's libraries are read-only
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    pcall(function() string.upper = nil end);
    pcall(function() table.insert = nil end);
    math = nil;
    sandbox_marker = 1;
    _G.print = nil;
    return 77;
end
