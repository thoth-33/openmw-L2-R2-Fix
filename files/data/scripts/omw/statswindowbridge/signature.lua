return function()
    local function mirroredLineId(rowId)
        if type(rowId) ~= 'string' then
            return nil
        end
        local _, _, lineId = rowId:find('^swe:[^:]+:(.+)$')
        return lineId
    end

    local function trimText(value)
        return value:gsub('^%s+', ''):gsub('%s+$', '')
    end

    local function normalizeDescriptionForComparison(value)
        if type(value) ~= 'string' then
            return ''
        end
        return string.lower(trimText(value:gsub('#%b{}', ''):gsub('%s+', ' ')))
    end

    local function mergeDescriptionBlocks(primary, secondary)
        primary = type(primary) == 'string' and trimText(primary) or ''
        secondary = type(secondary) == 'string' and trimText(secondary) or ''
        if primary == '' then
            return secondary
        end
        if secondary == '' then
            return primary
        end

        local normalizedPrimary = normalizeDescriptionForComparison(primary)
        local normalizedSecondary = normalizeDescriptionForComparison(secondary)
        if normalizedSecondary:find(normalizedPrimary, 1, true) then
            return secondary
        end
        if normalizedPrimary:find(normalizedSecondary, 1, true) then
            return primary
        end
        return primary .. '\n\n' .. secondary
    end

    local function removeLeadingTooltipHeaders(description, title, subtitle)
        if type(description) ~= 'string' or description == '' then
            return description
        end

        local headers = {}
        for _, header in ipairs({ title, subtitle }) do
            if type(header) == 'string' then
                local normalized = string.lower(trimText(header):gsub('#%b{}', ''))
                if normalized ~= '' then
                    headers[normalized] = true
                end
            end
        end
        if next(headers) == nil then
            return description
        end

        local lines = {}
        for line in (description .. '\n'):gmatch('(.-)\r?\n') do
            table.insert(lines, line)
        end
        while #lines > 0 and trimText(lines[1]) == '' do
            table.remove(lines, 1)
        end
        while #lines > 0 and headers[string.lower(trimText(lines[1]):gsub('#%b{}', ''))] do
            table.remove(lines, 1)
            while #lines > 0 and trimText(lines[1]) == '' do
                table.remove(lines, 1)
            end
        end
        return trimText(table.concat(lines, '\n'))
    end

    local function splitTooltipAtProgress(description, bars)
        if type(description) ~= 'string' or description == '' or type(bars) ~= 'table' then
            return nil, nil
        end

        local expectedValues = {}
        for _, bar in ipairs(bars) do
            local value = tonumber(bar.value)
            local maxValue = tonumber(bar.maxValue)
            if value ~= nil and maxValue ~= nil then
                expectedValues[(tostring(math.floor(value)) .. '/' .. tostring(math.floor(maxValue))):gsub('%s+', '')]
                    = true
            end
        end
        local lines = {}
        for line in (description .. '\n'):gmatch('(.-)\r?\n') do
            table.insert(lines, line)
        end
        for index, line in ipairs(lines) do
            local compactLine = trimText(line):gsub('%s+', '')
            local isKnownProgress = expectedValues[compactLine] == true
            local isFallbackProgress = next(expectedValues) == nil and compactLine:match('^%d+/%d+$') ~= nil
            if isKnownProgress or isFallbackProgress then
                local labelIndex = index - 1
                while labelIndex > 0 and trimText(lines[labelIndex]) == '' do
                    labelIndex = labelIndex - 1
                end
                local before = {}
                for beforeIndex = 1, math.max(0, labelIndex - 1) do
                    table.insert(before, lines[beforeIndex])
                end
                local after = {}
                for afterIndex = index + 1, #lines do
                    table.insert(after, lines[afterIndex])
                end
                return trimText(table.concat(before, '\n')), trimText(table.concat(after, '\n'))
            end
        end
        return nil, nil
    end

    local function removeMirroredSkillFrameworkRows(mirroredRows, skillFrameworkRows)
        if #mirroredRows == 0 or #skillFrameworkRows == 0 then
            return mirroredRows
        end

        local sfIds = {}
        for _, row in ipairs(skillFrameworkRows) do
            if type(row.id) == 'string' then
                sfIds[row.id] = true
            end
        end

        local filtered = {}
        for _, row in ipairs(mirroredRows) do
            local lineId = mirroredLineId(row.id)
            if not (lineId ~= nil and sfIds[lineId]) then
                table.insert(filtered, row)
            end
        end
        return filtered
    end

    local function mergeMirroredSkillFrameworkRows(mirroredRows, skillFrameworkRows)
        if #mirroredRows == 0 or #skillFrameworkRows == 0 then
            return mirroredRows
        end

        local byId = {}
        for _, row in ipairs(skillFrameworkRows) do
            if type(row.id) == 'string' then
                byId[row.id] = row
            end
        end

        local remaining = {}
        for _, mirrored in ipairs(mirroredRows) do
            local lineId = mirroredLineId(mirrored.id)
            -- Display names are localized and not unique. Only a stable Skill
            -- Framework id is strong enough evidence to consume a mirrored row.
            local direct = lineId ~= nil and byId[lineId] or nil
            if direct == nil then
                table.insert(remaining, mirrored)
            else
                -- Skill Framework owns the live level and progression state. SWE
                -- owns the richer presentation payload it built for that same row.
                local directDescription = type(direct.description) == 'string' and direct.description or ''
                local mirroredDescription = type(mirrored.description) == 'string' and mirrored.description or ''
                if mirroredDescription ~= '' then
                    local mirroredMain, mirroredPost
                        = splitTooltipAtProgress(mirroredDescription, mirrored.tooltipProgressBars)
                    if mirroredMain ~= nil then
                        -- Skill Framework's record description is the canonical
                        -- skill text. SWE may append extra body blocks, but its
                        -- UI tree can omit a block while being flattened.
                        direct.description = mergeDescriptionBlocks(directDescription, mirroredMain)
                        if mirroredPost ~= '' then
                            direct.description = direct.description .. '\n\n[[omw:post-progress]]\n' .. mirroredPost
                        end
                    elseif directDescription ~= '' and directDescription ~= mirroredDescription then
                        direct.description = directDescription .. '\n\n[[omw:post-progress]]\n' .. mirroredDescription
                    else
                        direct.description = mirroredDescription
                    end
                end
                for _, key in ipairs({
                    'tooltipTitle', 'tooltipSubtitle', 'icon', 'iconBackground', 'iconColor', 'iconBackgroundColor',
                    'labelColor',
                }) do
                    if mirrored[key] ~= nil and mirrored[key] ~= '' then
                        direct[key] = mirrored[key]
                    end
                end
                if type(mirrored.tooltipProgressBars) == 'table' and #mirrored.tooltipProgressBars > 0 then
                    direct.tooltipProgressBars = mirrored.tooltipProgressBars
                end
            end
        end
        return remaining
    end

    local function buildSignature(rows)
        local out = {}
        for index, row in ipairs(rows) do
            local barsSignature = ''
            if type(row.tooltipProgressBars) == 'table' and #row.tooltipProgressBars > 0 then
                local parts = {}
                for _, bar in ipairs(row.tooltipProgressBars) do
                    table.insert(parts, table.concat({
                        tostring(bar.value or ''),
                        tostring(bar.maxValue or ''),
                        tostring(bar.label or ''),
                    }, ':'))
                end
                barsSignature = table.concat(parts, ';')
            end
            out[index] = table.concat({
                tostring(row.id or ''),
                tostring(row.name or ''),
                tostring(row.tooltipTitle or ''),
                tostring(row.tooltipSubtitle or ''),
                tostring(row.attribute or ''),
                tostring(row.subsection or ''),
                tostring(row.sectionId or ''),
                tostring(row.sectionHeader or ''),
                tostring(row.labelColor or ''),
                tostring(row.pane or ''),
                tostring(row.placement or ''),
                tostring(row.order or ''),
                tostring(row.indent or ''),
                tostring(row.displayValue or ''),
                tostring(row.base or ''),
                tostring(row.modified or ''),
                tostring(row.progress or ''),
                tostring(row.maxLevel or ''),
                tostring(row.showProgress or ''),
                tostring(row.visible or ''),
                tostring(row.progressBarSkin or ''),
                tostring(row.progressBarColor or ''),
                tostring(row.progressBarTexture or ''),
                tostring(row.progressBarOverlay or ''),
                tostring(row.progressBarOverlayAlpha or ''),
                (function()
                    local arrow = row.progressBarArrow
                    if type(arrow) ~= 'table' then
                        return ''
                    end
                    return table.concat({
                        tostring(arrow.texture or ''),
                        tostring(arrow.color or ''),
                        tostring(arrow.alpha or ''),
                        tostring(arrow.sizeX or ''),
                        tostring(arrow.sizeY or ''),
                        tostring(arrow.positionX or ''),
                        tostring(arrow.positionY or ''),
                        tostring(arrow.anchorX or ''),
                        tostring(arrow.anchorY or ''),
                    }, ':')
                end)(),
                type(row.progressBarMarkers) == 'table' and table.concat(row.progressBarMarkers, ',') or '',
                (function()
                    if type(row.progressBarBottomOverlays) ~= 'table' then
                        return ''
                    end
                    local parts = {}
                    for _, overlay in ipairs(row.progressBarBottomOverlays) do
                        if type(overlay) == 'table' then
                            table.insert(parts, table.concat({
                                tostring(overlay.width or ''),
                                tostring(overlay.height or ''),
                                tostring(overlay.positionX or ''),
                                tostring(overlay.anchorX or ''),
                                tostring(overlay.color or ''),
                                tostring(overlay.texture or ''),
                                tostring(overlay.alpha or ''),
                            }, ':'))
                        end
                    end
                    return table.concat(parts, ';')
                end)(),
                tostring(row.icon or ''),
                tostring(row.iconBackground or ''),
                tostring(row.iconColor or ''),
                tostring(row.iconBackgroundColor or ''),
                tostring(row.description or ''),
                barsSignature,
            }, '|')
        end
        return table.concat(out, '\n')
    end

    return {
        buildSignature = buildSignature,
        mergeMirroredSkillFrameworkRows = mergeMirroredSkillFrameworkRows,
        removeMirroredSkillFrameworkRows = removeMirroredSkillFrameworkRows,
    }
end
