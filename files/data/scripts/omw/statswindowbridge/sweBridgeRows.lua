return function(deps)
    local I = deps.I
    local Constants = deps.Constants
    local isTableLike = deps.isTableLike
    local resolveValue = deps.resolveValue
    local evaluateValueDefinition = deps.evaluateValueDefinition
    local toIntegerOrNil = deps.toIntegerOrNil
    local resolveLineIndent = deps.resolveLineIndent
    local resolveTooltipData = deps.resolveTooltipData
    local normalizeLabelColor = deps.normalizeLabelColor
    local fallbackTooltipText = deps.fallbackTooltipText
    local normalizePane = deps.normalizePane
    local normalizePlacement = deps.normalizePlacement
    local readTableLikeField = deps.readTableLikeField
    local readTooltipTexturePath = deps.readTooltipTexturePath
    local flattenTooltipText = deps.flattenTooltipText
    local tryColorHex = deps.tryColorHex
    local isDefaultLeftVanillaLine = deps.isDefaultLeftVanillaLine
    local sunsDuskHelper = deps.sunsDuskHelper
    local includeDefaultRightSection = deps.includeDefaultRightSection or function()
        return false
    end
    local getExternalSweTweaksSetting = deps.getExternalSweTweaksSetting or function()
        return false
    end

    local function trimTooltipText(text)
        if type(text) ~= 'string' then
            return ''
        end
        return text:gsub('^%s+', ''):gsub('%s+$', '')
    end

    local function removeLeadingTooltipHeaders(text, title, subtitle)
        if type(text) ~= 'string' or text == '' then
            return text
        end

        local headers = {}
        for _, header in ipairs({ title, subtitle }) do
            if type(header) == 'string' then
                local normalized = string.lower(trimTooltipText(header):gsub('#%b{}', ''))
                if normalized ~= '' then
                    headers[normalized] = true
                end
            end
        end
        if next(headers) == nil then
            return text
        end

        local lines = {}
        for line in (text .. '\n'):gmatch('(.-)\r?\n') do
            table.insert(lines, line)
        end
        while #lines > 0 and trimTooltipText(lines[1]) == '' do
            table.remove(lines, 1)
        end
        while #lines > 0 and headers[string.lower(trimTooltipText(lines[1]):gsub('#%b{}', ''))] do
            table.remove(lines, 1)
            while #lines > 0 and trimTooltipText(lines[1]) == '' do
                table.remove(lines, 1)
            end
        end
        return trimTooltipText(table.concat(lines, '\n'))
    end

    local function governingAttributeSubtitle(text)
        if type(text) ~= 'string' then
            return nil
        end
        local visible = string.lower(trimTooltipText(text):gsub('#%b{}', ''))
        if visible:match('^governing%s+attribute%s*:') then
            return text
        end
        return nil
    end

    local function firstNumber(value, keys)
        if not isTableLike(value) then
            return nil
        end
        for _, key in ipairs(keys) do
            local number = tonumber(readTableLikeField(value, key))
            if number ~= nil then
                return number
            end
        end
        return nil
    end

    local defaultSectionHeaders = {
        [Constants.DefaultSections.HEALTH_STATS] = Constants.Strings.HEALTH,
        [Constants.DefaultSections.LEVEL_STATS] = Constants.Strings.LEVEL,
        [Constants.DefaultSections.ATTRIBUTES] = Constants.Strings.GOVERNING_ATTRIBUTE,
        [Constants.DefaultSections.MAJOR_SKILLS] = Constants.Strings.MAJOR_SKILLS,
        [Constants.DefaultSections.MINOR_SKILLS] = Constants.Strings.MINOR_SKILLS,
        [Constants.DefaultSections.MISC_SKILLS] = Constants.Strings.MISC_SKILLS,
        [Constants.DefaultSections.FACTION] = Constants.Strings.FACTION,
        [Constants.DefaultSections.BIRTHSIGN] = Constants.Strings.BIRTH_SIGN,
        [Constants.DefaultSections.REPUTATION] = Constants.Strings.REPUTATION,
        [Constants.DefaultSections.BOUNTY] = Constants.Strings.BOUNTY,
    }

    local function parseHexColorChannels(hex)
        if type(hex) ~= 'string' then
            return nil, nil, nil
        end
        local compact = hex:gsub('#', '')
        if #compact < 6 then
            return nil, nil, nil
        end
        compact = compact:sub(1, 6)
        local r = tonumber(compact:sub(1, 2), 16)
        local g = tonumber(compact:sub(3, 4), 16)
        local b = tonumber(compact:sub(5, 6), 16)
        if r == nil or g == nil or b == nil then
            return nil, nil, nil
        end
        return r, g, b
    end

    local function progressBarSkinForHex(hex)
        local r, g, b = parseHexColorChannels(hex)
        if r == nil then
            return 'MW_Progress_Red'
        end
        if b >= r and b >= g then
            return 'MW_Progress_Blue'
        end
        if g >= r and g >= b then
            return 'MW_Progress_Green'
        end
        return 'MW_Progress_Red'
    end

    local function progressBarColorStringForHex(hex)
        local r, g, b = parseHexColorChannels(hex)
        if r == nil or g == nil or b == nil then
            return nil
        end
        return string.format('%.6f %.6f %.6f', r / 255, g / 255, b / 255)
    end

    local function nonEmptyStringOrNil(value)
        if type(value) == 'string' and value ~= '' then
            return value
        end
        return nil
    end

    local function normalizeProgressRow(line, row, value)
        if not isTableLike(line) or not isTableLike(row) or not isTableLike(value) then
            return row
        end

        local constantsLineType = isTableLike(Constants.LineType) and Constants.LineType.PROGRESS_BAR or 'progressBar'
        local lineType = readTableLikeField(line, 'type')
        if tostring(lineType or '') ~= tostring(constantsLineType) then
            return row
        end

        local maxValue = firstNumber(
            value, { 'maxValue', 'max', 'maximum', 'maxLevel', 'maxVal', 'range', 'rangeMax', 'progressMax', 'total' })
        local current = firstNumber(
            value, { 'value', 'val', 'current', 'currentValue', 'position', 'pos', 'progressValue', 'amount' })
        local normalizedProgress = firstNumber(
            value, { 'progress', 'ratio', 'normalized', 'normalizedValue', 'percent', 'percentage' })

        if maxValue == nil or maxValue <= 0 then
            if normalizedProgress ~= nil then
                maxValue = 100
            else
                return row
            end
        end

        if current == nil and normalizedProgress ~= nil then
            if normalizedProgress <= 1 then
                current = normalizedProgress * maxValue
            elseif normalizedProgress <= 100 then
                current = normalizedProgress / 100 * maxValue
            else
                current = normalizedProgress
            end
        end

        if current == nil then
            return row
        end

        local progress = current / maxValue
        if normalizedProgress ~= nil then
            if normalizedProgress <= 1 then
                progress = normalizedProgress
            elseif normalizedProgress <= 100 and current ~= normalizedProgress then
                progress = normalizedProgress / 100
            end
        end

        local maxLevel = math.max(1, math.floor(maxValue))
        local currentInt = math.floor(current)
        local text = readTableLikeField(value, 'text')
        if type(text) ~= 'string' or text == '' then
            text = readTableLikeField(value, 'string')
        end
        if type(text) ~= 'string' or text == '' then
            text = readTableLikeField(value, 'displayValue')
        end
        if type(text) ~= 'string' or text == '' then
            text = string.format('%d/%d', currentInt, maxLevel)
        end

        local colorHex = tryColorHex(readTableLikeField(value, 'color'))
        if colorHex == nil and type(readTableLikeField(value, 'color')) == 'string' then
            colorHex = readTableLikeField(value, 'color')
        end

        row.base = currentInt
        row.modified = currentInt
        row.progress = math.max(0, math.min(1, progress))
        row.maxLevel = maxLevel
        row.showProgress = true
        row.displayValue = text
        row.progressBarSkin = nonEmptyStringOrNil(readTableLikeField(value, 'progressBarSkin'))
            or progressBarSkinForHex(colorHex)
        row.progressBarColor = nonEmptyStringOrNil(readTableLikeField(value, 'progressBarColor'))
            or progressBarColorStringForHex(colorHex)

        return row
    end

    local function getSweBoxPlacement(box)
        if not isTableLike(box) then
            return 'bottom'
        end
        local placement = box.placement
        if isTableLike(placement) then
            return normalizePlacement(placement.type, placement.target)
        end
        return normalizePlacement(placement)
    end

    local function getSweSectionPlacement(section, box)
        if isTableLike(section) then
            local placement = section.placement
            if isTableLike(placement) then
                return normalizePlacement(placement.type, placement.target)
            end
            if placement ~= nil then
                return normalizePlacement(placement)
            end
        end
        return getSweBoxPlacement(box)
    end

    local function isDefaultLeftSection(sectionId)
        return sectionId == Constants.DefaultSections.HEALTH_STATS
            or sectionId == Constants.DefaultSections.LEVEL_STATS
            or sectionId == Constants.DefaultSections.ATTRIBUTES
    end

    local function shouldReadDefaultMovedLeftSection(pane, sectionId, parentSectionId)
        return pane == 'left'
            and (sectionId == Constants.DefaultSections.REPUTATION
                or sectionId == Constants.DefaultSections.BOUNTY
                or sectionId == Constants.DefaultSections.FACTION
                or sectionId == Constants.DefaultSections.BIRTHSIGN
                or parentSectionId == Constants.DefaultSections.FACTION)
    end

    local function normalizeSectionHeader(sectionId, rawHeader)
        if type(rawHeader) ~= 'string' or rawHeader == '' or rawHeader == sectionId then
            return defaultSectionHeaders[sectionId] or tostring(rawHeader or sectionId)
        end
        return rawHeader
    end

    local function buildMetaAttribute(pane, placement, sectionId)
        return table.concat({
            '__omw_swmeta',
            pane,
            placement,
            sectionId,
        }, '|')
    end

    local function normalizeSectionContext(sectionId, sectionHeader, pane, placement, parentSectionId, parentSectionHeader)
        local context = {
            sectionId = sectionId,
            pane = pane,
            placement = placement,
            parentSectionId = parentSectionId,
            parentSectionHeader = parentSectionHeader,
            emittedSectionId = sectionId,
            emittedSectionHeader = sectionHeader,
            sectionStyle = 'normal',
        }

        if sectionId == Constants.DefaultSections.BOUNTY then
            context.sectionStyle = 'headerless'
            context.emittedSectionHeader = ''
        end

        if parentSectionId == Constants.DefaultSections.FACTION then
            context.emittedSectionId = parentSectionId
            context.emittedSectionHeader = parentSectionHeader or Constants.Strings.FACTION
            context.sectionStyle = 'groupedFactionChild'
        end

        return context
    end

    local function normalizedIndent(context, lineId, lineIndent, sectionIndent, level, restyleBountyAndRep)
        if context.sectionStyle == 'groupedFactionChild' then
            return resolveLineIndent(true, false, 1)
        end

        if restyleBountyAndRep and context.emittedSectionId == Constants.DefaultSections.BOUNTY then
            return 0
        end

        return resolveLineIndent(lineIndent, sectionIndent, level)
    end

    local function buildMarkerRow(id, name, context, order)
        return {
            id = id,
            name = name,
            description = '',
            attribute = buildMetaAttribute(context.pane, context.placement, context.emittedSectionId),
            subsection = context.emittedSectionHeader,
            sectionId = context.emittedSectionId,
            parentSectionId = context.parentSectionId,
            sectionHeader = context.emittedSectionHeader,
            pane = context.pane,
            placement = context.placement,
            indent = 0,
            displayValue = '',
            base = 0,
            modified = 0,
            progress = 0,
            maxLevel = -1,
            order = order,
            showProgress = false,
            visible = true,
        }
    end

    local function buildFactionRegionHeaderRow(context, regionSectionId, regionHeader, order)
        local indent = resolveLineIndent(true, false, 0)
        local row = buildMarkerRow('swe:faction-region:' .. regionSectionId, regionHeader, context, order)
        row.indent = indent
        return row
    end

    local function collectRows()
        local swe = I.StatsWindow
        if not isTableLike(swe) or type(swe.getPanes) ~= 'function' then
            return {}
        end

        local okPanes, panes = pcall(swe.getPanes)
        if not okPanes or not isTableLike(panes) then
            return {}
        end

        local rows = {}
        local order = 0
        local sectionOrder = 0
        local defaultSections = {}
        local emittedMarkers = {}
        for _, value in pairs(Constants.DefaultSections) do
            defaultSections[tostring(value)] = true
        end
        local defaultSectionIds = {}
        for _, value in pairs(Constants.DefaultSections) do
            defaultSectionIds[tostring(value)] = true
        end
        local defaultLineIds = {}
        for _, value in pairs(Constants.DefaultLines or {}) do
            defaultLineIds[tostring(value)] = true
        end
        local defaultLineCanonicalSection = {
            [Constants.DefaultLines.HEALTH] = Constants.DefaultSections.HEALTH_STATS,
            [Constants.DefaultLines.MAGICKA] = Constants.DefaultSections.HEALTH_STATS,
            [Constants.DefaultLines.FATIGUE] = Constants.DefaultSections.HEALTH_STATS,
            [Constants.DefaultLines.LEVEL] = Constants.DefaultSections.LEVEL_STATS,
            [Constants.DefaultLines.RACE] = Constants.DefaultSections.LEVEL_STATS,
            [Constants.DefaultLines.CLASS] = Constants.DefaultSections.LEVEL_STATS,
            [Constants.DefaultLines.REPUTATION] = Constants.DefaultSections.REPUTATION,
            [Constants.DefaultLines.BOUNTY] = Constants.DefaultSections.BOUNTY,
        }
        local function nextOrder()
            order = order + 1
            return order
        end

        local function nextSectionOrder()
            sectionOrder = sectionOrder + 1
            return sectionOrder
        end

        local function composeRowOrder(sectionSequence, localSequence)
            return sectionSequence * 1000 + localSequence
        end

        local function visitSection(section, paneId, box, parentSectionId, parentSectionHeader, parentIsCustom, level)
            if not isTableLike(section) then
                return
            end
            level = math.max(0, math.floor(tonumber(level) or 0))

            local sectionId = tostring(section.id or parentSectionId or 'section')
            local sectionIsCustom = parentIsCustom or defaultSections[sectionId] ~= true
            local sectionHeader = normalizeSectionHeader(sectionId, section.header)
            local pane = normalizePane(paneId)
            local placement = getSweSectionPlacement(section, box)
            local restyleBountyAndRep = getExternalSweTweaksSetting('b_RestyleBountyAndRep')
            local context = normalizeSectionContext(
                sectionId, sectionHeader, pane, placement, parentSectionId, parentSectionHeader)
            local sectionSequence = nextSectionOrder()
            local sectionLocalOrder = 0
            local function nextLocalOrder()
                sectionLocalOrder = sectionLocalOrder + 1
                return sectionLocalOrder
            end

            if sectionId == Constants.DefaultSections.BOUNTY and not emittedMarkers[sectionId]
                and isTableLike(section.lines) then
                local bountyVisible = false
                for _, line in ipairs(section.lines) do
                    if isTableLike(line) then
                        local lineId = tostring(line.id or '')
                        if lineId == Constants.DefaultLines.BOUNTY then
                            local visible = true
                            if type(line.visibleFn) == 'function' then
                                local okVisible, visibleResult = pcall(line.visibleFn)
                                visible = (not okVisible) or visibleResult ~= false
                            end
                            bountyVisible = visible
                            break
                        end
                    end
                end

                if pane == 'left' or not bountyVisible then
                    emittedMarkers[sectionId] = true
                    table.insert(rows,
                        buildMarkerRow('omw-xbox:suppress-bounty', 'OpenMW XBOX Suppress Native Bounty', context,
                            composeRowOrder(sectionSequence, nextLocalOrder())))
                end
            end

            local isFactionChildSection = parentSectionId == Constants.DefaultSections.FACTION
            local shouldReadSectionLines = sectionIsCustom or isDefaultLeftSection(sectionId)
                or shouldReadDefaultMovedLeftSection(pane, sectionId, parentSectionId)
                or isFactionChildSection
                or includeDefaultRightSection(sectionId)

            if shouldReadSectionLines and isTableLike(section.lines) then
                if parentSectionId == Constants.DefaultSections.FACTION then
                    table.insert(rows,
                        buildFactionRegionHeaderRow(
                            context, sectionId, sectionHeader, composeRowOrder(sectionSequence, nextLocalOrder())))
                end

                for _, line in ipairs(section.lines) do
                    if isTableLike(line) then
                        local visible = true
                        if type(line.visibleFn) == 'function' then
                            local okVisible, visibleResult = pcall(line.visibleFn)
                            visible = (not okVisible) or visibleResult ~= false
                        end

                        if visible then
                            local arrayOrder = nextLocalOrder()
                            local lineId = tostring(line.id or ('line' .. tostring(nextOrder())))
                            if not sectionIsCustom then
                                if defaultSectionIds[lineId] == true
                                    and not (sectionId == Constants.DefaultSections.LEVEL_STATS
                                        and lineId == Constants.DefaultSections.BIRTHSIGN)
                                    and not (sectionId == Constants.DefaultSections.BOUNTY
                                        and lineId == Constants.DefaultLines.BOUNTY) then
                                    goto continue_line
                                end
                                if defaultLineIds[lineId] == true then
                                    local canonicalSection = defaultLineCanonicalSection[lineId]
                                    if canonicalSection ~= nil and tostring(canonicalSection) ~= sectionId then
                                        goto continue_line
                                    end
                                end
                            end
                            local resolvedValue = evaluateValueDefinition(line.value)
                            local valueText = resolveValue(resolvedValue)
                            local displayValue = ''
                            local base = toIntegerOrNil(valueText)
                            local modified = base
                            if base == nil then
                                base = 0
                                modified = 0
                                displayValue = valueText == '' and ' ' or valueText
                            end

                            local indent = normalizedIndent(
                                context, lineId, line.indent, section.indent, level, restyleBountyAndRep)
                            local rowName = tostring(line.label or lineId)
                            local rowDescription, tooltipProgressBars, tooltipVisualMeta, rawTooltipResult
                                = resolveTooltipData(line.tooltip)
                            local labelColor = normalizeLabelColor(line.labelColor)
                            if rowDescription == '' and not isDefaultLeftVanillaLine(sectionId, lineId) then
                                rowDescription = fallbackTooltipText(
                                    rowName, displayValue ~= '' and displayValue or valueText)
                            end
                            local row = {
                                id = 'swe:' .. context.emittedSectionId .. ':' .. lineId,
                                name = rowName,
                                description = rowDescription,
                                tooltipTitle = type(tooltipVisualMeta) == 'table' and tooltipVisualMeta.title or nil,
                                tooltipSubtitle = type(tooltipVisualMeta) == 'table'
                                    and tooltipVisualMeta.subtitle or nil,
                                attribute = buildMetaAttribute(context.pane, context.placement, context.emittedSectionId),
                                subsection = context.emittedSectionHeader,
                                sectionId = context.emittedSectionId,
                                parentSectionId = parentSectionId,
                                sectionHeader = context.emittedSectionHeader,
                                labelColor = labelColor,
                                pane = context.pane,
                                placement = context.placement,
                                indent = indent,
                                displayValue = displayValue,
                                base = base,
                                modified = modified,
                                progress = 0,
                                maxLevel = -1,
                                order = composeRowOrder(sectionSequence, arrayOrder),
                                showProgress = false,
                                visible = true,
                            }
                            if type(tooltipVisualMeta) == 'table' then
                                if type(tooltipVisualMeta.icon) == 'string' and tooltipVisualMeta.icon ~= '' then
                                    row.icon = tooltipVisualMeta.icon
                                end
                                if type(tooltipVisualMeta.iconBackground) == 'string'
                                    and tooltipVisualMeta.iconBackground ~= '' then
                                    row.iconBackground = tooltipVisualMeta.iconBackground
                                end
                                if type(tooltipVisualMeta.iconColor) == 'string' and tooltipVisualMeta.iconColor ~= '' then
                                    row.iconColor = tooltipVisualMeta.iconColor
                                end
                                if type(tooltipVisualMeta.iconBackgroundColor) == 'string'
                                    and tooltipVisualMeta.iconBackgroundColor ~= '' then
                                    row.iconBackgroundColor = tooltipVisualMeta.iconBackgroundColor
                                end
                            end
                            row = normalizeProgressRow(line, row, resolvedValue)
                            if sunsDuskHelper and type(sunsDuskHelper.patchExternalSweRow) == 'function' then
                                local okPatch, patchedRow = pcall(sunsDuskHelper.patchExternalSweRow, {
                                    sectionId = sectionId,
                                    lineId = lineId,
                                    line = line,
                                    row = row,
                                    value = resolvedValue,
                                    tooltipResult = rawTooltipResult,
                                    readTableLikeField = readTableLikeField,
                                    readTooltipTexturePath = readTooltipTexturePath,
                                    flattenTooltipText = flattenTooltipText,
                                    isTableLike = isTableLike,
                                    tryColorHex = tryColorHex,
                                })
                                if okPatch and type(patchedRow) == 'table' then
                                    row = patchedRow
                                end
                            end
                            row.description = removeLeadingTooltipHeaders(
                                row.description, row.name, governingAttributeSubtitle(row.tooltipSubtitle))
                            if type(tooltipProgressBars) == 'table' and #tooltipProgressBars > 0 then
                                row.tooltipProgressBars = tooltipProgressBars
                            end
                            table.insert(rows, row)
                        end
                    end
                    ::continue_line::
                end
            end

            if isTableLike(section.sections) then
                for _, child in ipairs(section.sections) do
                    visitSection(child, paneId, box, sectionId, sectionHeader, sectionIsCustom, level + 1)
                end
            end
        end

        local paneIds = {}
        for paneId, _ in pairs(panes) do
            table.insert(paneIds, paneId)
        end
        table.sort(paneIds, function(a, b)
            return tostring(a) < tostring(b)
        end)

        for _, paneId in ipairs(paneIds) do
            local paneBoxes = panes[paneId]
            if isTableLike(paneBoxes) then
                for _, box in ipairs(paneBoxes) do
                    if isTableLike(box) and isTableLike(box.sections) then
                        for _, section in ipairs(box.sections) do
                            visitSection(section, paneId, box, nil, nil, false, 0)
                        end
                    end
                end
            end
        end

        table.sort(rows, function(a, b)
            if a.order ~= b.order then
                return a.order < b.order
            end
            return a.id < b.id
        end)

        return rows
    end

    return {
        collectRows = collectRows,
    }
end
