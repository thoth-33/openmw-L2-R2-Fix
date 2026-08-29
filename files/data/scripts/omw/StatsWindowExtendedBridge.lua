local core = require('openmw.core') local self = require('openmw.self') local util = require('openmw.util') local I
    = require('openmw.interfaces') local storage = require('openmw.storage')

            local function
            gmstString(key, fallback)
local ok,
    value
    = pcall(core.getGMST, key) if ok and type(value) == 'string' and value ~= '' then return value end return fallback
    or key end

        local function
        colorFromGMST(key, fallback)
    local ok, colorString = pcall(core.getGMST, key)
    if not ok or type(colorString) ~= 'string' then
        return fallback
    end

    local channelValues = {}
    for numberString in colorString:gmatch('([^,]+)') do
        if #channelValues == 3 then
            break
        end
        local number = tonumber(numberString:match('^%s*(.-)%s*$'))
        if number then
            table.insert(channelValues, number / 255)
        end
    end

    if #channelValues < 3 then
        return fallback
    end

    return util.color.rgb(table.unpack(channelValues))
end

local function readTableLikeField(value, key)
    local nodeType
        = type(value) if nodeType == 'table' then return value[key] end if nodeType == 'userdata' then local okField,
        field = pcall(function() return value[key] end) if okField then return field end end return nil end

local function forEachTableLikeEntry(value, callback)
    local seenKeys = {}
    pcall(function()
        for key, child in ipairs(value) do
            seenKeys[key] = true
            callback(child, key)
        end
    end)
    pcall(function()
        for key, child in pairs(value) do
            if not seenKeys[key] then
                callback(child, key)
            end
        end
    end)
end

            local function
            wrapTooltipColor(text, colorTokenOrHex) if type (text) ~= 'string'
        or text == '' then return text end if type (colorTokenOrHex) ~= 'string'
        or colorTokenOrHex == '' then return text end return string.format(
               '#{fontcolourhtml=%s}%s#{fontcolourhtml=normal}', colorTokenOrHex, text) end

                                  local function
                                  styleTooltipTextFromNode(node, text) if type (text) ~= 'string'
        or text == '' then return text end

                local template
        = readTableLikeField(node, 'template') if type (template) == 'string' then local lowered
        = string.lower(template) if string.find(lowered, 'textheader', 1, true) ~= nil then return wrapTooltipColor(
            text, 'header') end end

            local nodeName
        = readTableLikeField(node, 'name') if type (nodeName) == 'string' then local loweredName
        = string.lower(nodeName) if loweredName == 'header'
        or loweredName
            == 'title' then return wrapTooltipColor(text, 'header') end end

            return text end

                local function
                pushTooltipParagraphBreak(out)
    local hasText = false
    for i = #out, 1, -1 do
        local part = out[i]
        if type(part) == 'string' and part ~= '' then
            hasText = true
            break
        end
    end
    if not hasText then
        return
    end
    if #out == 0 or out[#out] ~= '' then
        table.insert(out, '')
    end
end

local function isTooltipParagraphBreakNode(node)
    local breakFlag = readTableLikeField(node, '__omw_sw_paragraph_break') if breakFlag
        == true then return true end

            local name
        = readTableLikeField(node, 'name') if type (name) == 'string'
        and string.lower(name)
            == 'padding' then return true end

                local template
        = readTableLikeField(node, 'template') if type (template) == 'string'
        and string.find(string.lower(template), 'padding', 1, true) ~= nil then return true end

    -- External SWE's BASE.padding() has no name or marker. It is a container
    -- with three layout children: a sized leading edge, a slotted center, and
    -- a sized trailing edge. Recognize that shape so mod-added row spacing is
    -- not discarded while flattening the Lua UI tree.
    local content = readTableLikeField(node, 'content')
    local first = readTableLikeField(content, 1)
    local middle = readTableLikeField(content, 2)
    local last = readTableLikeField(content, 3)
    local firstProps = readTableLikeField(first, 'props')
    local middleProps = readTableLikeField(middle, 'props')
    local middleExternal = readTableLikeField(middle, 'external')
    local lastProps = readTableLikeField(last, 'props')
    local firstSize = readTableLikeField(firstProps, 'size')
    local sizeX = tonumber(readTableLikeField(firstSize, 'x')) or 0
    local sizeY = tonumber(readTableLikeField(firstSize, 'y')) or 0
    if (sizeX > 0 or sizeY > 0) and readTableLikeField(middleExternal, 'slot') == true
        and readTableLikeField(middleProps, 'position') ~= nil
        and readTableLikeField(middleProps, 'relativeSize') ~= nil
        and readTableLikeField(lastProps, 'position') ~= nil
        and readTableLikeField(lastProps, 'relativePosition') ~= nil
        and readTableLikeField(lastProps, 'size') ~= nil then
        return true
    end

        return false end

            local function
            collectTooltipTextParts(node, out, visited) if type (node)
        == 'string' then local trimmed
        = node : gsub('^%s+', '')
        : gsub('%s+$', '') if trimmed ~= '' then table.insert(out, trimmed) end return end

                                              local valueType
        = type(
            node) if valueType ~= 'table' and valueType ~= 'userdata' then return end if visited[node] then return end
            visited[node]
        = true

        if isTooltipParagraphBreakNode (node) then
        pushTooltipParagraphBreak(out)
    end

        local nodeText
        = readTableLikeField(node, 'text') if type (nodeText) == 'string' and nodeText ~= '' then
        collectTooltipTextParts(styleTooltipTextFromNode(node, nodeText), out, visited) else collectTooltipTextParts(
            nodeText, out, visited) end
        collectTooltipTextParts(readTableLikeField(node, 'string'), out, visited)

    local props = readTableLikeField(node, 'props')
    local propsText = readTableLikeField(props, 'text')
    if type(propsText) == 'string' and propsText ~= '' then
        collectTooltipTextParts(styleTooltipTextFromNode(node, propsText), out, visited)
    else
        collectTooltipTextParts(propsText, out, visited)
    end

    local content = readTableLikeField(node, 'content')
    if type(content) == 'table' or type(content) == 'userdata' then
        forEachTableLikeEntry(content, function(child)
            collectTooltipTextParts(child, out, visited)
        end)
    end
end

