-- control: a holder of the same interface still works when copied to another table,
-- so the checks reject only holders of other interfaces or non-holder values
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    local alias = { __dispatcher_cptr = self.__dispatcher_cptr };
    if self.return_some_value_parent(alias) == self:return_some_value_parent() then
        return 77;
    end;
    return -1;
end
