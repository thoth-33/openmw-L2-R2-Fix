return function(deps)
    local I = deps.I
    local isTableLike = deps.isTableLike

    local function getStatsWindowProps(record)
        if isTableLike(record.modIntegration) and isTableLike(record.modIntegration.statsWindow) then
            return record.modIntegration.statsWindow
        end
        return record.statsWindowProps
    end

    return function()
        local sf = I.SkillFramework
        if not isTableLike(sf) or type(sf.getSkillRecords) ~= 'function' or type(sf.getSkillStat) ~= 'function' then
            return {}
        end

        local okRecords, records = pcall(sf.getSkillRecords)
        if not okRecords or not isTableLike(records) then
            return {}
        end

        local showSubsections = true
        local okConfig, configPlayer = pcall(require, 'scripts.SkillFramework.config.player')
        if okConfig and isTableLike(configPlayer) and isTableLike(configPlayer.options)
            and configPlayer.options.b_ShowSubsections == false then
            showSubsections = false
        end

        local useSubsections = false
        if showSubsections then
            for _, record in pairs(records) do
                local props = isTableLike(record) and getStatsWindowProps(record) or nil
                if isTableLike(props) and props.subsection ~= nil then
                    useSubsections = true
                    break
                end
            end
        end

        local rows = {}
        for id, record in pairs(records) do
            if type(id) == 'string' and isTableLike(record) and type(record.name) == 'string' and record.name ~= '' then
                local props = getStatsWindowProps(record)
                local visible = true
                if isTableLike(props) and props.visible ~= nil then
                    if type(props.visible) == 'function' then
                        local okVisible, result = pcall(props.visible)
                        visible = (not okVisible) or result ~= false
                    else
                        visible = props.visible ~= false
                    end
                end

                if visible then
                    local okStat, stat = pcall(sf.getSkillStat, id)
                    if okStat and isTableLike(stat) then
                        local icon = ''
                        local iconBackground = ''
                        if isTableLike(record.icon) and type(record.icon.fgr) == 'string' then
                            icon = record.icon.fgr
                        end
                        if isTableLike(record.icon) and type(record.icon.bgr) == 'string' then
                            iconBackground = record.icon.bgr
                        end

                        local subsection
                        if useSubsections and isTableLike(props) and props.subsection ~= nil then
                            subsection = tostring(props.subsection)
                        end

                        local base = tonumber(stat.base) or 0
                        local modified = tonumber(stat.modified) or base
                        table.insert(rows, {
                            id = id,
                            name = record.name,
                            description = type(record.description) == 'string' and record.description or '',
                            icon = icon,
                            iconBackground = iconBackground,
                            attribute = type(record.attribute) == 'string' and record.attribute or '',
                            subsection = subsection,
                            base = math.floor(base),
                            modified = math.floor(modified),
                            progress = tonumber(stat.progress) or 0,
                            maxLevel = math.floor(tonumber(record.maxLevel) or 100),
                            showProgress = true,
                            visible = true,
                        })
                    end
                end
            end
        end

        table.sort(rows, function(a, b)
            if a.name == b.name then
                return a.id < b.id
            end
            return a.name < b.name
        end)

        return rows
    end
end
