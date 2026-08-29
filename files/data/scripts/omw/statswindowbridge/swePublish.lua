return function(deps)
    local isTableLike = deps.isTableLike
    local nativeBridge = deps.nativeBridge
    local hasExternalStatsWindowExtender = deps.hasExternalStatsWindowExtender
    local refreshExternalStatsWindowData = deps.refreshExternalStatsWindowData or function()
        return false
    end
    local getRealFrameDuration = deps.getRealFrameDuration or function()
        return 0
    end
    local isRelevantWindowVisible = deps.isRelevantWindowVisible or function()
        return false
    end
    local notifyStatsWindowVisibility = deps.notifyStatsWindowVisibility or function()
    end
    local shouldMirrorStatsWindowVisibility = deps.shouldMirrorStatsWindowVisibility or function()
        return true
    end
    local getSkillFrameworkInterface = deps.getSkillFrameworkInterface
    local collectSkillFrameworkRows = deps.collectSkillFrameworkRows
    local collectRows = deps.collectRows
    local mergeMirroredSkillFrameworkRows = deps.mergeMirroredSkillFrameworkRows
    local removeMirroredSkillFrameworkRows = deps.removeMirroredSkillFrameworkRows
    local buildSignature = deps.buildSignature
    local log = deps.log or print

    local hadPublished = false
    local lastSignature = nil
    local dirty = true
    local skillRegisteredHandlerBound = false
    local skillStatChangedHandlerBound = false
    local lastStatsWindowAvailable = nil
    local lastSkillFrameworkAvailable = nil
    local lastRelevantWindowVisible = nil
    local mirroredWindowVisible = false
    local cachedSkillFrameworkRows = {}
    local cachedMirroredRows = {}
    local warnedMissingExternalSWE = false
    local synchronizationCooldown = 0
    local SYNCHRONIZATION_INTERVAL = 0.05

    local function markDirty()
        dirty = true
    end

    local function bindSkillFrameworkHandlers(sf)
        if not isTableLike(sf) then
            return
        end

        if not skillRegisteredHandlerBound and type(sf.addSkillRegisteredHandler) == 'function' then
            local ok = pcall(sf.addSkillRegisteredHandler, markDirty)
            if ok then
                skillRegisteredHandlerBound = true
            end
        end

        if not skillStatChangedHandlerBound and type(sf.addSkillStatChangedHandler) == 'function' then
            local ok = pcall(sf.addSkillStatChangedHandler, markDirty)
            if ok then
                skillStatChangedHandlerBound = true
            end
        end
    end

    local function clearPublishedRows(force)
        if force or hadPublished then
            nativeBridge.clearCustomSkills()
            hadPublished = false
            lastSignature = nil
        end
    end

    local function publish(options)
        if not nativeBridge.supportsNativeBridge() then
            return
        end

        bindSkillFrameworkHandlers(getSkillFrameworkInterface())

        options = type(options) == 'table' and options or {}
        if options.refreshSkillFramework ~= false then
            cachedSkillFrameworkRows = collectSkillFrameworkRows()
        end
        if options.refreshMirrored ~= false then
            local mirroredRows = collectRows()
            if type(mergeMirroredSkillFrameworkRows) == 'function' then
                cachedMirroredRows = mergeMirroredSkillFrameworkRows(mirroredRows, cachedSkillFrameworkRows)
            else
                cachedMirroredRows = removeMirroredSkillFrameworkRows(mirroredRows, cachedSkillFrameworkRows)
            end
        end

        local rows = {}
        for _, row in ipairs(cachedSkillFrameworkRows) do
            table.insert(rows, row)
        end
        for _, row in ipairs(cachedMirroredRows) do
            table.insert(rows, row)
        end

        if #rows == 0 then
            clearPublishedRows()
            return
        end

        local signature = buildSignature(rows)
        if hadPublished and signature == lastSignature then
            return
        end

        nativeBridge.setCustomSkills(rows)
        hadPublished = true
        lastSignature = signature
    end

    local function onLoad()
        if nativeBridge.supportsNativeBridge() then
            clearPublishedRows(true)
        end
        lastSignature = nil
        hadPublished = false
        skillRegisteredHandlerBound = false
        skillStatChangedHandlerBound = false
        lastStatsWindowAvailable = nil
        lastSkillFrameworkAvailable = nil
        lastRelevantWindowVisible = nil
        mirroredWindowVisible = false
        cachedSkillFrameworkRows = {}
        cachedMirroredRows = {}
        dirty = true
        warnedMissingExternalSWE = false
        synchronizationCooldown = 0
    end

    local function onUpdate()
        if not nativeBridge.supportsNativeBridge() then
            return
        end

        local skillFrameworkInterface = getSkillFrameworkInterface()
        local externalSWEActive = hasExternalStatsWindowExtender()
        if externalSWEActive ~= lastStatsWindowAvailable then
            lastStatsWindowAvailable = externalSWEActive
            markDirty()
        end

        local skillFrameworkAvailable = isTableLike(skillFrameworkInterface)
            and type(skillFrameworkInterface.getSkillRecords) == 'function'
            and type(skillFrameworkInterface.getSkillStat) == 'function'
        if skillFrameworkAvailable ~= lastSkillFrameworkAvailable then
            lastSkillFrameworkAvailable = skillFrameworkAvailable
            markDirty()
        end

        local relevantWindowVisible = isRelevantWindowVisible()
        if relevantWindowVisible ~= lastRelevantWindowVisible then
            lastRelevantWindowVisible = relevantWindowVisible
            if relevantWindowVisible then
                markDirty()
            end
        end

        -- SWE does not register its replacement Stats window while controller
        -- menus are enabled. Mirror the native window's lifecycle so mods that
        -- defer their SWE integration until StatsWindow_Shown can initialize.
        local shouldMirrorWindowVisibility
            = shouldMirrorStatsWindowVisibility() and externalSWEActive and relevantWindowVisible
        if shouldMirrorWindowVisibility ~= mirroredWindowVisible then
            mirroredWindowVisible = shouldMirrorWindowVisibility
            notifyStatsWindowVisibility(mirroredWindowVisible)
        end

        if not externalSWEActive then
            if not warnedMissingExternalSWE then
                warnedMissingExternalSWE = true
                log('[StatsWindowExtendedBridge] External StatsWindowExtender interface is missing; mirroring is disabled.')
            end
            clearPublishedRows()
            cachedMirroredRows = {}
            bindSkillFrameworkHandlers(skillFrameworkInterface)
            return
        else
            warnedMissingExternalSWE = false
        end

        -- Changes reported by SWE or Skill Framework still publish while the
        -- window is closed. Avoid polling and evaluating arbitrary mod tooltip
        -- builders until the results can actually be displayed.
        if not relevantWindowVisible and not dirty then
            bindSkillFrameworkHandlers(skillFrameworkInterface)
            return
        end

        synchronizationCooldown = math.max(
            0, synchronizationCooldown - math.max(0, tonumber(getRealFrameDuration()) or 0))
        if not dirty and synchronizationCooldown > 0 then
            bindSkillFrameworkHandlers(skillFrameworkInterface)
            return
        end

        refreshExternalStatsWindowData()
        dirty = false
        publish({
            -- Preserve the established collection path. Synchronizing it at 20 Hz
            -- keeps un-notified mods current without doing this work every frame.
            refreshSkillFramework = true,
            refreshMirrored = true,
        })
        synchronizationCooldown = SYNCHRONIZATION_INTERVAL
        bindSkillFrameworkHandlers(skillFrameworkInterface)
    end

    return {
        markDirty = markDirty,
        onLoad = onLoad,
        onUpdate = onUpdate,
    }
end