local function flattenTooltipText(node)
    local parts = {}
    local ok = pcall(collectTooltipTextParts, node, parts, {})
    if not ok or #parts == 0 then
        return ''
    end

    local normalized = {}
    for _, part in ipairs(parts) do
        if type(part) == 'string' then
            if part == '' then
                if #normalized > 0 and normalized[#normalized] ~= '' then
                    table.insert(normalized, '')
                end
            else
                table.insert(normalized, part)
            end
        end
    end

    while #normalized > 0 and normalized[1] == '' do
        table.remove(normalized, 1)
    end
    while #normalized > 0 and normalized[#normalized] == '' do
        table.remove(normalized, #normalized)
    end

    if #normalized == 0 then
        return ''
    end
    return table.concat(normalized, '\n')
end

local collectTooltipProgressBars

local function extractTooltipProgressBars(node)
    local bars = {} local ok = pcall(collectTooltipProgressBars, node, bars, {}) if not ok then return {}
    end
    return bars
end

collectTooltipProgressBars = function(node, out, visited)
    local valueType = type(node)
    if valueType ~= 'table' and valueType ~= 'userdata' then
        return
    end
    if visited[node] then
        return
    end
    visited[node] = true

    local progressDef = readTableLikeField(node, '__omw_sw_progress')
    if type(progressDef) == 'table' or type(progressDef) == 'userdata' then
        local value = tonumber(readTableLikeField(progressDef, 'value'))
        local maxValue = tonumber(readTableLikeField(progressDef, 'maxValue'))
        local label = readTableLikeField(progressDef, 'label')
        if value ~= nil and maxValue ~= nil then
            table.insert(out, {
                value = value,
                maxValue = maxValue,
                label = type(label) == 'string' and label or '',
            })
        end
    end

    local function parseProgressText(text)
        if type(text) ~= 'string' then
            return nil, nil
        end
        local left, right = text:match('^%s*([%+%-]?%d+)%s*/%s*([%+%-]?%d+)%s*$')
        if left == nil or right == nil then
            return nil, nil
        end
        return tonumber(left), tonumber(right)
    end

    local nodeName = readTableLikeField(node, 'name')
    if type(nodeName) == 'string' and nodeName == 'value' then
        local contentNode = readTableLikeField(node, 'content')
        if type(contentNode) == 'table' or type(contentNode) == 'userdata' then
            local value
            local maxValue
            local okChildren = pcall(function()
                forEachTableLikeEntry(contentNode, function(child)
                    if value ~= nil and maxValue ~= nil then
                        return
                    end
                    local childProps = readTableLikeField(child, 'props')
                    if type(childProps) == 'table' or type(childProps) == 'userdata' then
                        local parsedValue, parsedMax = parseProgressText(readTableLikeField(childProps, 'text'))
                        if parsedValue ~= nil and parsedMax ~= nil then
                            value = parsedValue
                            maxValue = parsedMax
                        end
                    end
                end)
            end)
            if okChildren and value ~= nil and maxValue ~= nil then
                table.insert(out, {
                    value = value,
                    maxValue = maxValue,
                    label = '',
                })
            end
        end
    end

    local props = readTableLikeField(node, 'props')
    if type(props) == 'table' or type(props) == 'userdata' then
        local propsProgress = readTableLikeField(props, '__omw_sw_progress')
        if type(propsProgress) == 'table' or type(propsProgress) == 'userdata' then
            local value = tonumber(readTableLikeField(propsProgress, 'value'))
            local maxValue = tonumber(readTableLikeField(propsProgress, 'maxValue'))
            local label = readTableLikeField(propsProgress, 'label')
            if value ~= nil and maxValue ~= nil then
                table.insert(out, {
                    value = value,
                    maxValue = maxValue,
                    label = type(label) == 'string' and label or '',
                })
            end
        end
    end

    local content = readTableLikeField(node, 'content')
    if type(content) == 'table' or type(content) == 'userdata' then
        forEachTableLikeEntry(content, function(child)
            collectTooltipProgressBars(child, out, visited)
        end)
    end
end

local Colors = util.makeStrictReadOnly({
    -- UI-compatible palette (color objects) matching SWE shape.
    DEFAULT = colorFromGMST('fontcolor_color_normal', util.color.rgb(1, 1, 1)),
    DEFAULT_LIGHT = colorFromGMST('fontcolor_color_normal_over', util.color.rgb(1, 1, 1)),
    DEFAULT_PRESSED = colorFromGMST('fontcolor_color_normal_pressed', util.color.rgb(1, 1, 1)),
    ACTIVE = colorFromGMST('fontcolor_color_active', util.color.rgb(1, 1, 1)),
    ACTIVE_LIGHT = colorFromGMST('fontcolor_color_active_over', util.color.rgb(1, 1, 1)),
    ACTIVE_PRESSED = colorFromGMST('fontcolor_color_active_pressed', util.color.rgb(1, 1, 1)),
    BAR_HEALTH = colorFromGMST('fontcolor_color_health', util.color.rgb(1, 0, 0)),
    BAR_MAGIC = colorFromGMST('fontcolor_color_magic', util.color.rgb(0.35, 0.45, 1)),
    BAR_FATIGUE = colorFromGMST('fontcolor_color_fatigue', util.color.rgb(0.3, 0.9, 0.3)),
    POSITIVE = colorFromGMST('fontcolor_color_positive', util.color.rgb(0.2, 1, 0.2)),
    DAMAGED = colorFromGMST('fontcolor_color_negative', util.color.rgb(1, 0.2, 0.2)),
    BACKGROUND = colorFromGMST('fontcolor_color_background', util.color.rgb(0, 0, 0)),
    WHITE = util.color.rgb(1, 1, 1),
    GRAY = util.color.rgb(0.5, 0.5, 0.5),
    DARK_GRAY = util.color.rgb(0.25, 0.25, 0.25),
    BLACK = util.color.rgb(0, 0, 0),
    CYAN = util.color.rgb(0, 1, 1),
    YELLOW = util.color.rgb(1, 1, 0),
    RED = util.color.rgb(1, 0, 0),
    DARK_RED = util.color.rgb(0.5, 0, 0),
    RED_DESAT = util.color.rgb(0.7, 0.3, 0.3),
    DARK_RED_DESAT = util.color.rgb(0.3, 0.05, 0.05),
    -- Legacy alias used by some integrations.
    HEADER = colorFromGMST('fontcolor_color_normal_over', util.color.rgb(1, 1, 1)),
})

local Constants = util.makeStrictReadOnly({
    NIL = '%!nil!%',
    Panes = util.makeStrictReadOnly({
        LEFT = 'leftPane',
        RIGHT = 'rightPane',
    }),
    DefaultBoxes = util.makeStrictReadOnly({
        HEALTH_BOX = 'healthStatsBox',
        LEVEL_BOX = 'levelStatsBox',
        ATTRIBUTES_BOX = 'attributesBox',
        -- Compatibility alias expected by some integrations.
        ATTRIBUTE_BOX = 'attributesBox',
        LEFT_FACTION_BOX = 'leftFactionBox',
        RIGHT_SCROLL_BOX = 'rightScrollBox',
    }),
    DefaultSections = util.makeStrictReadOnly({
        HEALTH_STATS = 'healthStats',
        LEVEL_STATS = 'levelStats',
        ATTRIBUTES = 'attributes',
        MAJOR_SKILLS = 'majorSkills',
        MINOR_SKILLS = 'minorSkills',
        MISC_SKILLS = 'miscSkills',
        FACTION = 'faction',
        BIRTHSIGN = 'birthSign',
        REPUTATION = 'reputation',
        BOUNTY = 'bounty',
    }),
    DefaultLines = util.makeStrictReadOnly({
        HEALTH = 'health',
        MAGICKA = 'magicka',
        FATIGUE = 'fatigue',
        LEVEL = 'level',
        RACE = 'race',
        CLASS = 'class',
        REPUTATION = 'reputation',
        BOUNTY = 'bounty',
    }),
    Placement = util.makeStrictReadOnly({
        AFTER = 1,
        BEFORE = 2,
        TOP = 3,
        BOTTOM = 4,
    }),
    Sort = util.makeStrictReadOnly({
        ADDED_ORDER = 1,
        LABEL_ASC = 2,
        LABEL_DESC = 3,
    }),
    LineType = util.makeStrictReadOnly({
        STRING = 'string',
        PROGRESS_BAR = 'progressBar',
        CUSTOM = 'custom',
    }),
    TrackedStats = util.makeStrictReadOnly({
        REPUTATION = 'SW_PCRep',
        BOUNTY = 'bounty',
        FACTIONS = 'factions',
        BIRTHSIGN = 'sign',
        CLASS = 'class',
    }),
    Events = util.makeStrictReadOnly({
        WINDOW_SHOWN = 'StatsWindow_Shown',
        WINDOW_HIDDEN = 'StatsWindow_Hidden',
    }),
    Strings = util.makeStrictReadOnly({
        HEALTH = gmstString('sHealth', 'Health'),
        HEALTH_DESC = gmstString('sHealthDesc', ''),
        MAGICKA = gmstString('sMagic', 'Magicka'),
        MAGICKA_DESC = gmstString('sMagDesc', ''),
        FATIGUE = gmstString('sFatigue', 'Fatigue'),
        FATIGUE_DESC = gmstString('sFatDesc', ''),
        LEVEL = gmstString('sLevel', 'Level'),
        LEVEL_PROGRESS = gmstString('sLevelProgress', 'Level Progress'),
        RACE = gmstString('sRace', 'Race'),
        CLASS = gmstString('sClass', 'Class'),
        SPEC = gmstString('sSpecialization', 'Specialization'),
        SPEC_COMBAT = gmstString('sSpecializationCombat', 'Combat'),
        SPEC_MAGIC = gmstString('sSpecializationMagic', 'Magic'),
        SPEC_STEALTH = gmstString('sSpecializationStealth', 'Stealth'),
        MAJOR_SKILLS = gmstString('sSkillClassMajor', 'Major Skills'),
        MINOR_SKILLS = gmstString('sSkillClassMinor', 'Minor Skills'),
        MISC_SKILLS = gmstString('sSkillClassMisc', 'Misc Skills'),
        SKILL = gmstString('sSkill', 'Skill'),
        SKILL_PROGRESS = gmstString('sSkillProgress', 'Skill Progress'),
        SKILL_MAX_REACHED = gmstString('sSkillMaxReached', ''),
        GOVERNING_ATTRIBUTE = gmstString('sGoverningAttribute', 'Governing Attribute'),
        FACTION = gmstString('sFaction', 'Faction'),
        EXPELLED = gmstString('sExpelled', 'Expelled'),
        NEXT_RANK = gmstString('sNextRank', ''),
        FAVORITE_SKILLS = gmstString('sFavoriteSkills', ''),
        NEED_ONE_SKILL = gmstString('sNeedOneSkill', ''),
        NEED_TWO_SKILLS = gmstString('sNeedTwoSkills', ''),
        AND = gmstString('sAnd', 'and'),
        BIRTH_SIGN = gmstString('sBirthSign', 'Birthsign'),
        REPUTATION = gmstString('sReputation', 'Reputation'),
        REPUTATION_DESC = gmstString('sSkillsMenuReputationHelp', ''),
        BOUNTY = gmstString('sBounty', 'Bounty'),
        BOUNTY_DESC = gmstString('sCrimeHelp', ''),
        TYPE_SPELL = gmstString('sTypeSpell', 'Spell'),
        TYPE_ABILITY = gmstString('sTypeAbility', 'Ability'),
        TYPE_POWER = gmstString('sTypePower', 'Power'),
    }),
    Colors = Colors,
})

local externalSweTweaksSettings = storage.playerSection('Settings/StatsWindow/3_Tweaks')

local Templates = util.makeStrictReadOnly({
    BASE = util.makeStrictReadOnly({
        textHeader = 'swe.base.textHeader',
        textNormal = 'swe.base.textNormal',
        textParagraph = 'swe.base.textParagraph',
        padding = function(size)
            local amount = tonumber(size) or 0
            return {
                name = 'padding',
                props = { size = util.vector2(0, amount) },
                __omw_sw_paragraph_break = true,
            }
        end,
    }),
    STATS = util.makeStrictReadOnly({
    TEXT_SIZE = 16,
        LINE_HEIGHT = 18,
        progressBar = function(props)
            local value = type(props) == 'table' and tonumber(props.value) or 0
            local maxValue = type(props) == 'table' and tonumber(props.maxValue) or 0
            local label = type(props) == 'table' and tostring(props.label or '') or ''
            return {
                props = props,
                __omw_sw_progress = {
                    value = value,
                    maxValue = maxValue,
                    label = label,
                },
            }
        end,
        levelProgressBar = function(value, maxValue, props)
            local current = tonumber(value) or 0
            local maxv = tonumber(maxValue) or 0
            return {
                text = string.format('%d / %d', math.floor(current), math.floor(maxv)),
                props = props,
                value = current,
                maxValue = maxv,
                __omw_sw_progress = {
                    value = current,
                    maxValue = maxv,
                    label = Constants.Strings.LEVEL_PROGRESS,
                },
            }
        end,
        tooltip = function(_, content, kind)
            local text = flattenTooltipText(content)
            if text == '' and kind == 'level' then
                text = Constants.Strings.LEVEL_PROGRESS
            end
            local progressBars = extractTooltipProgressBars(content)
            return {
                text = text,
                content = content,
                kind = kind,
                __omw_sw_tooltip_meta = {
                    kind = kind,
                    progressBars = progressBars,
                },
            }
        end,
    }),
})

local function tryColorHex(color)
    if type(color) ~= 'userdata' then
        return nil
    end
    local okHex, hex = pcall(function()
        return color:asHex()
    end)
    if okHex and type(hex) == 'string' and hex ~= '' then
        return string.lower(hex)
    end
    return nil
end

local LABEL_COLOR_TOKEN_BY_HEX = {}
local function addLabelColorToken(color, token)
    local hex = tryColorHex(color) if hex ~= nil then LABEL_COLOR_TOKEN_BY_HEX[hex] = token end end

    addLabelColorToken(Colors.DEFAULT, 'default') addLabelColorToken(Colors.DEFAULT_LIGHT, 'default_light')
        addLabelColorToken(Colors.DEFAULT_PRESSED, 'default_pressed') addLabelColorToken(Colors.ACTIVE, 'active')
            addLabelColorToken(Colors.ACTIVE_LIGHT, 'active_light')
                addLabelColorToken(Colors.ACTIVE_PRESSED, 'active_pressed')
                    addLabelColorToken(Colors.POSITIVE, 'positive') addLabelColorToken(Colors.DAMAGED, 'damaged')
                        addLabelColorToken(Colors.HEADER, 'header')

                            local function
                            buildHeaderTooltip(title, description, subDescription)
    local titleText = tostring(title or '') local descriptionText = tostring(description or '') local subDescriptionText
        = tostring(subDescription or '')

            local blocks
        = {} if titleText ~= '' then table.insert(blocks, titleText) end if descriptionText ~= '' then table.insert(
            blocks, descriptionText) end if subDescriptionText ~= '' then table.insert(blocks, subDescriptionText) end

                                                                   return { text = table.concat(blocks, '\n\n') } end

                                                                       local TooltipBuilders
        = util.makeStrictReadOnly({
              TEXT = function(args) if type (args) ~= 'table' then return { text = '' } end return { text
                  = tostring(args.text or '') } end,
              HEADER = function(title, description, subDescription) return buildHeaderTooltip(
                  title, description, subDescription) end,
              ICON = function(args) if type (args) ~= 'table' then return { text = '' } end local tooltip
                  = buildHeaderTooltip(args.title or '', args.subtitle or '', args.description or '') local icon
                  = type(args.icon) == 'table' and args.icon or {} tooltip.icon = icon tooltip.__omw_sw_tooltip_meta
                  = {
                      icon = icon,
                      iconPath = icon.fgr,
                      iconBackground = icon.bgr,
                      iconColor = icon.fgrColor,
                      iconBackgroundColor = icon.bgrColor,
                  } return tooltip end,
              LEVEL = function() return { text = Constants.Strings.LEVEL_PROGRESS } end,
              SKILL = function(args) if type (args) ~= 'table' then return { text = '' } end local title
                  = tostring(args.title or '') local subtitle = tostring(args.subtitle or '') local description
                  = tostring(args.description or '') local currentValue = tonumber(args.currentValue) local maxValue
                  = tonumber(args.maxValue) local progress = tonumber(args.progress) local rows
                  = {} if title ~= '' then table.insert(rows, title) end if subtitle ~= '' then table.insert(rows,
                      subtitle) end if description ~= '' then table
                                                           .insert(rows, description)
                                                               end if currentValue then table.insert(rows,
                                                                   string.format('%s: %d', Constants.Strings.SKILL,
                                                                       math.floor(currentValue))) end if progress
                  and maxValue then table.insert(rows,
                      string.format('%s: %d / %d', Constants.Strings.SKILL_PROGRESS, math.floor(progress * maxValue),
                          math.floor(maxValue))) end return { text = table.concat(rows, '\n\n') } end,
              FACTION = function(record) if type (record) ~= 'table' then return { text
                  = Constants.Strings.FACTION } end return buildHeaderTooltip(record.name or Constants.Strings.FACTION,
                  record.description or '') end,
              BIRTHSIGN = function(record) if type (record) ~= 'table' then return { text
                  = Constants.Strings.BIRTH_SIGN } end return buildHeaderTooltip(record.name
                      or Constants.Strings.BIRTH_SIGN,
                  record.description or '') end,
          })

local boxes = {}
local sections = {}
local lines = {}
local lineKeyToId = {}
local lineCount = 0
local orderCounter = 0
local defaultsSeeded = false
local SECTION_INDENT_PX = 12
local MAX_TRANSLATED_LINES = 512
local ensureDefaultLayout
local ENABLE_TRANSLATED_LABEL_COLORS = true
local defaultSeedingInProgress = false
local hasExternalStatsWindowExtender
local onLoad
local onUpdate
local markDirty
local collectSkillFrameworkRows
local collectRows
local buildSignature
local removeMirroredSkillFrameworkRows
local wrappedTooltipBuilders
local wrappedIconTooltipBuilder

        local function
        isTableLike(value)
    local valueType = type(value) return valueType == 'table'
        or valueType
            == 'userdata' end

local function writeTableLikeField(value, key, fieldValue)
    local valueType = type(value)
    if valueType == 'table' then
        value[key] = fieldValue
        return true
    end
    if valueType == 'userdata' then
        local ok = pcall(function()
            value[key] = fieldValue
        end)
        return ok
    end
    return false
end

local function attachTooltipIconMeta(result, params)
    if not isTableLike(result) or type(params) ~= 'table' or type(params.icon) ~= 'table' then
        return result
    end

    local icon = params.icon
    local meta = readTableLikeField(result, '__omw_sw_tooltip_meta')
    if not isTableLike(meta) then
        meta = {}
        writeTableLikeField(result, '__omw_sw_tooltip_meta', meta)
    end

    meta.icon = meta.icon or icon
    meta.iconPath = meta.iconPath or icon.fgr
    meta.iconBackground = meta.iconBackground or icon.bgr
    meta.iconColor = meta.iconColor or icon.fgrColor
    meta.iconBackgroundColor = meta.iconBackgroundColor or icon.bgrColor

    return result
end

local function isWindowVisible(windowId)
    local uiInterface = I.UI
    if not isTableLike(uiInterface) or type(uiInterface.isWindowVisible) ~= 'function' then
        return false
    end
    local ok, visible = pcall(uiInterface.isWindowVisible, windowId)
    return ok and visible == true
end

local function isRelevantWindowVisible()
    local windowIds = { 'Stats' }

    local uiInterface = I.UI
    local okWindowTable, windowTable = pcall(function()
        if isTableLike(uiInterface) then
            return uiInterface.WINDOW
        end
        return nil
    end)
    if okWindowTable and isTableLike(windowTable) then
        local function maybeWindowName(key)
            local okValue, value = pcall(function()
                return windowTable[key]
            end)
            if okValue and type(value) == 'string' and value ~= '' then
                return value
            end
            return nil
        end

        local resolved = {}
        local function addWindow(id)
            if type(id) ~= 'string' or id == '' then
                return
            end
            for _, existing in ipairs(resolved) do
                if existing == id then
                    return
                end
            end
            table.insert(resolved, id)
        end

        addWindow(maybeWindowName('Stats') or 'Stats')
        windowIds = resolved
    end

    for _, windowId in ipairs(windowIds) do
        if type(windowId) == 'string' and isWindowVisible(windowId) then
            return true
        end
    end
    return false
end

                local function
                nextOrder() orderCounter
        = orderCounter
        + 1 return orderCounter end

            local function
            resetBridgeState() boxes
        = {} sections = {} lines = {} lineKeyToId = {} lineCount = 0 orderCounter = 0 defaultsSeeded
        = false defaultSeedingInProgress = false end

            local function
            getLineDedupKey(
                sectionId, args) if type (args) ~= 'table' then return nil end if type (args.label) ~= 'string'
        or args.label == '' then return nil end return tostring(sectionId)..'\31'..args.label end

local function compactLineState()
    local rebuiltKeys = {}
    local recomputedCount = 0
    for id, line in pairs(lines) do
        if type(line) == 'table' then
            recomputedCount = recomputedCount + 1
            local key = getLineDedupKey(line.sectionId, line.args)
            if key ~= nil then
                rebuiltKeys[key] = id
            end
        end
    end
    lineKeyToId = rebuiltKeys
    lineCount = recomputedCount
end

                             local function
                             getOrCreateBox(boxId)
    local box = boxes[boxId] if not box then box
        = { id = boxId, pane = 'right', placement = 'bottom', order = nextOrder() } if boxId
            == Constants.DefaultBoxes.HEALTH_BOX
        or boxId == Constants.DefaultBoxes.LEVEL_BOX or boxId == Constants.DefaultBoxes.ATTRIBUTES_BOX
        or boxId == Constants.DefaultBoxes.LEFT_FACTION_BOX then box.pane
        = 'left' end boxes[boxId] = box end return box end

            local function
            getOrCreateSection(sectionId)
    local section = sections[sectionId]
    if not section then
        local defaultBoxId = Constants.DefaultBoxes.RIGHT_SCROLL_BOX
        if sectionId == Constants.DefaultSections.HEALTH_STATS then
            defaultBoxId = Constants.DefaultBoxes.HEALTH_BOX
        elseif sectionId == Constants.DefaultSections.LEVEL_STATS then
            defaultBoxId = Constants.DefaultBoxes.LEVEL_BOX
        elseif sectionId == Constants.DefaultSections.ATTRIBUTES then
            defaultBoxId = Constants.DefaultBoxes.ATTRIBUTES_BOX
        end

        section = {
            id = sectionId,
            boxId = defaultBoxId,
            header = sectionId,
            placement = 'bottom',
            order = nextOrder(),
        }
        sections[sectionId] = section
    end
    return section
end

local function normalizePane(pane)
    if type(pane) ~= 'string' then
        return 'right'
    end
    local lowered = string.lower(pane)
    if lowered == 'left' or lowered == 'leftpane' then
        return 'left'
    end
    return 'right'
end

local function normalizePlacement(placement, target)
    if type(placement) == 'string' and string.lower(placement) == 'middle' then
        return 'middle'
    end

    if type(placement) == 'number' then
        if placement == Constants.Placement.TOP or placement == Constants.Placement.BEFORE then
            return 'top'
        end
        return 'bottom'
    end
    if type(placement) == 'string' then
        local lowered = string.lower(placement)
        if lowered == 'top' or lowered == 'before' then
            return 'top'
        end
        if lowered == 'bottom' or lowered == 'after' then
            return 'bottom'
        end
    end
    return 'bottom'
end

local function normalizeIndentValue(value, defaultWhenTrue)
    if type(value) == 'number' then
        return math.max(0, math.floor(value))
    end
    if type(value) == 'boolean' then
        if value then
            return math.max(0, math.floor(defaultWhenTrue or SECTION_INDENT_PX))
        end
        return 0
    end
    return nil
end

local function resolveLineIndent(lineIndent, sectionIndent, nestingLevel)
    local level = math.max(0, math.floor(tonumber(nestingLevel) or 0)) local baseIndent
        = level* SECTION_INDENT_PX local explicitLineIndent
        = normalizeIndentValue(lineIndent, SECTION_INDENT_PX) if explicitLineIndent ~= nil then return baseIndent
        + explicitLineIndent end local sectionIndentPx
        = normalizeIndentValue(sectionIndent, SECTION_INDENT_PX) if sectionIndentPx ~= nil then return baseIndent
            + sectionIndentPx end return baseIndent end

                local function
                normalizeLabelColor(value) if not ENABLE_TRANSLATED_LABEL_COLORS then return nil end if type (value)
        == 'string' then return value end if type (value) == 'userdata' then local hex
        = tryColorHex(value) if hex ~= nil then local token
        = LABEL_COLOR_TOKEN_BY_HEX[hex] if token ~= nil then return token end
            -- Fallback token keeps text visible even when no canonical token exists.
            return 'default' end end return nil end

                                                                 local function
                                                                 addBoxToPane(boxId, pane, params)
    local box = getOrCreateBox(boxId) box.pane = normalizePane(pane) if type (params) == 'table'
        and type(params.placement) == 'table' and params.placement.type ~= nil then box.placement
        = normalizePlacement(params.placement.type, params.placement.target) end markDirty() end

            local function
            addSectionToBox(sectionId, boxIdOrArgs, maybeArgs)
    local boxId = boxIdOrArgs local args = maybeArgs if type (boxIdOrArgs) == 'table' and maybeArgs == nil then boxId
        = Constants.DefaultBoxes.RIGHT_SCROLL_BOX args = boxIdOrArgs end local section
        = getOrCreateSection(sectionId) section.boxId
        = boxId if type (args) == 'table' and type(args.header) == 'string' and args.header ~= '' then section.header
        = args.header end if type (args) == 'table'
        and type(args.placement) == 'table' and args.placement.type ~= nil then section.placement
        = normalizePlacement(args.placement.type) end if type (args)
        == 'table' and args.indent ~= nil then section.indent
        = args.indent end markDirty() end

              local function
              modifySection(sectionId, maybeLocationOrArgs, maybeArgs)
    local args = maybeArgs if args == nil and type(maybeLocationOrArgs) == 'table' then args
        = maybeLocationOrArgs end local section = getOrCreateSection(sectionId) if type (args) == 'table'
        and type(args.header) == 'string' and args.header ~= '' then section.header
        = args.header end if type (args) == 'table'
        and type(args.placement) == 'table' and args.placement.type ~= nil then section.placement
        = normalizePlacement(args.placement.type) end if type (args)
        == 'table' and args.indent ~= nil then section.indent
        = args.indent end markDirty() end

              local function
              addLineToSection(lineId, sectionId, args)
    local normalizedArgs = type(args) == 'table' and args or {}
    local canonicalId = lineId
    local dedupKey = getLineDedupKey(sectionId, normalizedArgs)
    if dedupKey ~= nil then
        local existingId = lineKeyToId[dedupKey]
        if existingId ~= nil and lines[existingId] ~= nil then
            canonicalId = existingId
        else
            lineKeyToId[dedupKey] = canonicalId
        end
    end

    local line = lines[canonicalId]
    if not line then
        if lineCount >= MAX_TRANSLATED_LINES then
            return
        end
        line = {
            id = canonicalId,
            order = nextOrder(),
            __omw_sw_default_seed = defaultSeedingInProgress,
            __omw_sw_explicit_tooltip_override = false,
            __omw_sw_explicit_label_override = false,
            __omw_sw_explicit_label_color_override = false,
        }
        lines[canonicalId] = line
        lineCount = lineCount + 1
    end
    line.sectionId = sectionId
    line.args = normalizedArgs
    if not defaultSeedingInProgress and line.__omw_sw_default_seed == true and normalizedArgs.tooltip ~= nil then
        line.__omw_sw_explicit_tooltip_override = true
    end
    if not defaultSeedingInProgress and line.__omw_sw_default_seed == true and normalizedArgs.label ~= nil then
        line.__omw_sw_explicit_label_override = true
    end
    if not defaultSeedingInProgress and line.__omw_sw_default_seed == true and normalizedArgs.labelColor ~= nil then
        line.__omw_sw_explicit_label_color_override = true
    end
    markDirty()
end

ensureDefaultLayout = function()
    if defaultsSeeded then
        return
    end

    defaultsSeeded = true
    defaultSeedingInProgress = true

    addBoxToPane(Constants.DefaultBoxes.HEALTH_BOX, Constants.Panes.LEFT, { placement = { type = Constants.Placement.TOP } })
    addBoxToPane(Constants.DefaultBoxes.LEVEL_BOX, Constants.Panes.LEFT, { placement = { type = Constants.Placement.TOP } })
    addBoxToPane(Constants.DefaultBoxes.ATTRIBUTES_BOX, Constants.Panes.LEFT, { placement = { type = Constants.Placement.TOP } })
    addBoxToPane(Constants.DefaultBoxes.RIGHT_SCROLL_BOX, Constants.Panes.RIGHT, { placement = { type = Constants.Placement.BOTTOM } })

    addSectionToBox(Constants.DefaultSections.HEALTH_STATS, Constants.DefaultBoxes.HEALTH_BOX,
        { header = Constants.Strings.HEALTH })
    addSectionToBox(Constants.DefaultSections.LEVEL_STATS, Constants.DefaultBoxes.LEVEL_BOX,
        { header = Constants.Strings.LEVEL })
    addSectionToBox(Constants.DefaultSections.ATTRIBUTES, Constants.DefaultBoxes.ATTRIBUTES_BOX,
        { header = Constants.Strings.GOVERNING_ATTRIBUTE })
    addSectionToBox(Constants.DefaultSections.MAJOR_SKILLS, Constants.DefaultBoxes.RIGHT_SCROLL_BOX,
        { header = Constants.Strings.MAJOR_SKILLS })
    addSectionToBox(Constants.DefaultSections.MINOR_SKILLS, Constants.DefaultBoxes.RIGHT_SCROLL_BOX,
        { header = Constants.Strings.MINOR_SKILLS })
    addSectionToBox(Constants.DefaultSections.MISC_SKILLS, Constants.DefaultBoxes.RIGHT_SCROLL_BOX,
        { header = Constants.Strings.MISC_SKILLS })
    addSectionToBox(Constants.DefaultSections.FACTION, Constants.DefaultBoxes.RIGHT_SCROLL_BOX,
        { header = Constants.Strings.FACTION })
    addSectionToBox(Constants.DefaultSections.BIRTHSIGN, Constants.DefaultBoxes.RIGHT_SCROLL_BOX,
        { header = Constants.Strings.BIRTH_SIGN })
    addSectionToBox(Constants.DefaultSections.REPUTATION, Constants.DefaultBoxes.RIGHT_SCROLL_BOX,
        { header = Constants.Strings.REPUTATION })
    addSectionToBox(Constants.DefaultSections.BOUNTY, Constants.DefaultBoxes.RIGHT_SCROLL_BOX,
        { header = Constants.Strings.BOUNTY })

    local function dynamicStatValue(statId)
        local ok, stat = pcall(function()
            return self.type.stats.dynamic[statId](self)
        end)
        if not ok or not isTableLike(stat) then
            return { string = '0' }
        end
        local current = tonumber(stat.current) or 0
        local maxValue = math.max(1, math.floor((tonumber(stat.base) or 0) + (tonumber(stat.modifier) or 0)))
        return {
            value = math.floor(current),
            maxValue = maxValue,
            string = tostring(math.floor(current)),
        }
    end

    addLineToSection(Constants.DefaultLines.HEALTH, Constants.DefaultSections.HEALTH_STATS, {
        label = Constants.Strings.HEALTH,
        labelColor = Constants.Colors.DEFAULT_LIGHT,
        value = function()
            return dynamicStatValue(Constants.DefaultLines.HEALTH)
        end,
    })
    addLineToSection(Constants.DefaultLines.MAGICKA, Constants.DefaultSections.HEALTH_STATS, {
        label = Constants.Strings.MAGICKA,
        labelColor = Constants.Colors.DEFAULT_LIGHT,
        value = function()
            return dynamicStatValue(Constants.DefaultLines.MAGICKA)
        end,
    })
    addLineToSection(Constants.DefaultLines.FATIGUE, Constants.DefaultSections.HEALTH_STATS, {
        label = Constants.Strings.FATIGUE,
        labelColor = Constants.Colors.DEFAULT_LIGHT,
        value = function()
            return dynamicStatValue(Constants.DefaultLines.FATIGUE)
        end,
    })

    addLineToSection(Constants.DefaultLines.LEVEL, Constants.DefaultSections.LEVEL_STATS, {
        label = Constants.Strings.LEVEL,
        labelColor = Constants.Colors.DEFAULT_LIGHT,
        value = function()
            local ok, levelStat = pcall(function()
                return self.type.stats.level(self)
            end)
            local level = ok and levelStat and tonumber(levelStat.current) or 0
            return { string = tostring(math.floor(level or 0)) }
        end,
    })
    addLineToSection(Constants.DefaultLines.RACE, Constants.DefaultSections.LEVEL_STATS, {
        label = Constants.Strings.RACE,
        labelColor = Constants.Colors.DEFAULT_LIGHT,
        value = function()
            local ok, value = pcall(function()
                local record = self.type.records[self.recordId]
                return self.type.races.records[record.race].name
            end)
            return { string = ok and tostring(value) or '' }
        end,
    })
    addLineToSection(Constants.DefaultLines.CLASS, Constants.DefaultSections.LEVEL_STATS, {
        label = Constants.Strings.CLASS,
        labelColor = Constants.Colors.DEFAULT_LIGHT,
        value = function()
            local ok, value = pcall(function()
                local record = self.type.records[self.recordId]
                return self.type.classes.records[record.class].name
            end)
            return { string = ok and tostring(value) or '' }
        end,
    })

    for _, attr in ipairs(core.stats.Attribute.records) do
        addLineToSection(attr.id, Constants.DefaultSections.ATTRIBUTES, {
    label = attr.name, value = function() local ok,
    attrStat = pcall(function() return self.type.stats.attributes[attr.id](self) end) if not ok
        or not isTableLike(attrStat) then return { string = '0' } end local base
        = tonumber(attrStat.base) or 0 local modified = tonumber(attrStat.modified) or base local color
        = nil if modified > base then color = Constants.Colors.POSITIVE elseif modified < base then color
        = Constants.Colors.DAMAGED end return {
              string = tostring(math.floor(modified)),
              color = color,
          } end,
        })
    end

    addLineToSection(Constants.DefaultLines.REPUTATION, Constants.DefaultSections.REPUTATION, {
        label = Constants.Strings.REPUTATION,
        value = function()
            return { string = '0' }
        end,
        tooltip = function()
            return TooltipBuilders.TEXT({ text = Constants.Strings.REPUTATION_DESC })
        end,
    })
    addLineToSection(Constants.DefaultLines.BOUNTY, Constants.DefaultSections.BOUNTY, {
        label = Constants.Strings.BOUNTY,
        value = function()
            local ok, value = pcall(function()
                return self.type.getCrimeLevel(self)
            end)
            local bounty = ok and tonumber(value) or 0
            return { string = tostring(math.floor(bounty or 0)) }
        end,
        tooltip = function()
            return TooltipBuilders.TEXT({ text = Constants.Strings.BOUNTY_DESC })
        end,
    })
    defaultSeedingInProgress = false
end

local function getLine(lineId)
        local line = lines[lineId] if line ~= nil then return line end ensureDefaultLayout() return lines[lineId] end

local function removeLine(lineId)
    if lines[lineId] == nil then
        return false
    end
    lines[lineId] = nil
    lineCount = math.max(0, lineCount - 1)
    for key, mappedId in pairs(lineKeyToId) do
        if mappedId == lineId then
            lineKeyToId[key] = nil
        end
    end
    markDirty()
    return true
end

            local function
            modifyLine(lineId, args)
        local line = lines[lineId] if line == nil then ensureDefaultLayout() line = lines[lineId] if line
            == nil then return nil end end

                local normalizedArgs
            = type(args) == 'table' and args or
        {
        }
        local baseArgs = type(line.args) == 'table' and line.args or {}
    local mergedArgs = {}

    for key, value in pairs(baseArgs) do
        mergedArgs[key] = value
    end
    for key, value in pairs(normalizedArgs) do
        if value == Constants.NIL then
            mergedArgs[key] = nil
            if key == 'tooltip' then
                line.__omw_sw_explicit_tooltip_override = false
            elseif key == 'label' then
                line.__omw_sw_explicit_label_override = false
            elseif key == 'labelColor' then
                line.__omw_sw_explicit_label_color_override = false
            end
        else
            mergedArgs[key] = value
            if key == 'tooltip' then
                line.__omw_sw_explicit_tooltip_override = true
            elseif key == 'label' then
                line.__omw_sw_explicit_label_override = true
            elseif key == 'labelColor' then
                line.__omw_sw_explicit_label_color_override = true
            end
        end
    end

    line.args = mergedArgs
    markDirty()
    return line
end

local function ownsStatsWindowInterface()
    local swe = I.StatsWindow
    return isTableLike(swe) and swe.addLineToSection == addLineToSection
end

hasExternalStatsWindowExtender = function()
    local swe = I.StatsWindow
    return isTableLike(swe)
        and type(swe.addLineToSection) == 'function'
        and type(swe.getPanes) == 'function'
end

local function wrapExternalStatsWindowTooltipBuilders()
    local swe = I.StatsWindow
    if not isTableLike(swe) or ownsStatsWindowInterface() then
        return
    end

    local builders = readTableLikeField(swe, 'TooltipBuilders')
    if not isTableLike(builders) then
        return
    end

    local iconBuilder = readTableLikeField(builders, 'ICON')
    if type(iconBuilder) ~= 'function' or iconBuilder == wrappedIconTooltipBuilder then
        return
    end

    local wrapped = function(params)
        return attachTooltipIconMeta(iconBuilder(params), params)
    end

    if writeTableLikeField(builders, 'ICON', wrapped) then
        wrappedTooltipBuilders = builders
        wrappedIconTooltipBuilder = wrapped
    end
end

local sunsDuskHelper
do
    local ok, module = pcall(require, 'scripts.omw.statswindowbridge.sunsDuskBridge')
    if ok and type(module) == 'table' then
        sunsDuskHelper = module
    end
end

local function evaluateValueDefinition(valueDef)
    local value = valueDef
    if type(valueDef) == 'function' then
        local ok, result = pcall(valueDef)
        if not ok then
            return nil
        end
        value = result
    end
    return value
end

local function resolveValue(valueDef)
    local value = evaluateValueDefinition(valueDef)

        if type (value)
        == 'number' then return tostring(value) end if type (value) == 'string' then return value end if type (value)
        == 'table' then if value.string ~= nil then return tostring(
              value.string) end if value.value ~= nil then return tostring(value.value) end end return '' end

local tooltipDataModule = require('scripts.omw.statswindowbridge.sweTooltipData')({
    readTableLikeField = readTableLikeField,
    isTableLike = isTableLike,
    isTooltipParagraphBreakNode = isTooltipParagraphBreakNode,
    flattenTooltipText = flattenTooltipText,
    extractTooltipProgressBars = extractTooltipProgressBars,
    tryColorHex = tryColorHex,
    log = print,
})
local readTooltipTexturePath = tooltipDataModule.readTooltipTexturePath
local resolveTooltipData = tooltipDataModule.resolveTooltipData
local fallbackTooltipText = tooltipDataModule.fallbackTooltipText

local defaultLeftVanillaLineIds = {
    [Constants.DefaultSections.HEALTH_STATS] = {
        [Constants.DefaultLines.HEALTH] = true,
        [Constants.DefaultLines.MAGICKA] = true,
        [Constants.DefaultLines.FATIGUE] = true,
    },
    [Constants.DefaultSections.LEVEL_STATS] = {
        [Constants.DefaultLines.LEVEL] = true,
        [Constants.DefaultLines.RACE] = true,
        [Constants.DefaultLines.CLASS] = true,
    },
    [Constants.DefaultSections.ATTRIBUTES] = {},
}

for _, attr in ipairs(core.stats.Attribute.records) do
    defaultLeftVanillaLineIds[Constants.DefaultSections.ATTRIBUTES][tostring(attr.id)] = true
end

local function isDefaultLeftVanillaLine(sectionId, lineId)
    local sectionLines = defaultLeftVanillaLineIds[tostring(sectionId)] return sectionLines ~= nil
        and sectionLines[tostring(lineId)]
            == true end

                local function
                isVisible(visibleFn) if type (visibleFn) ~= 'function' then return true end local ok,
          result = pcall(visibleFn) return (not ok) or result ~= false end

              local function
              toIntegerOrNil(valueText)
    local asNumber = tonumber(valueText) if not asNumber then return nil end return math.floor(asNumber) end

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

local function getExternalSweTweaksSetting(key)
    local ok, value = pcall(function()
        return externalSweTweaksSettings:get(key)
    end)
    return ok and value == true
end

local function applyStatsWindowSettings(rows)
    if type(rows) ~= 'table' then
        return rows
    end

    if getExternalSweTweaksSetting('b_ShowFactionRepInTooltip') then
        table.insert(rows, {
            id = 'omw-xbox:show-faction-rep-in-tooltip',
            name = 'OpenMW XBOX Show Faction Rep In Tooltip',
            visible = true,
        })
    end

    for _, row in ipairs(rows) do
        if isTableLike(row) and row.pane == 'left' and (row.sectionId == Constants.DefaultSections.REPUTATION
            or row.sectionId == Constants.DefaultSections.BOUNTY or row.sectionId == Constants.DefaultSections.FACTION
            or row.parentSectionId == Constants.DefaultSections.FACTION) then
            table.insert(rows, {
                id = 'omw-xbox:factions-reputation-left',
                name = 'OpenMW XBOX Factions/Reputation Left',
                visible = true,
            })
            break
        end
    end

    return rows
end

local function refreshExternalStatsWindowData()
    local swe = I.StatsWindow
    if not isTableLike(swe) or ownsStatsWindowInterface() or type(swe.refreshData) ~= 'function' then
        return false
    end

    local ok, changed = pcall(swe.refreshData)
    return ok and changed == true
end

do
    local collectSkillFrameworkRowsFactory = require('scripts.omw.statswindowbridge.skillFrameworkBridge')
    collectSkillFrameworkRows = collectSkillFrameworkRowsFactory({
        I = I,
        isTableLike = isTableLike,
    })

    local bridgeRowsFactory = require('scripts.omw.statswindowbridge.sweBridgeRows')
    local bridgeRows = bridgeRowsFactory({
        I = I,
        Constants = Constants,
        isTableLike = isTableLike,
        resolveValue = resolveValue,
        evaluateValueDefinition = evaluateValueDefinition,
        toIntegerOrNil = toIntegerOrNil,
        resolveLineIndent = resolveLineIndent,
        resolveTooltipData = resolveTooltipData,
        normalizeLabelColor = normalizeLabelColor,
        fallbackTooltipText = fallbackTooltipText,
        normalizePane = normalizePane,
        normalizePlacement = normalizePlacement,
        readTableLikeField = readTableLikeField,
        readTooltipTexturePath = readTooltipTexturePath,
        flattenTooltipText = flattenTooltipText,
        tryColorHex = tryColorHex,
        isDefaultLeftVanillaLine = isDefaultLeftVanillaLine,
        sunsDuskHelper = sunsDuskHelper,
        includeDefaultRightSection = function(sectionId)
            if sectionId == Constants.DefaultSections.BIRTHSIGN then
                return not getExternalSweTweaksSetting('b_BirthsignOnLeft')
            end
            return sectionId == Constants.DefaultSections.FACTION
                or sectionId == Constants.DefaultSections.REPUTATION
                or sectionId == Constants.DefaultSections.BOUNTY
        end,
        getExternalSweTweaksSetting = getExternalSweTweaksSetting,
    })
    collectRows = function()
        return applyStatsWindowSettings(bridgeRows.collectRows())
    end

    local signatureModule = require('scripts.omw.statswindowbridge.signature')()
    buildSignature = signatureModule.buildSignature
    local mergeMirroredSkillFrameworkRows = signatureModule.mergeMirroredSkillFrameworkRows
    removeMirroredSkillFrameworkRows = signatureModule.removeMirroredSkillFrameworkRows

    local nativeBridge = require('scripts.omw.statswindowbridge.sweNativeBridge')({
        core = core,
    })
    local publishModule = require('scripts.omw.statswindowbridge.swePublish')({
        isTableLike = isTableLike,
        nativeBridge = nativeBridge,
        hasExternalStatsWindowExtender = function()
            local available = hasExternalStatsWindowExtender()
            if available then
                wrapExternalStatsWindowTooltipBuilders()
            end
            return available
        end,
        refreshExternalStatsWindowData = refreshExternalStatsWindowData,
        isRelevantWindowVisible = isRelevantWindowVisible,
        notifyStatsWindowVisibility = function(visible)
            self:sendEvent(visible and Constants.Events.WINDOW_SHOWN or Constants.Events.WINDOW_HIDDEN)
        end,
        shouldMirrorStatsWindowVisibility = function()
            local gamepadControls = I.GamepadControls
            if not isTableLike(gamepadControls) or type(gamepadControls.isControllerMenusEnabled) ~= 'function' then
                return false
            end
            local ok, enabled = pcall(gamepadControls.isControllerMenusEnabled)
            return ok and enabled == true
        end,
        getSkillFrameworkInterface = function()
            return I.SkillFramework
        end,
        collectSkillFrameworkRows = function()
            return collectSkillFrameworkRows()
        end,
        collectRows = function()
            return collectRows()
        end,
        mergeMirroredSkillFrameworkRows = mergeMirroredSkillFrameworkRows,
        removeMirroredSkillFrameworkRows = removeMirroredSkillFrameworkRows,
        buildSignature = buildSignature,
        getRealFrameDuration = core.getRealFrameDuration,
        log = print,
    })
    markDirty = publishModule.markDirty
    onLoad = publishModule.onLoad
    onUpdate = publishModule.onUpdate
end

return
    {
        engineHandlers = {
            onInit = onLoad,
            onLoad = onLoad,
            onUpdate = onUpdate,
        },
    }

