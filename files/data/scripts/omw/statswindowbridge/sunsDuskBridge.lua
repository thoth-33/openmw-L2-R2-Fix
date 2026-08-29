local M = {}
local storage = require('openmw.storage')

local SUNS_DUSK_SECTION = 'sunsDuskStats'
local SUNS_DUSK_TEMP_LINE = 'sunsDuskTemp'
local SUNS_DUSK_TEMP_TEXTURE = 'textures/SunsDusk/gradient.png'
local SUNS_DUSK_UI_SETTINGS = {
    sunsDuskHunger = {
        section = 'SettingsSunsDuskUI_HUNGER',
        skinKey = 'H_SKIN',
        colorKey = 'H_COLOR',
        backgroundKey = 'H_BACKGROUND',
        backgroundColorKey = 'H_BACKGROUND_COLOR',
        defaultSkin = 'Velothi (Staged)',
        needId = 'hunger',
        texturePrefix = 'hunger',
    },
    sunsDuskThirst = {
        section = 'SettingsSunsDuskUI_THIRST',
        skinKey = 'T_SKIN',
        colorKey = 'T_COLOR',
        backgroundKey = 'T_BACKGROUND',
        backgroundColorKey = 'T_BACKGROUND_COLOR',
        defaultSkin = 'Velothi (Staged)',
        needId = 'thirst',
        texturePrefix = 'thirst',
    },
    sunsDuskSleep = {
        section = 'SettingsSunsDuskUI_SLEEP',
        skinKey = 'S_SKIN',
        colorKey = 'S_COLOR',
        backgroundKey = 'S_BACKGROUND',
        backgroundColorKey = 'S_BACKGROUND_COLOR',
        defaultSkin = 'Velothi (Staged)',
        needId = 'sleep',
        texturePrefix = 'sleep',
    },
    sunsDuskClean = {
        section = 'SettingsSunsDuskUI_CLEAN',
        skinKey = 'C_SKIN',
        colorKey = 'C_COLOR',
        backgroundKey = 'C_BACKGROUND',
        backgroundColorKey = 'C_BACKGROUND_COLOR',
        defaultSkin = 'Velothi (Staged)',
        needId = 'clean',
        texturePrefix = 'clean',
    },
}

local function forEachContentChild(node, readTableLikeField, isTableLike, callback)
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

local function normalizeSunsDuskPackId(label)
    if type(label) ~= 'string' or label == '' then
        return nil, nil
    end

    local packName, variant = label:match('^(.-)%s*%((.-)%)%s*$')
    if type(packName) ~= 'string' or packName == '' or type(variant) ~= 'string' or variant == '' then
        return nil, nil
    end

    local normalizedPack = string.lower(packName):gsub('%s+', '')
    local normalizedVariant = string.lower(variant)
    if normalizedVariant == 'staged' then
        return normalizedPack, 'staged'
    end
    if normalizedVariant == 'transparent' then
        return normalizedPack, 'transparent'
    end
    return nil, nil
end

local function getSunsDuskSkinData(selectedSkin)
    local packId, variant = normalizeSunsDuskPackId(selectedSkin)
    if packId == nil or variant == nil then
        return nil
    end

    local stages = 1
    if variant == 'staged' then
        stages = packId == 'numeric' and 11 or 6
    end

    return {
        base = 'textures/SunsDusk/' .. variant .. '/' .. packId .. '/',
        extension = '.png',
        stages = stages,
    }
end

