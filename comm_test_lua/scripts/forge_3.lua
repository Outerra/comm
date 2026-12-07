-- data_ifc methods must reject the pointer holder of a parent_class_ifc object
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    local data = self:get_data();
    local fake = { __dispatcher_cptr = self.__dispatcher_cptr };
    return data.get_int(fake);
end
