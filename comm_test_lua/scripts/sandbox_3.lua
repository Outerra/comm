-- changes to libraries and globals stay in this context (checked by sandbox_4)
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    string.upper = nil;
    table.insert = nil;
    math = nil;
    sandbox_marker = 1;
    _G.print = nil;
    return 77;
end