local function resolveSunsDuskNeedIcon(lineId, value, readTableLikeField, tryColorHex)
    local config = SUNS_DUSK_UI_SETTINGS[lineId]
    if type(config) ~= 'table' then
        return nil, nil
    end

    local selectedSkin = rawget(_G, config.skinKey)
    local iconColorValue = rawget(_G, config.colorKey)
    local backgroundMode = rawget(_G, config.backgroundKey)
    local backgroundColorValue = rawget(_G, config.backgroundColorKey)
    if type(selectedSkin) ~= 'string' or selectedSkin == '' or type(backgroundMode) ~= 'string' or backgroundMode == '' then
        local okSection, settings = pcall(storage.playerSection, config.section)
        if okSection and settings ~= nil then
            if type(selectedSkin) ~= 'string' or selectedSkin == '' then
                local okSkin, storedSkin = pcall(function()
                    return settings:get(config.skinKey)
                end)
                if okSkin and type(storedSkin) == 'string' and storedSkin ~= '' then
                    selectedSkin = storedSkin
                end
            end
            if iconColorValue == nil then
                local okColor, storedColor = pcall(function()
                    return settings:get(config.colorKey)
                end)
                if okColor then
                    iconColorValue = storedColor
                end
            end
            if type(backgroundMode) ~= 'string' or backgroundMode == '' then
                local okBackground, storedBackground = pcall(function()
                    return settings:get(config.backgroundKey)
                end)
                if okBackground and type(storedBackground) == 'string' and storedBackground ~= '' then
                    backgroundMode = storedBackground
                end
            end
            if backgroundColorValue == nil then
                local okBgColor, storedBgColor = pcall(function()
                    return settings:get(config.backgroundColorKey)
                end)
                if okBgColor then
                    backgroundColorValue = storedBgColor
                end
            end
        end
    end
    if type(selectedSkin) ~= 'string' or selectedSkin == '' then
        selectedSkin = config.defaultSkin
    end
    if type(backgroundMode) ~= 'string' or backgroundMode == '' then
        backgroundMode = 'Shadow'
    end
    local skinData = getSunsDuskSkinData(selectedSkin) or getSunsDuskSkinData(config.defaultSkin)
    if type(skinData) ~= 'table' or type(skinData.base) ~= 'string' or type(skinData.extension) ~= 'string' then
        return nil, nil
    end

    local current = tonumber(readTableLikeField(value, 'value'))
    local maxValue = tonumber(readTableLikeField(value, 'maxValue'))
    if maxValue == nil then
        maxValue = tonumber(readTableLikeField(value, 'max'))
    end
    local ratio = 0
    if current ~= nil and maxValue ~= nil and maxValue > 0 then
        ratio = math.max(0, math.min(1, current / maxValue))
    end

    local iconPath
    if tonumber(skinData.stages) and tonumber(skinData.stages) > 1 then
        local level = math.max(0, math.floor(ratio * tonumber(skinData.stages) - 0.00001))
        iconPath = skinData.base .. config.texturePrefix .. '_' .. level .. skinData.extension
    else
        iconPath = skinData.base .. config.texturePrefix .. skinData.extension
    end

    local iconBackground = ''
    if backgroundMode == 'Classic' then
        iconBackground = skinData.base .. 'BlankTexture' .. skinData.extension
    elseif backgroundMode ~= 'No Background' then
        iconBackground = iconPath
    end

    local iconColor = type(tryColorHex) == 'function' and tryColorHex(iconColorValue) or nil
    local iconBackgroundColor = type(tryColorHex) == 'function' and tryColorHex(backgroundColorValue) or nil
    return iconPath, iconBackground, iconColor, iconBackgroundColor
end

local function readVector2Numbers(value, readTableLikeField, isTableLike)
    if not isTableLike(value) then
        return nil, nil
    end
    local x = tonumber(readTableLikeField(value, 'x'))
    local y = tonumber(readTableLikeField(value, 'y'))
    if x == nil or y == nil then
        return nil, nil
    end
    return x, y
end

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

local function extractStandardProgress(value, readTableLikeField, tryColorHex)
    local current = tonumber(readTableLikeField(value, 'value'))
    local maxValue = tonumber(readTableLikeField(value, 'maxValue'))
    if maxValue == nil then
        maxValue = tonumber(readTableLikeField(value, 'max'))
    end
    if current == nil or maxValue == nil or maxValue <= 0 then
        return nil
    end

    local colorHex = tryColorHex(readTableLikeField(value, 'color'))
    return {
        base = math.floor(current),
        modified = math.floor(current),
        progress = math.max(0, math.min(1, current / maxValue)),
        maxLevel = math.max(1, math.floor(maxValue)),
        showProgress = true,
        displayValue = string.format('%d/%d', math.floor(current), math.max(1, math.floor(maxValue))),
        progressBarSkin = progressBarSkinForHex(colorHex),
        progressBarColor = progressBarColorStringForHex(colorHex),
    }
end

