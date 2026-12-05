-- Auto-incrementing branch version suffix (e.g. "-BOM-branch-0.1") appended
-- after the upstream CROSSDESK_VERSION (e.g. "1.7.7-BOM-branch-0.1").
rule("crossdesk.branch_version")
    after_load(function(target)
        target:add("includedirs", path.join(target:autogendir(), "branch_version"))
    end)

    before_build(function(target)
        import("core.project.config")
        import("core.cache.memcache")
        local root = os.getenv("CROSSDESK_SOURCE_DIR") or os.projectdir()
        local base_version = config.get("CROSSDESK_VERSION") or "0.0.0"
        local auto_inc = config.get("CROSSDESK_AUTO_INCREMENT_BRANCH") ~= false

        local cache = memcache.cache("crossdesk.branch_version")
        local full_version = cache:get("full_version")
        local suffix = cache:get("suffix") or ""
        if not full_version or full_version == "" then
            local branch_file = path.join(root, "BRANCH_VERSION")
            if os.isfile(branch_file) then
                suffix = (io.readfile(branch_file) or ""):trim()
            end
            if suffix ~= "" and auto_inc and os.getenv("CROSSDESK_NO_BRANCH_BUMP") ~= "1" then
                local prefix, major, minor = suffix:match("^(.*%-)(%d+)%.(%d+)$")
                if prefix and major and minor then
                    local next_minor = tonumber(minor) + 1
                    suffix = prefix .. major .. "." .. tostring(next_minor)
                    io.writefile(branch_file, suffix .. "\n")
                    cprint("${bright}[crossdesk]${clear} auto-incremented branch version -> %s%s", base_version, suffix)
                end
            end
            full_version = base_version
            if suffix ~= "" and not full_version:endswith(suffix) then
                local tag_prefix = suffix:match("^(%-.-%-)(%d+%.%d+)$")
                if tag_prefix then
                    local pos = full_version:find(tag_prefix, 1, true)
                    if pos then
                        full_version = full_version:sub(1, pos - 1)
                    end
                end
                full_version = full_version .. suffix
            end
            cache:set("full_version", full_version)
            cache:set("suffix", suffix)
        end

        local output = [[/*
 * Generated at build time by branch_version.lua. Do not edit.
 */
#ifndef _BRANCH_VERSION_GENERATED_H_
#define _BRANCH_VERSION_GENERATED_H_

#ifdef CROSSDESK_VERSION
#undef CROSSDESK_VERSION
#endif
#define CROSSDESK_VERSION "]] .. full_version .. [["
#define CROSSDESK_BRANCH_VERSION "]] .. suffix .. [["

#endif
]]
        local destination = path.join(target:autogendir(), "branch_version", "branch_version_generated.h")
        if not os.isfile(destination) or io.readfile(destination) ~= output then
            os.mkdir(path.directory(destination))
            io.writefile(destination, output)
            import("core.project.project")
            for _, consumer in pairs(project.targets()) do
                if consumer:kind() ~= "object" and consumer:kind() ~= "phony" then
                    for _, dependency in ipairs(consumer:orderdeps()) do
                        if dependency:name() == target:name() then
                            os.tryrm(consumer:dependfile())
                            break
                        end
                    end
                end
            end
        end
    end)
rule_end()
