-- host libraries, loaders and environment access are not reachable from scripts
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

function parent_class_ifc:some_event_int()
    local names = { "io", "os", "package", "debug", "ffi", "jit", "require", "module",
        "dofile", "loadfile", "load", "loadstring", "getfenv", "setfenv",
        "collectgarbage", "gcinfo", "newproxy" };
    for _, name in ipairs(names) do
        if _G[name] ~= nil then error("exposed: " .. name) end
    end
    if string.dump ~= nil then error("exposed: string.dump") end
    if getmetatable("") ~= false then error("string metatable exposed") end
    if getmetatable(_G) ~= false then error("context metatable exposed") end
    if tostring(self.__dispatcher_cptr) ~= "cptr_holder" then error("holder address exposed") end
    -- the usual libraries still work
    local s = string.format("%d", 7) .. math.floor(7.5) .. ("x"):upper() .. bit.band(3, 1);
    local t = {}; table.insert(t, s);
    if t[1] ~= "77X1" then error("libraries broken: " .. tostring(t[1])) end
    return 77;
end
