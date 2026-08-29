return function(deps)
    local core = deps.core

    local nativeSetCustomSkills = core.stats and core.stats._setCustomSkillsForStatsWindow
    local nativeClearCustomSkills = core.stats and core.stats._clearCustomSkillsForStatsWindow

    local function supportsNativeBridge()
        return type(nativeSetCustomSkills) == 'function' and type(nativeClearCustomSkills) == 'function'
    end

    return {
        supportsNativeBridge = supportsNativeBridge,
        setCustomSkills = nativeSetCustomSkills,
        clearCustomSkills = nativeClearCustomSkills,
    }
end
