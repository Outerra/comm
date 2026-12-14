-- glm float3 arguments, return values, struct members and array elements:
-- Luau vectors with comm_test_luau (tables accepted), tables with LuaJIT
implements_as("a.b.parent_class_ifc", "parent_class_ifc");

local function check(v, x, y, z, what)
    if v.x ~= x or v.y ~= y or v.z ~= z then
        error(what .. ": " .. tostring(v.x) .. ", " .. tostring(v.y) .. ", " .. tostring(v.z))
    end
end

function parent_class_ifc:some_event_int()
    local luau = typeof ~= nil

    -- tables are accepted on both backends
    local v = self:vec3_scale({x = 1, y = 2, z = 3}, 2)
    check(v, 2, 4, 6, "scale table")

    local h = self:vec_holder_move(
        {pos = {x = 1, y = 1, z = 1}, id = 4, path = {{x = 0, y = 0, z = 0}, {x = 1, y = 2, z = 3}}},
        {x = 1, y = 0, z = 0})
    check(h.pos, 2, 1, 1, "holder pos")
    check(h.path[1], 1, 0, 0, "holder path 1")
    check(h.path[2], 2, 2, 3, "holder path 2")
    if h.id ~= 5 then error("holder id " .. tostring(h.id)) end

    if luau then
        if typeof(v) ~= "vector" then error("float3 returned as " .. typeof(v)) end
        if typeof(h.pos) ~= "vector" then error("float3 member returned as " .. typeof(h.pos)) end
        if typeof(h.path[2]) ~= "vector" then error("float3 element returned as " .. typeof(h.path[2])) end

        -- vector arguments, vector arithmetic on results
        local w = self:vec3_scale(vector.create(1, 2, 3) + v, 0.5)
        if w ~= vector.create(1.5, 3, 4.5) then error("vector arg: " .. tostring(w)) end

        -- the returned struct (vector members) passed back
        local h2 = self:vec_holder_move(h, vector.create(0, 0, 1))
        check(h2.pos, 2, 1, 2, "vector holder pos")
        check(h2.path[2], 2, 2, 4, "vector holder path")

        -- vectors are values: immutable, compared by value
        if pcall(function() v.x = 0 end) then error("vector is mutable") end
        if h2.path[1] ~= vector.create(1, 0, 1) then error("vector compare") end
    end
    return 77
end
