-- overwriting the holder of a real object with one of another interface must be rejected
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    local data = self:get_data();
    rawset(self, "__dispatcher_cptr", data.__dispatcher_cptr);
    return self:return_some_value_parent();
end