local function collectTemperatureSegments(node, rootWidth, out, readTableLikeField, isTableLike, visited)
    if not isTableLike(node) or visited[node] then
        return
    end
    visited[node] = true

    local props = readTableLikeField(node, 'props')
    local positionX
    local sizeX
    local sizeY
    if isTableLike(props) then
        local position = readTableLikeField(props, 'position')
        local size = readTableLikeField(props, 'size')
        positionX = position and tonumber(readTableLikeField(position, 'x')) or nil
        sizeX, sizeY = readVector2Numbers(size, readTableLikeField, isTableLike)
    end

    if rootWidth ~= nil and positionX ~= nil and sizeX ~= nil and sizeY ~= nil and rootWidth > 0 and sizeX >= 0 then
        local center = rootWidth / 2
        local rightEdge = positionX + sizeX
        local normalized = nil
        if math.abs(positionX - center) <= 2 then
            normalized = 0.5 + (sizeX / rootWidth)
        elseif math.abs(rightEdge - center) <= 2 then
            normalized = 0.5 - (sizeX / rootWidth)
        end

        if normalized ~= nil then
            local name = tostring(readTableLikeField(node, 'name') or '')
            local alpha = tonumber(readTableLikeField(props, 'alpha')) or 1
            local score = alpha * 100000 + sizeX
            if string.find(string.lower(name), 'target', 1, true) ~= nil then
                score = score - 10000
            end
            table.insert(out, {
                normalized = math.max(0, math.min(1, normalized)),
                alpha = alpha,
                score = score,
            })
        end
    end

    forEachContentChild(node, readTableLikeField, isTableLike, function(child)
        collectTemperatureSegments(child, rootWidth, out, readTableLikeField, isTableLike, visited)
    end)
end

local function collectTemperatureMarkers(node, out, readTableLikeField, isTableLike, visited)
    if not isTableLike(node) or visited[node] then
        return
    end
    visited[node] = true

    local props = readTableLikeField(node, 'props')
    if isTableLike(props) then
        local relativePosition = readTableLikeField(props, 'relativePosition')
        local relativeSize = readTableLikeField(props, 'relativeSize')
        local posX = relativePosition and tonumber(readTableLikeField(relativePosition, 'x')) or nil
        local sizeX = relativeSize and tonumber(readTableLikeField(relativeSize, 'x')) or nil
        local sizeY = relativeSize and tonumber(readTableLikeField(relativeSize, 'y')) or nil
        local alpha = tonumber(readTableLikeField(props, 'alpha')) or 1
        if alpha > 0 and posX ~= nil and sizeX ~= nil and sizeY ~= nil and sizeX > 0 and sizeX <= 0.01 and sizeY >= 0.5 then
            table.insert(out, math.max(0, math.min(1, posX)))
        end
    end

    forEachContentChild(node, readTableLikeField, isTableLike, function(child)
        collectTemperatureMarkers(child, out, readTableLikeField, isTableLike, visited)
    end)
end

local function collectTemperatureBottomOverlays(node, out, readTableLikeField, isTableLike, tryColorHex, visited)
    if not isTableLike(node) or visited[node] then
        return
    end
    visited[node] = true

    local props = readTableLikeField(node, 'props')
    if isTableLike(props) then
        local relativeSize = readTableLikeField(props, 'relativeSize')
        local relativePosition = readTableLikeField(props, 'relativePosition')
        local anchor = readTableLikeField(props, 'anchor')
        local sizeX = relativeSize and tonumber(readTableLikeField(relativeSize, 'x')) or nil
        local sizeY = relativeSize and tonumber(readTableLikeField(relativeSize, 'y')) or nil
        local posX = relativePosition and tonumber(readTableLikeField(relativePosition, 'x')) or nil
        local posY = relativePosition and tonumber(readTableLikeField(relativePosition, 'y')) or nil
        local anchorX = anchor and tonumber(readTableLikeField(anchor, 'x')) or nil
        local anchorY = anchor and tonumber(readTableLikeField(anchor, 'y')) or nil
        local alpha = tonumber(readTableLikeField(props, 'alpha')) or 1
        if alpha > 0 and sizeX ~= nil and sizeY ~= nil and posX ~= nil and posY ~= nil and anchorX ~= nil and anchorY ~= nil
            and sizeX >= 0 and sizeX <= 1 and sizeY > 0.05 and sizeY <= 0.3
            and math.abs(posY - 1) <= 0.01 and math.abs(anchorY - 1) <= 0.01 then
            table.insert(out, {
                width = math.max(0, math.min(1, sizeX)),
                height = math.max(0, math.min(1, sizeY)),
                positionX = math.max(0, math.min(1, posX)),
                anchorX = math.max(0, math.min(1, anchorX)),
                color = progressBarColorStringForHex(tryColorHex(readTableLikeField(props, 'color'))),
                alpha = math.max(0, math.min(1, alpha)),
            })
        end
    end

    forEachContentChild(node, readTableLikeField, isTableLike, function(child)
        collectTemperatureBottomOverlays(child, out, readTableLikeField, isTableLike, tryColorHex, visited)
    end)
end

