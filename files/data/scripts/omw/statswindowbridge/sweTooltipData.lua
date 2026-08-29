return function(deps)
    local readTableLikeField = deps.readTableLikeField
    local isTableLike = deps.isTableLike
    local flattenTooltipText = deps.flattenTooltipText
    local extractTooltipProgressBars = deps.extractTooltipProgressBars
    local tryColorHex = deps.tryColorHex
    local isTooltipParagraphBreakNode = deps.isTooltipParagraphBreakNode or function(node)
        local nodeName = readTableLikeField(node, 'name')
        local template = readTableLikeField(node, 'template')
        return readTableLikeField(node, '__omw_sw_paragraph_break') == true
            or (type(nodeName) == 'string' and string.lower(nodeName) == 'padding')
            or (type(template) == 'string' and string.find(string.lower(template), 'padding', 1, true) ~= nil)
    end
    local log = deps.log or print
    local warnedTooltipErrors = setmetatable({}, { __mode = 'k' })

    local function resolveTextFromTooltip(tooltipResult)
        if type(tooltipResult) == 'string' then
            return tooltipResult
        end
        if isTableLike(tooltipResult) then
            local text = flattenTooltipText(tooltipResult)
            if text ~= '' then
                return text
            end
        end

        return ''
    end

    local function trimTooltipText(text)
        if type(text) ~= 'string' then
            return ''
        end
        return tostring(text):gsub('^%s+', ''):gsub('%s+$', '')
    end

    local function forEachTooltipChild(node, callback)
        local content = readTableLikeField(node, 'content')
        if not isTableLike(content) then
            return
        end

        local seenKeys = {}
        pcall(function()
            for key, child in ipairs(content) do
                seenKeys[key] = true
                callback(child)
            end
        end)
        pcall(function()
            for key, child in pairs(content) do
                if not seenKeys[key] then
                    callback(child)
                end
            end
        end)
    end

    local function readTooltipNodeText(node)
        local text = readTableLikeField(node, 'text')
        if type(text) == 'string' and text ~= '' then
            return text
        end

        local props = readTableLikeField(node, 'props')
        local propsText = readTableLikeField(props, 'text')
        if type(propsText) == 'string' and propsText ~= '' then
            return propsText
        end

        return nil
    end

    local function readTooltipTexturePath(node)
        local function parsePathFromText(value)
            if type(value) ~= 'string' or value == '' then
                return nil
            end

            local byKey = value:match('path%s*=%s*[\'"]?([%w%._%-%/%\\]+)[\'"]?')
            if type(byKey) == 'string' and byKey ~= '' then
                return byKey
            end

            local lower = string.lower(value)
            local startPos, endPos = lower:find('(textures[%w%._%-%/%\\]+%.[%a%d]+)')
            if startPos == nil then
                startPos, endPos = lower:find('(icons[%w%._%-%/%\\]+%.[%a%d]+)')
            end
            if startPos ~= nil then
                return value:sub(startPos, endPos)
            end

            return nil
        end

        local path = readTableLikeField(node, 'path')
        if type(path) == 'string' and path ~= '' then
            return path
        end

        local props = readTableLikeField(node, 'props')
        local propsPath = readTableLikeField(props, 'path')
        if type(propsPath) == 'string' and propsPath ~= '' then
            return propsPath
        end

        local resource = readTableLikeField(props, 'resource') or readTableLikeField(node, 'resource')
        local resourcePath = readTableLikeField(resource, 'path')
        if type(resourcePath) == 'string' and resourcePath ~= '' then
            return resourcePath
        end

        local parsedPath = parsePathFromText(tostring(resource or ''))
        if type(parsedPath) == 'string' and parsedPath ~= '' then
            return parsedPath
        end

        parsedPath = parsePathFromText(tostring(props or ''))
        if type(parsedPath) == 'string' and parsedPath ~= '' then
            return parsedPath
        end

        parsedPath = parsePathFromText(tostring(node or ''))
        if type(parsedPath) == 'string' and parsedPath ~= '' then
            return parsedPath
        end

        return nil
    end

    local function extractTooltipVisualMeta(node, meta, visited)
        local valueType = type(node)
        if valueType ~= 'table' and valueType ~= 'userdata' then
            return meta
        end
        if visited[node] then
            return meta
        end
        visited[node] = true

        local nodeName = readTableLikeField(node, 'name')
        if type(nodeName) == 'string' then
            local loweredName = string.lower(nodeName)
            local path = readTooltipTexturePath(node)
            local props = readTableLikeField(node, 'props')
            local colorHex = tryColorHex(readTableLikeField(props, 'color'))
            if (loweredName == 'fgr' or loweredName == 'icon') and type(path) == 'string' and path ~= '' then
                meta.icon = meta.icon or path
                meta.iconColor = meta.iconColor or colorHex
            elseif (loweredName == 'bgr' or loweredName == 'background')
                and type(path) == 'string' and path ~= '' then
                meta.iconBackground = meta.iconBackground or path
                meta.iconBackgroundColor = meta.iconBackgroundColor or colorHex
            end
        end

        local content = readTableLikeField(node, 'content')
        if type(content) == 'table' or type(content) == 'userdata' then
            local okIpairs = pcall(function()
                for _, child in ipairs(content) do
                    extractTooltipVisualMeta(child, meta, visited)
                end
            end)
            if not okIpairs then
                pcall(function()
                    for _, child in pairs(content) do
                        extractTooltipVisualMeta(child, meta, visited)
                    end
                end)
            end
        end

        return meta
    end

    local function extractStructuredTooltipMeta(root)
        if not isTableLike(root) then
            return nil
        end

        local data = {
            bodyTexts = {},
        }

        local function visit(node, state, visited)
            if not isTableLike(node) or visited[node] then
                return
            end
            visited[node] = true

            local nodeName = tostring(readTableLikeField(node, 'name') or '')
            local loweredName = string.lower(nodeName)
            local nextState = {
                -- `header` is also used by SWE as a general layout container for
                -- a description block. Only the dedicated title/icon containers
                -- are guaranteed to be tooltip chrome.
                inHeader = state.inHeader or loweredName == 'headerrow' or loweredName == 'titleflex'
                    or loweredName == 'icon',
            }

            local isParagraphBreak = isTooltipParagraphBreakNode(node)
            if isParagraphBreak and not nextState.inHeader and #data.bodyTexts > 0
                and data.bodyTexts[#data.bodyTexts] ~= '' then
                table.insert(data.bodyTexts, '')
            end

            local path = readTooltipTexturePath(node)
            if type(path) == 'string' and path ~= '' then
                if loweredName == 'fgr' or loweredName == 'icon' then
                    data.icon = data.icon or path
                elseif loweredName == 'bgr' or loweredName == 'background' then
                    data.iconBackground = data.iconBackground or path
                end
            end

            local props = readTableLikeField(node, 'props')
            local iconDef = readTableLikeField(node, 'icon')
            if not isTableLike(iconDef) then
                iconDef = readTableLikeField(props, 'icon')
            end
            if isTableLike(iconDef) then
                local iconFgr = readTableLikeField(iconDef, 'fgr')
                local iconBgr = readTableLikeField(iconDef, 'bgr')
                local iconFgrColor = tryColorHex(readTableLikeField(iconDef, 'fgrColor'))
                local iconBgrColor = tryColorHex(readTableLikeField(iconDef, 'bgrColor'))
                if type(iconFgr) == 'string' and iconFgr ~= '' then
                    data.icon = data.icon or iconFgr
                    data.iconColor = data.iconColor or iconFgrColor
                end
                if type(iconBgr) == 'string' and iconBgr ~= '' then
                    data.iconBackground = data.iconBackground or iconBgr
                    data.iconBackgroundColor = data.iconBackgroundColor or iconBgrColor
                end
            end

            local text = readTooltipNodeText(node)
            if type(text) == 'string' and text ~= '' then
                if loweredName == 'title' then
                    data.title = data.title or text
                elseif loweredName == 'subtitle' then
                    data.subtitle = data.subtitle or text
                elseif not nextState.inHeader then
                    table.insert(data.bodyTexts, text)
                end
            end

            forEachTooltipChild(node, function(child)
                visit(child, nextState, visited)
            end)
        end

        visit(root, { inHeader = false }, {})

        local description = ''
        if #data.bodyTexts > 0 then
            description = table.concat(data.bodyTexts, '\n')
        end

        return {
            title = data.title,
            subtitle = data.subtitle,
            description = description,
            icon = data.icon,
            iconBackground = data.iconBackground,
            iconColor = data.iconColor,
            iconBackgroundColor = data.iconBackgroundColor,
        }
    end

    local function collectTooltipTexturePaths(node, out, visited)
        local valueType = type(node)
        if valueType ~= 'table' and valueType ~= 'userdata' then
            return
        end
        if visited[node] then
            return
        end
        visited[node] = true

        local path = readTooltipTexturePath(node)
        if type(path) == 'string' and path ~= '' then
            table.insert(out, path)
        end

        local props = readTableLikeField(node, 'props')
        local iconDef = readTableLikeField(node, 'icon')
        if not isTableLike(iconDef) then
            iconDef = readTableLikeField(props, 'icon')
        end
        if isTableLike(iconDef) then
            for _, key in ipairs({ 'fgr', 'bgr', 'foreground', 'background', 'path' }) do
                local iconPath = readTableLikeField(iconDef, key)
                if type(iconPath) == 'string' and iconPath ~= '' then
                    table.insert(out, iconPath)
                end
            end
        end

        forEachTooltipChild(node, function(child)
            collectTooltipTexturePaths(child, out, visited)
        end)
    end

    local function fillMissingIconMetaFromTexturePaths(visualMeta, tooltipResult)
        if (visualMeta.icon ~= nil and visualMeta.iconBackground ~= nil) or not isTableLike(tooltipResult) then
            return
        end

        local paths = {}
        collectTooltipTexturePaths(tooltipResult, paths, {})
        for _, path in ipairs(paths) do
            local lowered = string.lower(path)
            local isFrame = lowered:find('frame', 1, true) ~= nil
            if isFrame and visualMeta.iconBackground == nil then
                visualMeta.iconBackground = path
            elseif not isFrame and visualMeta.icon == nil then
                visualMeta.icon = path
            elseif visualMeta.icon == nil then
                visualMeta.icon = path
            elseif visualMeta.iconBackground == nil and visualMeta.icon ~= path then
                visualMeta.iconBackground = path
            end
        end

        if visualMeta.icon == nil and visualMeta.iconBackground ~= nil then
            visualMeta.icon = visualMeta.iconBackground
            visualMeta.iconBackground = nil
        end
    end

    local function resolveTooltipData(tooltipDef)
        local tooltipResult = tooltipDef
        if type(tooltipDef) == 'function' then
            local ok, result = pcall(tooltipDef)
            if not ok then
                if not warnedTooltipErrors[tooltipDef] then
                    warnedTooltipErrors[tooltipDef] = true
                    log('[StatsWindowExtendedBridge] Tooltip builder failed: ' .. tostring(result))
                end
                return '', {}, {}, nil
            end
            warnedTooltipErrors[tooltipDef] = nil
            tooltipResult = result
        end

        local text = resolveTextFromTooltip(tooltipResult)
        local bars = {}
        local visualMeta = {}
        if isTableLike(tooltipResult) then
            local meta = readTableLikeField(tooltipResult, '__omw_sw_tooltip_meta')
            if isTableLike(meta) then
                local metaIcon = readTableLikeField(meta, 'icon')
                if type(readTableLikeField(meta, 'iconPath')) == 'string'
                    and readTableLikeField(meta, 'iconPath') ~= '' then
                    visualMeta.icon = readTableLikeField(meta, 'iconPath')
                elseif isTableLike(metaIcon)
                    and type(readTableLikeField(metaIcon, 'fgr')) == 'string'
                    and readTableLikeField(metaIcon, 'fgr') ~= '' then
                    visualMeta.icon = readTableLikeField(metaIcon, 'fgr')
                end
                if type(readTableLikeField(meta, 'iconBackground')) == 'string'
                    and readTableLikeField(meta, 'iconBackground') ~= '' then
                    visualMeta.iconBackground = readTableLikeField(meta, 'iconBackground')
                elseif isTableLike(metaIcon)
                    and type(readTableLikeField(metaIcon, 'bgr')) == 'string'
                    and readTableLikeField(metaIcon, 'bgr') ~= '' then
                    visualMeta.iconBackground = readTableLikeField(metaIcon, 'bgr')
                end
                if type(readTableLikeField(meta, 'iconColor')) == 'string'
                    and readTableLikeField(meta, 'iconColor') ~= '' then
                    visualMeta.iconColor = readTableLikeField(meta, 'iconColor')
                elseif isTableLike(metaIcon)
                    and type(readTableLikeField(metaIcon, 'fgrColor')) == 'string'
                    and readTableLikeField(metaIcon, 'fgrColor') ~= '' then
                    visualMeta.iconColor = readTableLikeField(metaIcon, 'fgrColor')
                end
                if type(readTableLikeField(meta, 'iconBackgroundColor')) == 'string'
                    and readTableLikeField(meta, 'iconBackgroundColor') ~= '' then
                    visualMeta.iconBackgroundColor = readTableLikeField(meta, 'iconBackgroundColor')
                elseif isTableLike(metaIcon)
                    and type(readTableLikeField(metaIcon, 'bgrColor')) == 'string'
                    and readTableLikeField(metaIcon, 'bgrColor') ~= '' then
                    visualMeta.iconBackgroundColor = readTableLikeField(metaIcon, 'bgrColor')
                end
                local metaBars = readTableLikeField(meta, 'progressBars')
                if isTableLike(metaBars) then
                    for _, bar in ipairs(metaBars) do
                        if isTableLike(bar) then
                            local value = tonumber(readTableLikeField(bar, 'value'))
                            local maxValue = tonumber(readTableLikeField(bar, 'maxValue'))
                            local label = readTableLikeField(bar, 'label')
                            if value ~= nil and maxValue ~= nil then
                                table.insert(bars, {
                                    value = value,
                                    maxValue = maxValue,
                                    label = type(label) == 'string' and label or '',
                                })
                            end
                        end
                    end
                end
            end

            if #bars == 0 then
                bars = extractTooltipProgressBars(tooltipResult)
            end

            visualMeta = extractTooltipVisualMeta(tooltipResult, visualMeta, {})
            local structuredMeta = extractStructuredTooltipMeta(tooltipResult)
            if type(structuredMeta) == 'table' then
                if visualMeta.icon == nil and type(structuredMeta.icon) == 'string' and structuredMeta.icon ~= '' then
                    visualMeta.icon = structuredMeta.icon
                end
                if visualMeta.iconBackground == nil
                    and type(structuredMeta.iconBackground) == 'string'
                    and structuredMeta.iconBackground ~= '' then
                    visualMeta.iconBackground = structuredMeta.iconBackground
                end
                if visualMeta.iconColor == nil
                    and type(structuredMeta.iconColor) == 'string'
                    and structuredMeta.iconColor ~= '' then
                    visualMeta.iconColor = structuredMeta.iconColor
                end
                if visualMeta.iconBackgroundColor == nil
                    and type(structuredMeta.iconBackgroundColor) == 'string'
                    and structuredMeta.iconBackgroundColor ~= '' then
                    visualMeta.iconBackgroundColor = structuredMeta.iconBackgroundColor
                end
                if type(structuredMeta.title) == 'string' and structuredMeta.title ~= '' then
                    visualMeta.title = structuredMeta.title
                end
                if type(structuredMeta.subtitle) == 'string' and structuredMeta.subtitle ~= '' then
                    visualMeta.subtitle = structuredMeta.subtitle
                end
                -- The structured traversal excludes actual title/icon containers
                -- while retaining SWE body containers (including ones named
                -- `header`), so it is the canonical description source.
                if type(structuredMeta.description) == 'string'
                    and trimTooltipText(structuredMeta.description) ~= '' then
                    text = structuredMeta.description
                end
            end

            fillMissingIconMetaFromTexturePaths(visualMeta, tooltipResult)
        end

        if #bars > 0 and type(text) == 'string' and text ~= '' then
            local compactTextLines = {}
            for line in text:gmatch('[^\r\n]+') do
                local trimmed = tostring(line):gsub('^%s+', ''):gsub('%s+$', '')
                if trimmed ~= '' then
                    table.insert(compactTextLines, trimmed)
                end
            end
            for _, bar in ipairs(bars) do
                if type(bar.label) ~= 'string' or bar.label == '' then
                    local valueText = tostring(math.floor(tonumber(bar.value) or 0))
                    local maxText = tostring(math.floor(tonumber(bar.maxValue) or 0))
                    local target = valueText .. '/' .. maxText
                    for idx = 2, #compactTextLines do
                        local normalizedLine = compactTextLines[idx]:gsub('%s+', '')
                        if normalizedLine == target then
                            bar.label = compactTextLines[idx - 1]
                            break
                        end
                    end
                end
            end
        end

        return text, bars, visualMeta, tooltipResult
    end

    local function fallbackTooltipText(label, valueText)
        local left = tostring(label or '')
        local right = tostring(valueText or '')
        if left == '' then
            return right
        end
        if right == '' then
            return left
        end
        return left .. ': ' .. right
    end

    return {
        resolveTextFromTooltip = resolveTextFromTooltip,
        readTooltipTexturePath = readTooltipTexturePath,
        resolveTooltipData = resolveTooltipData,
        fallbackTooltipText = fallbackTooltipText,
    }
end
