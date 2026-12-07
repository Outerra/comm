-- pointer holder of another interface (data_ifc) must be rejected by parent_class_ifc methods
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    local data = self:get_data();
    local fake = { __dispatcher_cptr = data.__dispatcher_cptr };
    return self.return_some_value_parent(fake);
end