local function collectTemperatureArrow(node, out, readTableLikeField, isTableLike, tryColorHex, readTooltipTexturePath, visited)
    if not isTableLike(node) or visited[node] then
        return
    end
    visited[node] = true

    local props = readTableLikeField(node, 'props')
    if isTableLike(props) then
        local sizeX, sizeY = readVector2Numbers(readTableLikeField(props, 'size'), readTableLikeField, isTableLike)
        local positionX, positionY = readVector2Numbers(
            readTableLikeField(props, 'position'), readTableLikeField, isTableLike)
        local anchorX, anchorY = readVector2Numbers(
            readTableLikeField(props, 'anchor'), readTableLikeField, isTableLike)
        local alpha = tonumber(readTableLikeField(props, 'alpha')) or 1
        if sizeX ~= nil and sizeY ~= nil and positionX ~= nil and positionY ~= nil
            and anchorX ~= nil and anchorY ~= nil and alpha > 0 then
            local texturePath = readTooltipTexturePath(node)
            if type(texturePath) == 'string' and texturePath ~= '' then
                local normalizedPath = string.lower(texturePath:gsub('\\', '/'))
                if normalizedPath:find('textures/sunsdusk/arrowleft', 1, true) ~= nil
                    or normalizedPath:find('textures/sunsdusk/arrowright', 1, true) ~= nil then
                    out.texture = texturePath
                    out.color = progressBarColorStringForHex(tryColorHex(readTableLikeField(props, 'color')))
                    out.alpha = math.max(0, math.min(1, alpha))
                    out.sizeX = math.max(0, sizeX)
                    out.sizeY = math.max(0, sizeY)
                    out.positionX = positionX
                    out.positionY = positionY
                    out.anchorX = anchorX
                    out.anchorY = anchorY
                    return
                end
            end

            local looksLikeArrow = math.abs(sizeX - sizeY) <= 1.5
                and sizeX > 0 and sizeY > 0
                and math.abs(anchorY - 0.5) <= 0.01
                and (math.abs(anchorX) <= 0.01 or math.abs(anchorX - 1) <= 0.01)
            if looksLikeArrow then
                out.color = progressBarColorStringForHex(tryColorHex(readTableLikeField(props, 'color')))
                out.alpha = math.max(0, math.min(1, alpha))
                out.sizeX = math.max(0, sizeX)
                out.sizeY = math.max(0, sizeY)
                out.positionX = positionX
                out.positionY = positionY
                out.anchorX = anchorX
                out.anchorY = anchorY
                out.needsTextureResolution = true
                return
            end
        end
    end

    forEachContentChild(node, readTableLikeField, isTableLike, function(child)
        collectTemperatureArrow(child, out, readTableLikeField, isTableLike, tryColorHex, readTooltipTexturePath, visited)
    end)
end

local function extractTemperatureDisplayValue(value, flattenTooltipText, readTableLikeField, isTableLike)
    local displayValue = flattenTooltipText(value)
    if type(displayValue) == 'string' and displayValue ~= '' then
        return displayValue
    end

    local found = nil
    local function visit(node, visited)
        if found ~= nil or not isTableLike(node) or visited[node] then
            return
        end
        visited[node] = true

        local props = readTableLikeField(node, 'props')
        local text = readTableLikeField(node, 'text')
        if type(text) ~= 'string' or text == '' then
            text = readTableLikeField(props, 'text')
        end
        if type(text) == 'string' and string.find(text, '>', 1, true) ~= nil then
            found = text
            return
        end

        forEachContentChild(node, readTableLikeField, isTableLike, function(child)
            visit(child, visited)
        end)
    end

    visit(value, {})
    if type(found) == 'string' then
        return found
    end
    return ''
end

