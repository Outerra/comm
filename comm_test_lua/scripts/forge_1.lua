-- userdata that isn't a pointer holder (here a file handle) must be rejected
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    local fake = { __dispatcher_cptr = io.stdout };
    return self.return_some_value_parent(fake);
end