local function extractTemperatureRow(value, flattenTooltipText, readTableLikeField, isTableLike, tryColorHex, readTooltipTexturePath)
    if not isTableLike(value) then
        return nil
    end

    local props = readTableLikeField(value, 'props')
    local size = readTableLikeField(props, 'size')
    local rootWidth, rootHeight = readVector2Numbers(size, readTableLikeField, isTableLike)
    if rootWidth == nil or rootWidth <= 0 or rootHeight == nil or rootHeight <= 0 then
        return nil
    end

    local displayValue = extractTemperatureDisplayValue(value, flattenTooltipText, readTableLikeField, isTableLike)

    local segments = {}
    collectTemperatureSegments(value, rootWidth, segments, readTableLikeField, isTableLike, {})

    if #segments > 0 then
        table.sort(segments, function(a, b)
            return a.score > b.score
        end)
    end

    local primary = segments[1] or {
        normalized = 0,
        alpha = 1,
        score = 0,
    }
    local overlay = nil
    for i = 2, #segments do
        if math.abs(segments[i].normalized - primary.normalized) > 0.001 then
            overlay = segments[i]
            break
        end
    end

    local currentTemp, targetTemp = tostring(displayValue):match('^%s*([%+%-]?%d+)%s*[^%d%-+>]*>%s*([%+%-]?%d+)')
    if currentTemp ~= nil and targetTemp ~= nil and overlay ~= nil then
        currentTemp = tonumber(currentTemp)
        targetTemp = tonumber(targetTemp)
        if currentTemp ~= nil and targetTemp ~= nil then
            local low = math.min(primary.normalized, overlay.normalized)
            local high = math.max(primary.normalized, overlay.normalized)
            if currentTemp <= targetTemp then
                primary.normalized = low
                overlay.normalized = high
            else
                primary.normalized = high
                overlay.normalized = low
            end
        end
    end

    local markers = {}
    collectTemperatureMarkers(value, markers, readTableLikeField, isTableLike, {})
    table.sort(markers)

    local bottomOverlays = {}
    collectTemperatureBottomOverlays(value, bottomOverlays, readTableLikeField, isTableLike, tryColorHex, {})

    local arrow = {}
    collectTemperatureArrow(value, arrow, readTableLikeField, isTableLike, tryColorHex, readTooltipTexturePath, {})
    if (type(arrow.texture) ~= 'string' or arrow.texture == '') and arrow.needsTextureResolution
        and currentTemp ~= nil and targetTemp ~= nil then
        local tempDiff = math.abs(targetTemp - currentTemp)
        local heating = targetTemp > currentTemp
        local strong = tempDiff > 10
        arrow.texture = heating
            and (strong and 'textures/SunsDusk/arrowRight2.png' or 'textures/SunsDusk/arrowRight.png')
            or (strong and 'textures/SunsDusk/arrowLeft2.png' or 'textures/SunsDusk/arrowLeft.png')
    end
    arrow.needsTextureResolution = nil

    return {
        base = math.floor(primary.normalized * 100),
        modified = math.floor(primary.normalized * 100),
        progress = math.max(0, math.min(1, primary.normalized)),
        maxLevel = 100,
        showProgress = true,
        displayValue = displayValue,
        progressBarSkin = 'MW_Progress_Red',
        progressBarColor = progressBarColorStringForHex('be6e1e'),
        progressBarTexture = SUNS_DUSK_TEMP_TEXTURE,
        progressBarOverlay = overlay and overlay.normalized or nil,
        progressBarOverlayAlpha = overlay and overlay.alpha or nil,
        progressBarArrow = (type(arrow.texture) == 'string' and arrow.texture ~= '') and arrow or nil,
        progressBarMarkers = markers,
        progressBarBottomOverlays = bottomOverlays,
    }
end

function M.patchExternalSweRow(context)
    if type(context) ~= 'table' then
        return nil
    end

    local sectionId = tostring(context.sectionId or '')
    local lineId = tostring(context.lineId or '')
    local row = context.row
    if type(row) ~= 'table' or sectionId ~= SUNS_DUSK_SECTION then
        return row
    end

    local readTableLikeField = context.readTableLikeField
    local flattenTooltipText = context.flattenTooltipText
    local isTableLike = context.isTableLike
    local tryColorHex = context.tryColorHex
    local readTooltipTexturePath = context.readTooltipTexturePath
    if type(readTableLikeField) ~= 'function' or type(flattenTooltipText) ~= 'function'
        or type(isTableLike) ~= 'function' or type(tryColorHex) ~= 'function'
        or type(readTooltipTexturePath) ~= 'function' then
        return row
    end

    if lineId == SUNS_DUSK_TEMP_LINE then
        local patched = extractTemperatureRow(
            context.value, flattenTooltipText, readTableLikeField, isTableLike, tryColorHex, readTooltipTexturePath)
        if type(patched) == 'table' then
            for key, value in pairs(patched) do
                row[key] = value
            end
        end
        return row
    end

    local progress = extractStandardProgress(context.value, readTableLikeField, tryColorHex)
    if type(progress) == 'table' then
        for key, value in pairs(progress) do
            row[key] = value
        end
    end

    local iconPath, iconBackground, iconColor, iconBackgroundColor
        = resolveSunsDuskNeedIcon(lineId, context.value, readTableLikeField, tryColorHex)
    if type(iconPath) == 'string' and iconPath ~= '' then
        row.icon = iconPath
        row.iconBackground = iconBackground or ''
        row.iconColor = iconColor or row.iconColor
        row.iconBackgroundColor = iconBackgroundColor or row.iconBackgroundColor
    end

    return row
end

return M
