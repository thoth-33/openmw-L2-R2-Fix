#include "statswindow.hpp"

#include <MyGUI_Button.h>
#include <MyGUI_Gui.h>
#include <MyGUI_ImageBox.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_LanguageManager.h>
#include <MyGUI_ProgressBar.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_ScrollView.h>
#include <MyGUI_TextIterator.h>
#include <MyGUI_Window.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <sstream>
#include <string_view>

#include <components/debug/debuglog.hpp>

#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/esm3/loadfact.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/pathutil.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/luamanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/player.hpp"

#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/npcstats.hpp"

#include "tooltips.hpp"

namespace
{
    std::string toLower(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }

    std::string normalizePaneId(const std::string& value)
    {
        const std::string lower = toLower(value);
        if (lower == "left" || lower == "leftpane")
            return "left";
        if (lower == "right" || lower == "rightpane")
            return "right";
        return "right";
    }

    std::string normalizePlacementId(const std::string& value)
    {
        const std::string lower = toLower(value);
        if (lower == "top" || lower == "before" || lower == "3" || lower == "2")
            return "top";
        if (lower == "middle" || lower == "between")
            return "middle";
        if (lower == "bottom" || lower == "after" || lower == "4" || lower == "1")
            return "bottom";
        return "bottom";
    }

    std::string normalizeLabelColorToken(std::string token)
    {
        if (token.empty())
            return {};

        const std::string lower = toLower(token);
        if (lower == "default")
            return "normal";
        if (lower == "default_light")
            return "header";
        if (lower == "damaged")
            return "negative";
        if (lower == "active_light")
            return "active_over";
        if (lower == "default_pressed")
            return "normal_pressed";
        return token;
    }

    std::string formatLabelWithColor(std::string_view label, std::string_view colorToken)
    {
        const std::string escapedLabel = MyGUI::TextIterator::toTagsString(std::string(label));
        if (colorToken.empty())
            return escapedLabel;

        std::string token(colorToken);
        if (token.rfind("#{fontcolourhtml=", 0) == 0)
            return token + escapedLabel + "#{fontcolourhtml=normal}";

        token = normalizeLabelColorToken(token);
        return "#{fontcolourhtml=" + token + "}" + escapedLabel + "#{fontcolourhtml=normal}";
    }

    std::string progressDisplayText(std::string_view value, int base, int maxLevel)
    {
        if (!value.empty())
            return std::string(value);
        return MyGUI::utility::toString(base) + "/" + MyGUI::utility::toString(std::max(1, maxLevel));
    }

    bool hasSingleVisibleLine(std::string_view text)
    {
        bool seenLine = false;
        size_t start = 0;
        while (start <= text.size())
        {
            size_t end = text.find_first_of("\r\n", start);
            if (end == std::string_view::npos)
                end = text.size();

            std::string line(text.substr(start, end - start));
            Misc::StringUtils::trim(line);
            if (!line.empty())
            {
                if (seenLine)
                    return false;
                seenLine = true;
            }

            if (end == text.size())
                break;
            start = end + 1;
        }
        return seenLine;
    }

    MyGUI::Colour defaultProgressColour(std::string_view skin)
    {
        if (skin == "MW_Progress_Blue")
            return MyGUI::Colour(0.0f, 0.627451f, 0.666667f);
        if (skin == "MW_Progress_Green")
            return MyGUI::Colour(0.2f, 0.8f, 0.2f);
        return MyGUI::Colour(0.745098f, 0.431373f, 0.117647f);
    }

    MyGUI::Colour parseProgressColourString(std::string_view value, std::string_view fallbackSkin)
    {
        if (value.empty())
            return defaultProgressColour(fallbackSkin);

        std::istringstream stream{ std::string(value) };
        float r = 0.f;
        float g = 0.f;
        float b = 0.f;
        if (!(stream >> r >> g >> b))
            return defaultProgressColour(fallbackSkin);

        r = std::clamp(r, 0.f, 1.f);
        g = std::clamp(g, 0.f, 1.f);
        b = std::clamp(b, 0.f, 1.f);
        return MyGUI::Colour(r, g, b);
    }

    bool sourceIdEndsWith(std::string_view sourceId, std::string_view suffix)
    {
        if (sourceId == suffix)
            return true;
        const std::string marker = ":" + std::string(suffix);
        return sourceId.size() >= marker.size()
            && sourceId.compare(sourceId.size() - marker.size(), marker.size(), marker) == 0;
    }

    bool sourceIdStartsWith(std::string_view sourceId, std::string_view prefix)
    {
        return sourceId.size() >= prefix.size() && sourceId.compare(0, prefix.size(), prefix) == 0;
    }

    bool isFactionRegionHeaderSourceId(std::string_view sourceId)
    {
        return sourceIdStartsWith(sourceId, "swe:faction-region:");
    }

    ESM::RefId factionIdFromCustomStatsSourceId(std::string_view sourceId)
    {
        constexpr std::string_view swePrefix = "swe:faction:";
        constexpr std::string_view xboxPrefix = "omw-xbox:faction:";
        std::string_view factionId;
        if (sourceIdStartsWith(sourceId, swePrefix))
            factionId = sourceId.substr(swePrefix.size());
        else if (sourceIdStartsWith(sourceId, xboxPrefix))
            factionId = sourceId.substr(xboxPrefix.size());
        else
            return {};
        if (sourceIdStartsWith(factionId, "swe:"))
        {
            const size_t lastSeparator = factionId.rfind(':');
            if (lastSeparator == std::string_view::npos || lastSeparator + 1 >= factionId.size())
                return {};
            factionId = factionId.substr(lastSeparator + 1);
        }

        if (factionId.empty())
            return {};
        return ESM::RefId::deserializeText(std::string(factionId));
    }

    bool applyNativeFactionTooltip(MyGUI::Widget* widget, const ESM::RefId& factionId, bool showFactionRepInTooltip)
    {
        if (!widget || factionId.empty())
            return false;

        const MWWorld::ESMStore& store = MWBase::Environment::get().getWorld()->getStore();
        const ESM::Faction* faction = store.get<ESM::Faction>().search(factionId);
        if (!faction)
            return false;

        MWWorld::Ptr playerPtr = MWMechanics::getPlayer();
        const MWMechanics::NpcStats& playerStats = playerPtr.getClass().getNpcStats(playerPtr);
        const std::set<ESM::RefId>& expelled = playerStats.getExpelled();
        const int factionRank = playerStats.getFactionRank(factionId);

        std::string text = std::string("#{fontcolourhtml=header}") + faction->mName;
        if (expelled.find(factionId) != expelled.end())
            text += "\n#{fontcolourhtml=normal}#{sExpelled}";
        else
        {
            const auto rank = static_cast<size_t>(std::max(0, factionRank));
            if (rank < faction->mRanks.size())
                text += std::string("\n#{fontcolourhtml=normal}") + faction->mRanks[rank];
            if (rank + 1 < faction->mRanks.size() && !faction->mRanks[rank + 1].empty())
            {
                text += std::string("\n\n#{fontcolourhtml=header}#{sNextRank} ") + faction->mRanks[rank + 1];

                const ESM::RankData& rankData = faction->mData.mRankData[rank + 1];
                const ESM::Attribute* attr1 = store.get<ESM::Attribute>().find(faction->mData.mAttribute[0]);
                const ESM::Attribute* attr2 = store.get<ESM::Attribute>().find(faction->mData.mAttribute[1]);

                text += "\n#{fontcolourhtml=normal}" + MyGUI::TextIterator::toTagsString(attr1->mName) + ": "
                    + MyGUI::utility::toString(rankData.mAttribute1) + ", "
                    + MyGUI::TextIterator::toTagsString(attr2->mName) + ": "
                    + MyGUI::utility::toString(rankData.mAttribute2);

                if (showFactionRepInTooltip)
                {
                    text += "\n#{fontcolourhtml=normal}#{sReputation}: "
                        + MyGUI::utility::toString(playerStats.getFactionReputation(factionId)) + "/"
                        + MyGUI::utility::toString(rankData.mFactReputation);
                }

                text += "\n\n#{fontcolourhtml=header}#{sFavoriteSkills}";
                text += "\n#{fontcolourhtml=normal}";
                bool firstSkill = true;
                for (const ESM::RefId& id : faction->mData.mSkills)
                {
                    const ESM::Skill* skill = store.get<ESM::Skill>().search(id);
                    if (skill)
                    {
                        if (!firstSkill)
                            text += ", ";

                        firstSkill = false;
                        text += MyGUI::TextIterator::toTagsString(skill->mName);
                    }
                }

                text += "\n";

                if (rankData.mPrimarySkill > 0)
                    text += "\n#{sNeedOneSkill} " + MyGUI::utility::toString(rankData.mPrimarySkill);
                if (rankData.mFavouredSkill > 0)
                    text += " #{sand} #{sNeedTwoSkills} " + MyGUI::utility::toString(rankData.mFavouredSkill);
            }
        }

        widget->setUserString("ToolTipType", "Layout");
        widget->setUserString("ToolTipLayout", "FactionToolTip");
        widget->setUserString("Caption_FactionText", text);
        return true;
    }

    bool tryParseLegacyStatsMeta(
        std::string_view attributeId, std::string& pane, std::string& placement, std::string& sectionId)
    {
        constexpr std::string_view prefix = "__omw_swmeta|";
        if (!attributeId.starts_with(prefix))
            return false;

        const std::string payload(attributeId.substr(prefix.size()));
        const size_t first = payload.find('|');
        if (first == std::string::npos)
            return false;
        const size_t second = payload.find('|', first + 1);
        if (second == std::string::npos)
            return false;

        pane = payload.substr(0, first);
        placement = payload.substr(first + 1, second - first - 1);
        sectionId = payload.substr(second + 1);
        return !sectionId.empty();
    }

    std::string trySectionIdFromSweId(std::string_view id)
    {
        constexpr std::string_view prefix = "swe:";
        if (!id.starts_with(prefix))
            return {};
        const size_t begin = prefix.size();
        const size_t end = id.find(':', begin);
        if (end == std::string::npos || end <= begin)
            return {};
        return std::string(id.substr(begin, end - begin));
    }

    std::string tryLineIdFromSweId(std::string_view id)
    {
        constexpr std::string_view prefix = "swe:";
        if (!id.starts_with(prefix))
            return {};
        const size_t first = id.find(':', prefix.size());
        if (first == std::string::npos || first + 1 >= id.size())
            return {};
        return std::string(id.substr(first + 1));
    }

    bool isDefaultVanillaLineId(std::string_view sectionId, std::string_view lineId)
    {
        if (sectionId == "healthStats")
            return lineId == "health" || lineId == "magicka" || lineId == "fatigue";
        if (sectionId == "levelStats")
            return lineId == "level" || lineId == "race" || lineId == "class";
        if (sectionId == "attributes")
        {
            return lineId == "strength" || lineId == "intelligence" || lineId == "willpower" || lineId == "agility"
                || lineId == "speed" || lineId == "endurance" || lineId == "personality" || lineId == "luck";
        }
        return false;
    }

    bool isLikelyLegacyTranslatedRow(const MWBase::LuaManager::CustomSkillForStatsWindow& row)
    {
        if (row.mId.rfind("swe:", 0) != 0)
            return false;
        if (!row.mSectionId.empty())
            return true;
        if (!row.mAttributeId.empty() && row.mAttributeId.rfind("__omw_swmeta|", 0) == 0)
            return true;
        return !trySectionIdFromSweId(row.mId).empty();
    }

    bool isDefaultLeftVanillaOverrideRow(const MWBase::LuaManager::CustomSkillForStatsWindow& row)
    {
        std::string pane = normalizePaneId(row.mPane);
        std::string sectionId = row.mSectionId;

        if (sectionId.empty())
        {
            std::string legacyPane;
            std::string legacyPlacement;
            std::string legacySectionId;
            if (tryParseLegacyStatsMeta(row.mAttributeId, legacyPane, legacyPlacement, legacySectionId))
            {
                sectionId = legacySectionId;
                if (row.mPane.empty())
                    pane = normalizePaneId(legacyPane);
            }
            else
                sectionId = trySectionIdFromSweId(row.mId);
        }

        const std::string lineId = tryLineIdFromSweId(row.mId);
        return pane == "left" && !lineId.empty() && isDefaultVanillaLineId(sectionId, lineId);
    }

    std::string buildTranslatedRowsSignature(std::vector<MWBase::LuaManager::CustomSkillForStatsWindow> rows)
    {
        std::sort(rows.begin(), rows.end(),
            [](const MWBase::LuaManager::CustomSkillForStatsWindow& a,
                const MWBase::LuaManager::CustomSkillForStatsWindow& b) {
                if (a.mOrder != b.mOrder)
                    return a.mOrder < b.mOrder;
                if (a.mPane != b.mPane)
                    return a.mPane < b.mPane;
                if (a.mPlacement != b.mPlacement)
                    return a.mPlacement < b.mPlacement;
                if (a.mSectionId != b.mSectionId)
                    return a.mSectionId < b.mSectionId;
                if (a.mSubsection != b.mSubsection)
                    return a.mSubsection < b.mSubsection;
                if (a.mName != b.mName)
                    return a.mName < b.mName;
                return a.mId < b.mId;
            });

        std::string signature;
        signature.reserve(rows.size() * 96);
        for (const MWBase::LuaManager::CustomSkillForStatsWindow& row : rows)
        {
            const bool isDefaultLeftOverride = isDefaultLeftVanillaOverrideRow(row);
            signature += row.mId;
            signature += '|';
            signature += row.mDescription;
            signature += '|';
            signature += row.mTooltipTitle;
            signature += '|';
            signature += row.mTooltipSubtitle;
            signature += '|';
            signature += row.mLabelColor;
            signature += '|';
            signature += row.mIconPath;
            signature += '|';
            signature += row.mIconBackgroundPath;
            signature += '|';
            signature += row.mIconColor;
            signature += '|';
            signature += row.mIconBackgroundColor;
            signature += '|';
            signature += row.mProgressBarSkin;
            signature += '|';
            signature += row.mProgressBarColor;
            signature += '|';
            signature += row.mProgressBarTexture;
            signature += '|';
            signature += MyGUI::utility::toString(row.mProgressBarOverlay);
            signature += '|';
            signature += MyGUI::utility::toString(row.mProgressBarOverlayAlpha);
            signature += '|';
            signature += row.mProgressBarArrow.mTexture;
            signature += ':';
            signature += row.mProgressBarArrow.mColor;
            signature += ':';
            signature += MyGUI::utility::toString(row.mProgressBarArrow.mAlpha);
            signature += ':';
            signature += MyGUI::utility::toString(row.mProgressBarArrow.mSizeX);
            signature += ':';
            signature += MyGUI::utility::toString(row.mProgressBarArrow.mSizeY);
            signature += ':';
            signature += MyGUI::utility::toString(row.mProgressBarArrow.mPositionX);
            signature += ':';
            signature += MyGUI::utility::toString(row.mProgressBarArrow.mPositionY);
            signature += ':';
            signature += MyGUI::utility::toString(row.mProgressBarArrow.mAnchorX);
            signature += ':';
            signature += MyGUI::utility::toString(row.mProgressBarArrow.mAnchorY);
            signature += '|';
            for (float marker : row.mProgressBarMarkers)
            {
                signature += MyGUI::utility::toString(marker);
                signature += ',';
            }
            signature += '|';
            for (const auto& overlay : row.mProgressBarBottomOverlays)
            {
                signature += MyGUI::utility::toString(overlay.mWidth);
                signature += ':';
                signature += MyGUI::utility::toString(overlay.mHeight);
                signature += ':';
                signature += MyGUI::utility::toString(overlay.mPositionX);
                signature += ':';
                signature += MyGUI::utility::toString(overlay.mAnchorX);
                signature += ':';
                signature += overlay.mColor;
                signature += ':';
                signature += overlay.mTexture;
                signature += ':';
                signature += MyGUI::utility::toString(overlay.mAlpha);
                signature += ';';
            }
            signature += '|';
            if (!isDefaultLeftOverride)
            {
                signature += row.mName;
                signature += '|';
                signature += row.mDisplayValue;
                signature += '|';
                signature += row.mPane;
                signature += '|';
                signature += row.mPlacement;
                signature += '|';
                signature += row.mSectionId;
                signature += '|';
                signature += row.mSectionHeader;
                signature += '|';
                signature += row.mSubsection;
                signature += '|';
                signature += MyGUI::utility::toString(row.mIndent);
                signature += '|';
                signature += row.mIconPath;
                signature += '|';
                signature += row.mIconBackgroundPath;
                signature += '|';
                signature += MyGUI::utility::toString(row.mBase);
                signature += '|';
                signature += MyGUI::utility::toString(row.mModified);
                signature += '|';
                signature += MyGUI::utility::toString(row.mProgress);
                signature += '|';
                signature += MyGUI::utility::toString(row.mMaxLevel);
                signature += '|';
                signature += row.mShowProgress ? "1" : "0";
                signature += '|';
                signature += MyGUI::utility::toString(row.mOrder);
                signature += '|';
            }
            for (const auto& bar : row.mTooltipProgressBars)
            {
                signature += MyGUI::utility::toString(bar.mValue);
                signature += ':';
                signature += MyGUI::utility::toString(bar.mMaxValue);
                signature += ':';
                signature += bar.mLabel;
                signature += ';';
            }
            signature += '\n';
        }
        return signature;
    }

    MyGUI::Widget* createControllerHighlight(MyGUI::Widget* parent, const MyGUI::IntCoord& coord)
    {
        if (!parent)
            return nullptr;

        auto* highlight
            = parent->createWidget<MyGUI::Widget>(getControllerHighlightSkin(), coord, MyGUI::Align::Default);
        highlight->setNeedMouseFocus(false);
        highlight->setDepth(1);
        highlight->setVisible(false);
        return highlight;
    }

}

namespace MWGui
{
    StatsWindow::StatsWindow(DragAndDrop* drag)
        : WindowPinnableBase("openmw_stats_window.layout")
        , NoDrop(drag, mMainWidget)
        , mSkillView(nullptr)
        , mReputation(0)
        , mBounty(0)
        , mChanged(true)
        , mMinFullWidth(mMainWidget->getSize().width)
    {

        const MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();
        getWidget(mAttributeView, "AttributeView");
        MyGUI::IntCoord coord{ 0, 0, 204, 18 };
        const MyGUI::Align alignment = MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch;
        for (const ESM::Attribute& attribute : store.get<ESM::Attribute>())
        {
            auto* box = mAttributeView->createWidget<MyGUI::Button>({}, coord, alignment);
            box->setUserString("ToolTipDynamic", "Stats");
            box->setUserString("ToolTipType", "Layout");
            box->setUserString("ToolTipLayout", "AttributeToolTip");
            box->setUserString("Caption_AttributeName", attribute.mName);
            box->setUserString("Caption_AttributeDescription", attribute.mDescription);
            box->setUserString("ImageTexture_AttributeImage", attribute.mIcon);
            coord.top += coord.height;
            auto* name = box->createWidget<MyGUI::TextBox>("SandTextController", { 0, 0, 160, 18 }, alignment);
            name->setNeedMouseFocus(false);
            name->setCaption(attribute.mName);
            auto* value = box->createWidget<MyGUI::TextBox>(
                "SandTextRightController", { 160, 0, 44, 18 }, MyGUI::Align::Right | MyGUI::Align::Top);
            value->setNeedMouseFocus(false);
            mAttributeWidgets.emplace(attribute.mId, value);
            mAttributeControllerEntries.push_back({ box, name, value });
        }

        getWidget(mSkillView, "SkillView");
        getWidget(mLeftPane, "LeftPane");
        getWidget(mRightPane, "RightPane");
        getWidget(mLeftHealthBox, "LeftHealthBox");
        getWidget(mLeftLevelBox, "LeftLevelBox");
        getWidget(mLeftAttributesBox, "LeftAttributesBox");

        if (mLeftHealthBox)
            mLeftHealthDefaultCoord = mLeftHealthBox->getCoord();
        if (mLeftLevelBox)
            mLeftLevelDefaultCoord = mLeftLevelBox->getCoord();
        if (mLeftAttributesBox)
            mLeftAttributesDefaultCoord = mLeftAttributesBox->getCoord();
        if (mAttributeView)
            mAttributeViewDefaultCoord = mAttributeView->getCoord();

        if (mLeftAttributesBox)
        {
            mAttributesHeader = mLeftAttributesBox->createWidget<MyGUI::TextBox>("SandBrightText",
                MyGUI::IntCoord(4, 4, std::max(0, mLeftAttributesBox->getWidth() - 8), 18),
                MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
            mAttributesHeader->setCaption("Attributes");
            mAttributesHeader->setVisible(false);
            mAttributesHeader->setNeedMouseFocus(false);
        }

        if (mLeftPane)
        {
            mLeftProgressBox = mLeftPane->createWidget<MyGUI::Widget>("MW_Box",
                MyGUI::IntCoord(mLeftAttributesDefaultCoord.left,
                    mLeftHealthDefaultCoord.top + mLeftHealthDefaultCoord.height + 8, mLeftAttributesDefaultCoord.width,
                    60),
                MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
            mLeftProgressBox->setVisible(false);

            mLeftCustomBox = mLeftPane->createWidget<MyGUI::Widget>("MW_Box",
                MyGUI::IntCoord(mLeftAttributesDefaultCoord.left, mLeftAttributesDefaultCoord.top,
                    mLeftAttributesDefaultCoord.width, 60),
                MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
            mLeftCustomBox->setVisible(false);
            mLeftCustomScroll = mLeftCustomBox->createWidget<MyGUI::ScrollView>("MW_ScrollView",
                MyGUI::IntCoord(0, 0, std::max(0, mLeftAttributesDefaultCoord.width), 52), MyGUI::Align::Stretch);
            mLeftCustomScroll->setCanvasAlign(MyGUI::Align::Left | MyGUI::Align::Top);
            mLeftCustomScroll->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
            mLeftCustomContent = mLeftCustomScroll->createWidget<MyGUI::Widget>("",
                MyGUI::IntCoord(0, 0, std::max(0, mLeftAttributesDefaultCoord.width - 22), 52),
                MyGUI::Align::Left | MyGUI::Align::Top);
            mLeftCustomContent->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
        }

        for (const ESM::Skill& skill : store.get<ESM::Skill>())
        {
            mSkillValues.emplace(skill.mId, MWMechanics::SkillValue());
            mSkillWidgetMap.emplace(skill.mId, std::make_pair<MyGUI::TextBox*, MyGUI::TextBox*>(nullptr, nullptr));
        }

        MyGUI::Window* t = mMainWidget->castType<MyGUI::Window>();
        t->eventWindowChangeCoord += MyGUI::newDelegate(this, &StatsWindow::onWindowResize);

        {
            MyGUI::Widget* healthWidget = nullptr;
            MyGUI::Widget* magickaWidget = nullptr;
            MyGUI::Widget* fatigueWidget = nullptr;
            MyGUI::TextBox* healthName = nullptr;
            MyGUI::TextBox* magickaName = nullptr;
            MyGUI::TextBox* fatigueName = nullptr;

            getWidget(healthWidget, "Health");
            getWidget(magickaWidget, "Magicka");
            getWidget(fatigueWidget, "Fatigue");
            getWidget(healthName, "Health_str");
            getWidget(magickaName, "Magicka_str");
            getWidget(fatigueName, "Fatigue_str");

            if (healthWidget)
                healthWidget->setUserString("ToolTipDynamic", "Stats");
            if (magickaWidget)
                magickaWidget->setUserString("ToolTipDynamic", "Stats");
            if (fatigueWidget)
                fatigueWidget->setUserString("ToolTipDynamic", "Stats");

            addStaticControllerEntry(healthWidget, { healthName });
            addStaticControllerEntry(magickaWidget, { magickaName });
            addStaticControllerEntry(fatigueWidget, { fatigueName });

            MyGUI::Widget* levelWidget = nullptr;
            MyGUI::Widget* raceWidget = nullptr;
            MyGUI::Widget* classWidget = nullptr;
            MyGUI::Widget* nameWidget = nullptr;
            MyGUI::TextBox* levelName = nullptr;
            MyGUI::TextBox* raceName = nullptr;
            MyGUI::TextBox* className = nullptr;
            MyGUI::TextBox* nameName = nullptr;
            MyGUI::TextBox* levelValue = nullptr;
            MyGUI::TextBox* raceValue = nullptr;
            MyGUI::TextBox* classValue = nullptr;
            MyGUI::TextBox* nameValue = nullptr;

            getWidget(nameWidget, "NameText");
            getWidget(levelWidget, "LevelText");
            getWidget(raceWidget, "RaceText");
            getWidget(classWidget, "ClassText");
            getWidget(nameName, "Name_str");
            getWidget(levelName, "Level_str");
            getWidget(raceName, "Race_str");
            getWidget(className, "Class_str");
            getWidget(nameValue, "NameText");
            getWidget(levelValue, "LevelText");
            getWidget(raceValue, "RaceText");
            getWidget(classValue, "ClassText");

            if (levelWidget)
                levelWidget->setUserString("ToolTipDynamic", "Stats");
            if (levelName)
                levelName->setUserString("ToolTipDynamic", "Stats");

            mNameRow = nameName ? nameName->getParent() : nullptr;
            mLevelRow = levelName ? levelName->getParent() : nullptr;
            mRaceRow = raceName ? raceName->getParent() : nullptr;
            mClassRow = className ? className->getParent() : nullptr;

            if (mLevelRow)
                mLevelRowDefaultTop = mLevelRow->getTop();
            if (mRaceRow)
                mRaceRowDefaultTop = mRaceRow->getTop();
            if (mClassRow)
                mClassRowDefaultTop = mClassRow->getTop();

            if (mNameRow && mNameRow->getParent())
                mNameHighlight
                    = createControllerHighlight(mNameRow->getParent(), MyGUI::IntCoord(mNameRow->getCoord()));
            if (mLevelRow && mLevelRow->getParent())
                mLevelHighlight
                    = createControllerHighlight(mLevelRow->getParent(), MyGUI::IntCoord(mLevelRow->getCoord()));
            if (mRaceRow && mRaceRow->getParent())
                mRaceHighlight
                    = createControllerHighlight(mRaceRow->getParent(), MyGUI::IntCoord(mRaceRow->getCoord()));
            if (mClassRow && mClassRow->getParent())
                mClassHighlight
                    = createControllerHighlight(mClassRow->getParent(), MyGUI::IntCoord(mClassRow->getCoord()));

            addStaticControllerEntry(nameWidget, { nameName, nameValue }, mNameHighlight, false);
            addStaticControllerEntry(levelWidget, { levelName, levelValue }, mLevelHighlight, false);
            addStaticControllerEntry(raceWidget, { raceName, raceValue }, mRaceHighlight, false);
            addStaticControllerEntry(classWidget, { className, classValue }, mClassHighlight, false);
        }

        if (Settings::gui().mControllerMenus)
        {
            setPinButtonVisible(false);
            mControllerButtons = {};
            mControllerButtons.mB = "#{Interface:Back}";
            mControllerButtons.mY = "#{Interface:Info}";
            if (Settings::gui().mXboxTabOrder)
            {
                mControllerButtons.mL2 = "#{Interface:Map}";
                mControllerButtons.mR2 = "#{Interface:Inventory}";
            }
            else
            {
                mControllerButtons.mL2 = "#{Interface:Magic}";
                mControllerButtons.mR2 = "#{Interface:Map}";
            }
            mDisableGamepadCursor = true;
        }

        if (t)
        {
            const MyGUI::IntSize viewSize = MyGUI::RenderManager::getInstance().getViewSize();
            t->setCoord(getFixedWindowCoord(viewSize));
        }
        onWindowResize(t);
    }

    ControllerButtons* StatsWindow::getControllerButtons()
    {
        if (Settings::gui().mControllerMenus)
        {
            const bool skipMap = MWBase::Environment::get().getWindowManager()->isCrassifiedNavigationEnabled();
            if (Settings::gui().mXboxTabOrder)
            {
                mControllerButtons.mL2 = skipMap ? "#{Interface:Magic}" : "#{Interface:Map}";
                mControllerButtons.mR2 = "#{Interface:Inventory}";
            }
            else
            {
                mControllerButtons.mL2 = "#{Interface:Magic}";
                mControllerButtons.mR2 = skipMap ? "#{Interface:Inventory}" : "#{Interface:Map}";
            }
        }

        return &mControllerButtons;
    }

    void StatsWindow::onOpen()
    {
        resetFixedWindowGeometry();
        onWindowResize(mMainWidget->castType<MyGUI::Window>());

        const MyGUI::IntSize skillViewSize = mSkillView ? mSkillView->getSize() : MyGUI::IntSize(0, 0);
        if (!mSkillWidgets.empty() && skillViewSize == mLastSkillViewSize)
            return;

        if (!mMajorSkills.empty() || !mMinorSkills.empty())
        {
            updateSkillArea();
            return;
        }

        MWWorld::Ptr player = MWMechanics::getPlayer();
        if (player.isEmpty() || !player.getClass().isNpc())
            return;

        const MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();
        const ESM::Class* cls = store.get<ESM::Class>().search(player.get<ESM::NPC>()->mBase->mClass);
        if (!cls)
            return;

        const size_t size = cls->mData.mSkills.size();
        std::vector<ESM::RefId> majorSkills(size);
        std::vector<ESM::RefId> minorSkills(size);
        for (size_t i = 0; i < size; ++i)
        {
            minorSkills[i] = cls->mData.mSkills[i][0];
            majorSkills[i] = cls->mData.mSkills[i][1];
        }
        configureSkills(majorSkills, minorSkills);
    }

    void StatsWindow::onMouseWheel(MyGUI::Widget* /*sender*/, int rel)
    {
        if (mSkillView->getCanvasSize().height <= mSkillView->getHeight())
            return;

        const float scaledStep = rel * 0.3f;
        const int scrollDelta = scaledStep > 0.f ? std::max(1, static_cast<int>(std::floor(scaledStep)))
                                                 : std::min(-1, static_cast<int>(std::ceil(scaledStep)));
        const int minOffset = std::min(0, mSkillView->getHeight() - mSkillView->getCanvasSize().height);
        const int newOffset = std::clamp(mSkillView->getViewOffset().top + scrollDelta, minOffset, 0);
        mSkillView->setViewOffset(MyGUI::IntPoint(0, newOffset));
    }

    void StatsWindow::onLeftCustomMouseWheel(MyGUI::Widget* /*sender*/, int rel)
    {
        if (!mLeftCustomScroll || mLeftCustomScroll->getCanvasSize().height <= mLeftCustomScroll->getHeight())
            return;

        const float scaledStep = rel * 0.3f;
        const int scrollDelta = scaledStep > 0.f ? std::max(1, static_cast<int>(std::floor(scaledStep)))
                                                 : std::min(-1, static_cast<int>(std::ceil(scaledStep)));
        const int minOffset = std::min(0, mLeftCustomScroll->getHeight() - mLeftCustomScroll->getCanvasSize().height);
        const int newOffset = std::clamp(mLeftCustomScroll->getViewOffset().top + scrollDelta, minOffset, 0);
        mLeftCustomScroll->setViewOffset(MyGUI::IntPoint(0, newOffset));
        updateLeftCustomMouseFocus();
    }

    int StatsWindow::getStatsLineHeight() const
    {
        if (!mAttributeControllerEntries.empty() && mAttributeControllerEntries.front().mTooltipWidget)
            return std::max(1, mAttributeControllerEntries.front().mTooltipWidget->getHeight());

        const int fallbackHeight = Settings::gui().mFontSize + 2;
        return fallbackHeight > 0 ? fallbackHeight : 18;
    }

    int StatsWindow::getPreferredAttributeValueColumnWidth() const
    {
        int maxValueTextWidth = 0;
        for (const AttributeControllerEntry& entry : mAttributeControllerEntries)
        {
            if (entry.mValueWidget)
                maxValueTextWidth = std::max(maxValueTextWidth, entry.mValueWidget->getTextSize().width);
        }
        for (const InjectedAttributeRow& row : mInjectedAttributeRows)
        {
            if (row.mValueWidget)
                maxValueTextWidth = std::max(maxValueTextWidth, row.mValueWidget->getTextSize().width);
        }

        // Keep a minimum width for right-aligned numeric values while adapting to scaled fonts.
        return std::max(44, maxValueTextWidth + 12);
    }

    int StatsWindow::getMinLeftPaneWidthForAttributeLabels() const
    {
        if (!mAttributeView || mLeftPane == nullptr)
            return 0;

        int maxNameTextWidth = 0;
        for (const AttributeControllerEntry& entry : mAttributeControllerEntries)
        {
            if (entry.mNameWidget)
                maxNameTextWidth = std::max(maxNameTextWidth, entry.mNameWidget->getTextSize().width);
        }

        if (maxNameTextWidth <= 0)
            return 0;

        const int valueWidth = getPreferredAttributeValueColumnWidth();
        const int minNameWidth = maxNameTextWidth + 8;
        const int requiredRowWidth = minNameWidth + valueWidth;
        const int rowPadding = std::max(0, mLeftPane->getWidth() - mAttributeView->getWidth());
        return requiredRowWidth + rowPadding;
    }

    void StatsWindow::onWindowResize(MyGUI::Window* window)
    {
        const MyGUI::IntCoord clientCoord = window->getClientCoord();
        int windowWidth = clientCoord.width;
        int windowHeight = clientCoord.height;

        // initial values defined in openmw_stats_window.layout, if custom options are not present in .layout, a default
        // is loaded
        float leftPaneRatio = 0.44f;
        if (mLeftPane->isUserString("LeftPaneRatio"))
            leftPaneRatio = MyGUI::utility::parseFloat(mLeftPane->getUserString("LeftPaneRatio"));

        int leftOffsetWidth = 24;
        if (mLeftPane->isUserString("LeftOffsetWidth"))
            leftOffsetWidth = MyGUI::utility::parseInt(mLeftPane->getUserString("LeftOffsetWidth"));

        int minLeftWidth = static_cast<int>(mMinFullWidth * leftPaneRatio);
        minLeftWidth = std::max(minLeftWidth, getMinLeftPaneWidthForAttributeLabels());
        int minLeftOffsetWidth = minLeftWidth + leftOffsetWidth;

        // if there's no space for right pane
        mRightPane->setVisible(windowWidth >= minLeftOffsetWidth);
        if (!mRightPane->getVisible())
        {
            mLeftPane->setCoord(MyGUI::IntCoord(0, 0, windowWidth - leftOffsetWidth, windowHeight));
        }
        // if there's some space for right pane
        else if (windowWidth < mMinFullWidth)
        {
            const int leftWidth = std::max(0, minLeftWidth);
            const int rightWidth = std::max(0, windowWidth - leftWidth);
            mLeftPane->setCoord(MyGUI::IntCoord(0, 0, leftWidth, windowHeight));
            mRightPane->setCoord(MyGUI::IntCoord(leftWidth, 0, rightWidth, windowHeight));
        }
        // if there's enough space for both panes
        else
        {
            const int leftWidth = std::max(0, static_cast<int>(leftPaneRatio * windowWidth));
            const int rightWidth = std::max(0, windowWidth - leftWidth);
            mLeftPane->setCoord(MyGUI::IntCoord(0, 0, leftWidth, windowHeight));
            mRightPane->setCoord(MyGUI::IntCoord(leftWidth, 0, rightWidth, windowHeight));
        }

        // Canvas size must be expressed with VScroll disabled, otherwise MyGUI would expand the scroll area when the
        // scrollbar is hidden
        mSkillView->setVisibleVScroll(false);
        mSkillView->setCanvasSize(mSkillView->getWidth(), mSkillView->getCanvasSize().height);
        mSkillView->setVisibleVScroll(true);

        if ((!mLeftCustomBox || !mLeftCustomBox->getVisible())
            && (!mLeftProgressBox || !mLeftProgressBox->getVisible()))
        {
            if (mLeftHealthBox)
                mLeftHealthDefaultCoord = mLeftHealthBox->getCoord();
            if (mLeftLevelBox)
                mLeftLevelDefaultCoord = mLeftLevelBox->getCoord();
            if (mLeftAttributesBox)
                mLeftAttributesDefaultCoord = mLeftAttributesBox->getCoord();
        }

        updateStaticHighlights();
        mChanged = true;
    }

    void StatsWindow::updateStaticHighlights()
    {
        if (mNameHighlight && mNameRow)
            mNameHighlight->setCoord(mNameRow->getCoord());
        if (mLevelHighlight && mLevelRow)
            mLevelHighlight->setCoord(mLevelRow->getCoord());
        if (mRaceHighlight && mRaceRow)
            mRaceHighlight->setCoord(mRaceRow->getCoord());
        if (mClassHighlight && mClassRow)
            mClassHighlight->setCoord(mClassRow->getCoord());
    }

    void StatsWindow::setBar(const std::string& name, const std::string& tname, int val, int max)
    {
        MyGUI::ProgressBar* pt;
        getWidget(pt, name);

        std::stringstream out;
        out << val << "/" << max;
        setText(tname, out.str());

        pt->setProgressRange(std::max(0, max));
        pt->setProgressPosition(std::max(0, val));
    }

    void StatsWindow::setPlayerName(const std::string& playerName)
    {
        MyGUI::TextBox* nameValue = nullptr;
        MyGUI::TextBox* nameLabel = nullptr;
        getWidget(nameValue, "NameText");
        getWidget(nameLabel, "Name_str");
        if (nameValue)
            nameValue->setCaption(playerName);
        if (nameLabel)
        {
            const std::string label = nameLabel->getCaption().asUTF8();
            if (nameValue)
            {
                nameValue->setUserString("CollapsedLabel", label);
                nameValue->setUserString("CollapsedValue", playerName);
            }
            nameLabel->setUserString("CollapsedLabel", label);
            nameLabel->setUserString("CollapsedValue", playerName);
        }
        mMainWidget->castType<MyGUI::Window>()->setCaption(playerName);
    }

    void StatsWindow::setAttribute(ESM::RefId id, const MWMechanics::AttributeValue& value)
    {
        auto it = mAttributeWidgets.find(id);
        if (it != mAttributeWidgets.end())
        {
            MyGUI::TextBox* box = it->second;
            box->setCaption(std::to_string(static_cast<int>(value.getModified())));
            std::string state = "normal";
            if (value.getModified() > value.getBase())
                state = "increased";
            else if (value.getModified() < value.getBase())
                state = "decreased";
            box->_setWidgetState(state);
            setControllerWidgetBaseState(box, state);

            if (MyGUI::Widget* tooltipWidget = box->getParent())
            {
                const std::string label = std::string(tooltipWidget->getUserString("Caption_AttributeName"));
                tooltipWidget->setUserString("CollapsedLabel", label);
                tooltipWidget->setUserString("CollapsedValue", std::to_string(static_cast<int>(value.getModified())));
                configureStructuredStatsTooltip(tooltipWidget, "AttributeToolTip", label, {},
                    std::string(tooltipWidget->getUserString("Caption_AttributeDescription")));
                const auto overrideIt = mTranslatedVanillaLineOverrides.find(id.serializeText());
                if (overrideIt != mTranslatedVanillaLineOverrides.end() && !overrideIt->second.mDescription.empty())
                {
                    tooltipWidget->setUserString("Caption_AttributeDescription", overrideIt->second.mDescription);
                    configureStructuredStatsTooltip(
                        tooltipWidget, "AttributeToolTip", label, {}, overrideIt->second.mDescription);
                }
            }
        }
    }

    void StatsWindow::setValue(std::string_view id, const MWMechanics::DynamicStat<float>& value)
    {
        int current = static_cast<int>(value.getCurrent());
        int modified = static_cast<int>(value.getModified(false));

        // Fatigue can be negative
        if (id != "FBar")
            current = std::max(0, current);

        setBar(std::string(id), std::string(id) + "T", current, modified);

        // health, magicka, fatigue tooltip
        MyGUI::Widget* w;
        std::string valStr = MyGUI::utility::toString(current) + " / " + MyGUI::utility::toString(modified);
        auto setCollapsedPair = [&](const char* labelWidgetName, MyGUI::Widget* tooltipWidget,
                                    const std::string& text) {
            MyGUI::TextBox* labelWidget = nullptr;
            getWidget(labelWidget, labelWidgetName);
            const std::string label = labelWidget ? labelWidget->getCaption().asUTF8() : std::string(labelWidgetName);
            tooltipWidget->setUserString("CollapsedLabel", label);
            tooltipWidget->setUserString("CollapsedValue", text);
        };
        if (id == "HBar")
        {
            getWidget(w, "Health");
            std::string description = "#{sHealthDesc}";
            const auto overrideIt = mTranslatedVanillaLineOverrides.find("health");
            if (overrideIt != mTranslatedVanillaLineOverrides.end() && !overrideIt->second.mDescription.empty())
                description = overrideIt->second.mDescription;
            w->setUserString("Caption_HealthDescription", description);
            setCollapsedPair("Health_str", w, valStr);
        }
        else if (id == "MBar")
        {
            getWidget(w, "Magicka");
            std::string description = "#{sMagDesc}";
            const auto overrideIt = mTranslatedVanillaLineOverrides.find("magicka");
            if (overrideIt != mTranslatedVanillaLineOverrides.end() && !overrideIt->second.mDescription.empty())
                description = overrideIt->second.mDescription;
            w->setUserString("Caption_HealthDescription", description);
            setCollapsedPair("Magicka_str", w, valStr);
        }
        else if (id == "FBar")
        {
            getWidget(w, "Fatigue");
            std::string description = "#{sFatDesc}";
            const auto overrideIt = mTranslatedVanillaLineOverrides.find("fatigue");
            if (overrideIt != mTranslatedVanillaLineOverrides.end() && !overrideIt->second.mDescription.empty())
                description = overrideIt->second.mDescription;
            w->setUserString("Caption_HealthDescription", description);
            setCollapsedPair("Fatigue_str", w, valStr);
        }
    }

    void StatsWindow::setValue(std::string_view id, const std::string& value)
    {
        if (id == "name")
            setPlayerName(value);
        else if (id == "race")
        {
            setText("RaceText", value);
            auto setCollapsed = [&](const char* widgetName, const char* labelWidgetName) {
                MyGUI::Widget* w = nullptr;
                MyGUI::TextBox* label = nullptr;
                getWidget(w, widgetName);
                getWidget(label, labelWidgetName);
                if (w && label)
                {
                    w->setUserString("CollapsedLabel", label->getCaption().asUTF8());
                    w->setUserString("CollapsedValue", value);
                }
            };
            setCollapsed("RaceText", "Race_str");
            setCollapsed("Race_str", "Race_str");
        }
        else if (id == "class")
        {
            setText("ClassText", value);
            auto setCollapsed = [&](const char* widgetName, const char* labelWidgetName) {
                MyGUI::Widget* w = nullptr;
                MyGUI::TextBox* label = nullptr;
                getWidget(w, widgetName);
                getWidget(label, labelWidgetName);
                if (w && label)
                {
                    w->setUserString("CollapsedLabel", label->getCaption().asUTF8());
                    w->setUserString("CollapsedValue", value);
                }
            };
            setCollapsed("ClassText", "Class_str");
            setCollapsed("Class_str", "Class_str");
        }
    }

    void StatsWindow::setValue(std::string_view id, int value)
    {
        if (id == "level")
        {
            std::ostringstream text;
            text << value;
            setText("LevelText", text.str());
            auto setCollapsed = [&](const char* widgetName, const char* labelWidgetName) {
                MyGUI::Widget* w = nullptr;
                MyGUI::TextBox* label = nullptr;
                getWidget(w, widgetName);
                getWidget(label, labelWidgetName);
                if (w && label)
                {
                    w->setUserString("CollapsedLabel", label->getCaption().asUTF8());
                    w->setUserString("CollapsedValue", text.str());
                }
            };
            setCollapsed("LevelText", "Level_str");
            setCollapsed("Level_str", "Level_str");
        }
    }

    void setSkillProgress(MyGUI::Widget* w, float progress, ESM::RefId skillId)
    {
        MWWorld::Ptr player = MWMechanics::getPlayer();
        const MWWorld::ESMStore& esmStore = *MWBase::Environment::get().getESMStore();

        float progressRequirement = player.getClass().getNpcStats(player).getSkillProgressRequirement(
            skillId, *esmStore.get<ESM::Class>().find(player.get<ESM::NPC>()->mBase->mClass));

        // This is how vanilla MW displays the progress bar (I think). Note it's slightly inaccurate,
        // due to the int casting in the skill levelup logic. Also the progress label could in rare cases
        // reach 100% without the skill levelling up.
        // Leaving the original display logic for now, for consistency with ess-imported savegames.
        int progressPercent = int(float(progress) / float(progressRequirement) * 100.f + 0.5f);

        w->setUserString("Caption_SkillProgressText", MyGUI::utility::toString(progressPercent) + "/100");
        w->setUserString("RangePosition_SkillProgress", MyGUI::utility::toString(progressPercent));
    }

    void setCustomSkillProgress(MyGUI::Widget* w, float progress)
    {
        const int progressPercent = std::clamp(static_cast<int>(progress * 100.f + 0.5f), 0, 100);
        w->setUserString("Caption_SkillProgressText", MyGUI::utility::toString(progressPercent) + "/100");
        w->setUserString("RangePosition_SkillProgress", MyGUI::utility::toString(progressPercent));
    }

    // This populates the SkillToolTip progress fields, so it must only be used for actual custom skills.
    void applyCustomSkillProgress(MyGUI::Widget* widget, bool showProgress, int base, int maxLevel, float progress)
    {
        if (!widget)
            return;

        widget->setUserString("Range_SkillProgress", "100");

        if (!showProgress)
        {
            widget->setUserString("Visible_SkillMaxed", "false");
            widget->setUserString("UserData^Hidden_SkillMaxed", "true");
            widget->setUserString("Visible_SkillProgressVBox", "false");
            widget->setUserString("UserData^Hidden_SkillProgressVBox", "true");
            return;
        }

        const bool hasMax = maxLevel > 0;
        const bool isMaxed = hasMax && base >= maxLevel;
        if (isMaxed)
        {
            widget->setUserString("Visible_SkillMaxed", "true");
            widget->setUserString("UserData^Hidden_SkillMaxed", "false");
            widget->setUserString("Visible_SkillProgressVBox", "false");
            widget->setUserString("UserData^Hidden_SkillProgressVBox", "true");
            return;
        }

        widget->setUserString("Visible_SkillMaxed", "false");
        widget->setUserString("UserData^Hidden_SkillMaxed", "true");
        widget->setUserString("Visible_SkillProgressVBox", "true");
        widget->setUserString("UserData^Hidden_SkillProgressVBox", "false");
        setCustomSkillProgress(widget, std::clamp(progress, 0.f, 1.f));
    }

    template <class ProgressBars>
    void setStructuredStatsTooltipProgressBarsImpl(MyGUI::Widget* widget, const ProgressBars& bars)
    {
        if (!widget)
            return;

        constexpr int maxStructuredTooltipBars = 8;
        for (int i = 1; i <= maxStructuredTooltipBars; ++i)
        {
            const std::string suffix = std::to_string(i);
            widget->clearUserString("StatsTooltipProgressBarLabel" + suffix);
            widget->clearUserString("StatsTooltipProgressBarValue" + suffix);
            widget->clearUserString("StatsTooltipProgressBarMax" + suffix);
        }

        const int count = std::min<int>(static_cast<int>(bars.size()), maxStructuredTooltipBars);
        widget->setUserString("StatsTooltipProgressBarCount", MyGUI::utility::toString(count));
        for (int i = 0; i < count; ++i)
        {
            const auto& bar = bars[static_cast<std::size_t>(i)];
            const std::string suffix = std::to_string(i + 1);
            widget->setUserString("StatsTooltipProgressBarLabel" + suffix, bar.mLabel);
            widget->setUserString("StatsTooltipProgressBarValue" + suffix, MyGUI::utility::toString(bar.mValue));
            widget->setUserString("StatsTooltipProgressBarMax" + suffix, MyGUI::utility::toString(bar.mMaxValue));
        }
    }

    void applyCustomSectionTooltip(MyGUI::Widget* widget, std::string_view name, std::string_view description,
        std::string_view iconPath, std::string_view iconBackgroundPath, std::string_view iconColor,
        std::string_view iconBackgroundColor, std::string_view tooltipTitle = {}, std::string_view tooltipSubtitle = {},
        const std::vector<MWBase::LuaManager::CustomSkillForStatsWindow::TooltipProgressBar>& tooltipProgressBars = {})
    {
        if (!widget)
            return;
        const std::string resolvedTitle = tooltipTitle.empty() ? std::string(name) : std::string(tooltipTitle);
        const std::string resolvedSubtitle(tooltipSubtitle);
        const bool useSkillNoProgressLayout
            = !iconPath.empty() || !iconBackgroundPath.empty() || !tooltipProgressBars.empty();
        if (useSkillNoProgressLayout)
        {
            widget->setUserString("ToolTipDynamic", "Stats");
            widget->setUserString("ToolTipType", "Layout");
            widget->setUserString("StatsTooltipTitle", resolvedTitle);
            widget->setUserString("StatsTooltipSubtitle", resolvedSubtitle);
            widget->setUserString("StatsTooltipDescription", std::string(description));
            widget->setUserString("StatsTooltipIcon", std::string(iconPath));
            if (!iconBackgroundPath.empty())
                widget->setUserString("StatsTooltipIconBackground", std::string(iconBackgroundPath));
            else
                widget->clearUserString("StatsTooltipIconBackground");
            if (!iconColor.empty())
                widget->setUserString("StatsTooltipIconColor", std::string(iconColor));
            else
                widget->clearUserString("StatsTooltipIconColor");
            if (!iconBackgroundColor.empty())
                widget->setUserString("StatsTooltipIconBackgroundColor", std::string(iconBackgroundColor));
            else
                widget->clearUserString("StatsTooltipIconBackgroundColor");
            setStructuredStatsTooltipProgressBarsImpl(widget, tooltipProgressBars);
            if ((!iconPath.empty() || !iconBackgroundPath.empty()) && hasSingleVisibleLine(description))
            {
                widget->setUserString("ToolTipLayout", "CompactToolTip");
                widget->setUserString("Caption_CompactName", MyGUI::TextIterator::toTagsString(std::string(name)));
                widget->setUserString("Caption_CompactDescription", std::string(description));
                widget->setUserString("ImageTexture_CompactImage", std::string(iconPath));
                if (!iconBackgroundPath.empty())
                    widget->setUserString("ImageTexture_CompactImageBackground", std::string(iconBackgroundPath));
                else
                    widget->clearUserString("ImageTexture_CompactImageBackground");
                if (!iconColor.empty())
                    widget->setUserString("ImageColour_CompactImage", std::string(iconColor));
                else
                    widget->clearUserString("ImageColour_CompactImage");
                if (!iconBackgroundColor.empty())
                    widget->setUserString("ImageColour_CompactImageBackground", std::string(iconBackgroundColor));
                else
                    widget->clearUserString("ImageColour_CompactImageBackground");
            }
            else
            {
                widget->setUserString("ToolTipLayout", "SkillNoProgressToolTip");
                widget->setUserString("Caption_SkillNoProgressName", MyGUI::TextIterator::toTagsString(resolvedTitle));
                widget->setUserString("Caption_SkillNoProgressDescription", std::string(description));
                widget->setUserString("Caption_SkillNoProgressAttribute", resolvedSubtitle);
                widget->setUserString("ImageTexture_SkillNoProgressImage", std::string(iconPath));
            }
            if (!iconColor.empty())
                widget->setUserString("ImageColour_SkillNoProgressImage", std::string(iconColor));
            else
                widget->clearUserString("ImageColour_SkillNoProgressImage");
            if (!iconBackgroundPath.empty())
                widget->setUserString("ImageTexture_SkillImageBackground", std::string(iconBackgroundPath));
            else
                widget->clearUserString("ImageTexture_SkillImageBackground");
            if (!iconBackgroundColor.empty())
                widget->setUserString("ImageColour_SkillImageBackground", std::string(iconBackgroundColor));
            else
                widget->clearUserString("ImageColour_SkillImageBackground");
            return;
        }

        const std::string descriptionString(description);
        const std::string nameString(name);
        const bool useMultilineTooltip
            = descriptionString.find('\n') != std::string::npos || descriptionString.size() > 80;
        const bool hasParagraphBreak = descriptionString.find("\n\n") != std::string::npos;
        const bool centerAlign = descriptionString == nameString || hasParagraphBreak
            || (descriptionString.find('\n') == std::string::npos && descriptionString.size() <= 40);
        if (useMultilineTooltip)
        {
            widget->setUserString("ToolTipDynamic", "Stats");
            widget->setUserString("ToolTipType", "Layout");
            widget->setUserString("StatsTooltipTitle", resolvedTitle);
            widget->setUserString("StatsTooltipSubtitle", resolvedSubtitle);
            widget->setUserString("StatsTooltipDescription", std::string(description));
            widget->setUserString("StatsTooltipIcon", "");
            setStructuredStatsTooltipProgressBarsImpl(widget, tooltipProgressBars);
            if (!tooltipTitle.empty())
            {
                widget->setUserString("ToolTipLayout", "SkillNoProgressToolTip");
                widget->setUserString("Caption_SkillNoProgressName", MyGUI::TextIterator::toTagsString(resolvedTitle));
                widget->setUserString("Caption_SkillNoProgressDescription", std::string(description));
                widget->setUserString("Caption_SkillNoProgressAttribute", resolvedSubtitle);
                widget->setUserString("ImageTexture_SkillNoProgressImage", "");
            }
            else
            {
                widget->setUserString("ToolTipLayout", "TextToolTip");
                widget->setUserString("Caption_Text", descriptionString);
                widget->setUserString("TextAlign_Text", centerAlign ? "Center Top" : "Left Top");
            }
        }
        else
        {
            widget->setUserString("ToolTipDynamic", "Stats");
            widget->setUserString("ToolTipType", "Layout");
            widget->setUserString("StatsTooltipTitle", resolvedTitle);
            widget->setUserString("StatsTooltipSubtitle", resolvedSubtitle);
            widget->setUserString("StatsTooltipDescription", std::string(description));
            widget->setUserString("StatsTooltipIcon", "");
            setStructuredStatsTooltipProgressBarsImpl(widget, tooltipProgressBars);
            if (!tooltipTitle.empty())
            {
                widget->setUserString("ToolTipLayout", "SkillNoProgressToolTip");
                widget->setUserString("Caption_SkillNoProgressName", MyGUI::TextIterator::toTagsString(resolvedTitle));
                widget->setUserString("Caption_SkillNoProgressDescription", std::string(description));
                widget->setUserString("Caption_SkillNoProgressAttribute", resolvedSubtitle);
                widget->setUserString("ImageTexture_SkillNoProgressImage", "");
            }
            else
            {
                widget->setUserString("ToolTipLayout", "TextToolTipOneLine");
                widget->setUserString("Caption_TextOneLine", descriptionString);
                widget->setUserString("TextAlign_TextOneLine", centerAlign ? "Center Top" : "Left Top");
            }
        }
    }

    void StatsWindow::clearStructuredStatsTooltip(MyGUI::Widget* widget) const
    {
        if (!widget)
            return;

        widget->clearUserString("StatsTooltipTitle");
        widget->clearUserString("StatsTooltipSubtitle");
        widget->clearUserString("StatsTooltipDescription");
        widget->clearUserString("StatsTooltipIcon");
        widget->clearUserString("StatsTooltipIconBackground");
        widget->clearUserString("StatsTooltipIconColor");
        widget->clearUserString("StatsTooltipIconBackgroundColor");
        widget->clearUserString("StatsTooltipProgressBarCount");
        for (int i = 1; i <= 8; ++i)
        {
            const std::string suffix = std::to_string(i);
            widget->clearUserString("StatsTooltipProgressBarLabel" + suffix);
            widget->clearUserString("StatsTooltipProgressBarValue" + suffix);
            widget->clearUserString("StatsTooltipProgressBarMax" + suffix);
        }
    }

    void StatsWindow::configureStructuredStatsTooltip(MyGUI::Widget* widget, std::string_view layout,
        std::string_view title, std::string_view subtitle, std::string_view description, std::string_view iconPath,
        std::string_view iconBackgroundPath, std::string_view iconColor, std::string_view iconBackgroundColor) const
    {
        if (!widget)
            return;

        clearStructuredStatsTooltip(widget);
        widget->setUserString("ToolTipDynamic", "Stats");
        widget->setUserString("ToolTipType", "Layout");
        widget->setUserString("ToolTipLayout", std::string(layout));
        widget->setUserString("StatsTooltipTitle", std::string(title));
        widget->setUserString("StatsTooltipSubtitle", std::string(subtitle));
        widget->setUserString("StatsTooltipDescription", std::string(description));
        widget->setUserString("StatsTooltipIcon", std::string(iconPath));
        if (!iconBackgroundPath.empty())
            widget->setUserString("StatsTooltipIconBackground", std::string(iconBackgroundPath));
        if (!iconColor.empty())
            widget->setUserString("StatsTooltipIconColor", std::string(iconColor));
        if (!iconBackgroundColor.empty())
            widget->setUserString("StatsTooltipIconBackgroundColor", std::string(iconBackgroundColor));
    }

    void StatsWindow::setStructuredStatsTooltipProgressBars(
        MyGUI::Widget* widget, const std::vector<VanillaLineOverride::TooltipProgressBar>& bars) const
    {
        setStructuredStatsTooltipProgressBarsImpl(widget, bars);
    }

    std::string StatsWindow::getSkillAttributeTooltipText(std::string_view attributeId) const
    {
        if (attributeId.empty())
            return {};

        const ESM::RefId attrId = ESM::RefId::deserializeText(std::string(attributeId));
        const MWWorld::ESMStore& esmStore = *MWBase::Environment::get().getESMStore();
        if (const ESM::Attribute* attr = esmStore.get<ESM::Attribute>().search(attrId))
            return "#{sGoverningAttribute}: " + MyGUI::TextIterator::toTagsString(attr->mName);
        return {};
    }

    void StatsWindow::configureCustomSkillTooltipWidget(
        MyGUI::Widget* widget, const MWBase::LuaManager::CustomSkillForStatsWindow& skill) const
    {
        if (!widget)
            return;

        const std::string attributeText = getSkillAttributeTooltipText(skill.mAttributeId);
        const std::string& tooltipTitle = skill.mTooltipTitle.empty() ? skill.mName : skill.mTooltipTitle;
        const std::string& tooltipSubtitle = skill.mTooltipSubtitle.empty() ? attributeText : skill.mTooltipSubtitle;
        configureStructuredStatsTooltip(widget, "SkillToolTip", tooltipTitle, tooltipSubtitle, skill.mDescription,
            skill.mIconPath, skill.mIconBackgroundPath, skill.mIconColor, skill.mIconBackgroundColor);
        setStructuredStatsTooltipProgressBarsImpl(widget, skill.mTooltipProgressBars);
        widget->setUserString("Caption_SkillName", MyGUI::TextIterator::toTagsString(skill.mName));
        widget->setUserString("Caption_SkillDescription", skill.mDescription);
        widget->setUserString("ImageTexture_SkillImage", skill.mIconPath);
        if (!skill.mIconBackgroundPath.empty())
            widget->setUserString("ImageTexture_SkillImageBackground", skill.mIconBackgroundPath);
        else
            widget->clearUserString("ImageTexture_SkillImageBackground");
        widget->setUserString("Caption_SkillAttribute", attributeText);
        applyCustomSkillProgress(widget, skill.mShowProgress, skill.mBase, skill.mMaxLevel, skill.mProgress);
    }

    StatsWindow::BridgeStatsModel StatsWindow::buildBridgeStatsModel(
        std::vector<MWBase::LuaManager::CustomSkillForStatsWindow> raw) const
    {
        BridgeStatsModel model;
        const auto toPane = [](std::string_view value) {
            return normalizePaneId(std::string(value)) == "left" ? CustomSectionPane::Left : CustomSectionPane::Right;
        };
        const auto toPlacement = [](std::string_view value) {
            const std::string normalized = normalizePlacementId(std::string(value));
            if (normalized == "top")
                return CustomSectionPlacement::Top;
            if (normalized == "middle")
                return CustomSectionPlacement::Middle;
            return CustomSectionPlacement::Bottom;
        };
        raw.erase(std::remove_if(raw.begin(), raw.end(),
                      [](const MWBase::LuaManager::CustomSkillForStatsWindow& s) {
                          return !s.mVisible || s.mId.empty() || s.mName.empty();
                      }),
            raw.end());

        std::map<std::string, size_t> sectionIndex;
        for (const MWBase::LuaManager::CustomSkillForStatsWindow& row : raw)
        {
            if (row.mId == "omw-xbox:factions-reputation-left")
            {
                model.mMoveFactionsAndReputationLeft = true;
                model.mUseExtendedAttributesContainer = true;
                continue;
            }
            if (row.mId == "omw-xbox:suppress-bounty")
            {
                model.mSuppressNativeBounty = true;
                continue;
            }
            if (row.mId == "omw-xbox:show-faction-rep-in-tooltip")
            {
                model.mShowFactionRepInTooltip = true;
                continue;
            }

            if (row.mId.rfind("swe:", 0) == 0)
                model.mUseExtendedAttributesContainer = true;

            std::string sectionId = row.mSectionId;
            std::string sectionHeader = row.mSectionHeader;
            std::string pane = normalizePaneId(row.mPane);
            std::string placement = normalizePlacementId(row.mPlacement);

            if (sectionId.empty())
            {
                std::string legacyPane;
                std::string legacyPlacement;
                std::string legacySectionId;
                if (tryParseLegacyStatsMeta(row.mAttributeId, legacyPane, legacyPlacement, legacySectionId))
                {
                    sectionId = legacySectionId;
                    pane = normalizePaneId(legacyPane);
                    placement = normalizePlacementId(legacyPlacement);
                }
                else
                    sectionId = trySectionIdFromSweId(row.mId);

                if (sectionHeader.empty() && !row.mSubsection.empty())
                    sectionHeader = row.mSubsection;
            }

            if (sectionId.empty())
            {
                model.mStandaloneSkills.push_back(row);
                continue;
            }

            const std::string lineId = tryLineIdFromSweId(row.mId);
            if (pane == "left" && isDefaultVanillaLineId(sectionId, lineId))
            {
                VanillaLineOverride& overrideLine = model.mVanillaOverrides[lineId];
                overrideLine.mDescription = row.mDescription;
                overrideLine.mLabelColor = row.mLabelColor;
                overrideLine.mTooltipProgressBars.clear();
                overrideLine.mTooltipProgressBars.reserve(row.mTooltipProgressBars.size());
                for (const auto& bar : row.mTooltipProgressBars)
                {
                    VanillaLineOverride::TooltipProgressBar copy;
                    copy.mValue = bar.mValue;
                    copy.mMaxValue = bar.mMaxValue;
                    copy.mLabel = bar.mLabel;
                    overrideLine.mTooltipProgressBars.push_back(std::move(copy));
                }
                continue;
            }

            const std::string sectionKey = pane + "|" + placement + "|" + sectionId;
            const bool allowEmptySectionHeader = sectionId == "bounty";
            size_t idx = 0;
            const auto found = sectionIndex.find(sectionKey);
            if (found == sectionIndex.end())
            {
                idx = model.mSections.size();
                sectionIndex.emplace(sectionKey, idx);
                CustomSection section;
                section.mKey = sectionKey;
                section.mId = sectionId;
                section.mHeader = sectionHeader.empty() && !allowEmptySectionHeader ? sectionId : sectionHeader;
                section.mPane = toPane(pane);
                section.mPlacement = toPlacement(placement);
                section.mOrder = row.mOrder;
                model.mSections.push_back(std::move(section));
            }
            else
                idx = found->second;

            CustomSection& section = model.mSections[idx];
            section.mId = sectionId;
            if (!sectionHeader.empty() || allowEmptySectionHeader)
                section.mHeader = sectionHeader;
            section.mOrder = std::min(section.mOrder, row.mOrder);

            CustomSectionLine line;
            line.mSourceId = row.mId;
            line.mName = row.mName;
            line.mValue = row.mDisplayValue.empty() ? MyGUI::utility::toString(row.mModified) : row.mDisplayValue;
            line.mIsBirthSign = sectionId == "birthSign" || sourceIdEndsWith(row.mId, "birthSign");
            if (line.mIsBirthSign && !mBirthSignId.empty())
            {
                const MWWorld::ESMStore& store = MWBase::Environment::get().getWorld()->getStore();
                if (const ESM::BirthSign* sign = store.get<ESM::BirthSign>().search(mBirthSignId))
                    line.mValue = sign->mName;
            }
            line.mDescription = row.mDescription;
            line.mTooltipTitle = row.mTooltipTitle;
            line.mTooltipSubtitle = row.mTooltipSubtitle;
            line.mLabelColor = row.mLabelColor;
            line.mIconPath = row.mIconPath;
            line.mIconBackgroundPath = row.mIconBackgroundPath;
            line.mIconColor = row.mIconColor;
            line.mIconBackgroundColor = row.mIconBackgroundColor;
            line.mProgressBarSkin = row.mProgressBarSkin;
            line.mProgressBarColor = row.mProgressBarColor;
            line.mProgressBarTexture = row.mProgressBarTexture;
            line.mProgressBarOverlay = row.mProgressBarOverlay;
            line.mProgressBarOverlayAlpha = row.mProgressBarOverlayAlpha;
            line.mProgressBarArrow.mTexture = row.mProgressBarArrow.mTexture;
            line.mProgressBarArrow.mColor = row.mProgressBarArrow.mColor;
            line.mProgressBarArrow.mAlpha = row.mProgressBarArrow.mAlpha;
            line.mProgressBarArrow.mSizeX = row.mProgressBarArrow.mSizeX;
            line.mProgressBarArrow.mSizeY = row.mProgressBarArrow.mSizeY;
            line.mProgressBarArrow.mPositionX = row.mProgressBarArrow.mPositionX;
            line.mProgressBarArrow.mPositionY = row.mProgressBarArrow.mPositionY;
            line.mProgressBarArrow.mAnchorX = row.mProgressBarArrow.mAnchorX;
            line.mProgressBarArrow.mAnchorY = row.mProgressBarArrow.mAnchorY;
            line.mProgressBarMarkers = row.mProgressBarMarkers;
            for (const auto& overlay : row.mProgressBarBottomOverlays)
            {
                CustomSectionLine::ProgressBarBottomOverlay copy;
                copy.mWidth = overlay.mWidth;
                copy.mHeight = overlay.mHeight;
                copy.mPositionX = overlay.mPositionX;
                copy.mAnchorX = overlay.mAnchorX;
                copy.mColor = overlay.mColor;
                copy.mTexture = overlay.mTexture;
                copy.mAlpha = overlay.mAlpha;
                line.mProgressBarBottomOverlays.push_back(std::move(copy));
            }
            line.mTooltipProgressBars = row.mTooltipProgressBars;
            line.mIndent = std::max(0, row.mIndent);
            line.mBase = row.mBase;
            line.mModified = row.mModified;
            line.mProgress = row.mProgress;
            line.mMaxLevel = row.mMaxLevel;
            line.mShowProgress = row.mShowProgress;
            line.mOrder = row.mOrder;
            section.mLines.push_back(std::move(line));
        }

        for (CustomSection& section : model.mSections)
        {
            std::stable_sort(section.mLines.begin(), section.mLines.end(),
                [](const CustomSectionLine& a, const CustomSectionLine& b) { return a.mOrder < b.mOrder; });
        }
        std::stable_sort(
            model.mSections.begin(), model.mSections.end(), [](const CustomSection& a, const CustomSection& b) {
                if (a.mPane != b.mPane)
                    return static_cast<int>(a.mPane) < static_cast<int>(b.mPane);
                if (a.mPlacement != b.mPlacement)
                    return static_cast<int>(a.mPlacement) < static_cast<int>(b.mPlacement);
                return a.mOrder < b.mOrder;
            });

        model.mUseStandaloneSkillSubsections
            = std::any_of(model.mStandaloneSkills.begin(), model.mStandaloneSkills.end(),
                [](const MWBase::LuaManager::CustomSkillForStatsWindow& s) { return !s.mSubsection.empty(); });
        return model;
    }

    void StatsWindow::setValue(ESM::RefId id, const MWMechanics::SkillValue& value)
    {
        mSkillValues[id] = value;
        std::pair<MyGUI::TextBox*, MyGUI::TextBox*> widgets = mSkillWidgetMap[id];
        MyGUI::TextBox* valueWidget = widgets.second;
        MyGUI::TextBox* nameWidget = widgets.first;
        if (valueWidget && nameWidget)
        {
            float modified = value.getModified(), base = value.getBase();
            std::string text = MyGUI::utility::toString(static_cast<int>(modified));
            std::string state = "normal";
            if (modified > base)
                state = "increased";
            else if (modified < base)
                state = "decreased";

            int widthBefore = valueWidget->getTextSize().width;

            valueWidget->setCaption(text);
            valueWidget->_setWidgetState(state);
            setControllerWidgetBaseState(valueWidget, state);

            int widthAfter = valueWidget->getTextSize().width;
            if (widthBefore != widthAfter)
            {
                valueWidget->setCoord(valueWidget->getLeft() - (widthAfter - widthBefore), valueWidget->getTop(),
                    valueWidget->getWidth() + (widthAfter - widthBefore), valueWidget->getHeight());
                nameWidget->setSize(nameWidget->getWidth() - (widthAfter - widthBefore), nameWidget->getHeight());
            }

            if (value.getBase() < 100)
            {
                nameWidget->setUserString("Visible_SkillMaxed", "false");
                nameWidget->setUserString("UserData^Hidden_SkillMaxed", "true");
                nameWidget->setUserString("Visible_SkillProgressVBox", "true");
                nameWidget->setUserString("UserData^Hidden_SkillProgressVBox", "false");

                valueWidget->setUserString("Visible_SkillMaxed", "false");
                valueWidget->setUserString("UserData^Hidden_SkillMaxed", "true");
                valueWidget->setUserString("Visible_SkillProgressVBox", "true");
                valueWidget->setUserString("UserData^Hidden_SkillProgressVBox", "false");

                setSkillProgress(nameWidget, value.getProgress(), id);
                setSkillProgress(valueWidget, value.getProgress(), id);
            }
            else
            {
                nameWidget->setUserString("Visible_SkillMaxed", "true");
                nameWidget->setUserString("UserData^Hidden_SkillMaxed", "false");
                nameWidget->setUserString("Visible_SkillProgressVBox", "false");
                nameWidget->setUserString("UserData^Hidden_SkillProgressVBox", "true");

                valueWidget->setUserString("Visible_SkillMaxed", "true");
                valueWidget->setUserString("UserData^Hidden_SkillMaxed", "false");
                valueWidget->setUserString("Visible_SkillProgressVBox", "false");
                valueWidget->setUserString("UserData^Hidden_SkillProgressVBox", "true");
            }

            const std::string label = nameWidget->isUserString("Caption_SkillName")
                ? std::string(nameWidget->getUserString("Caption_SkillName"))
                : nameWidget->getCaption().asUTF8();
            nameWidget->setUserString("CollapsedLabel", label);
            valueWidget->setUserString("CollapsedLabel", label);
            nameWidget->setUserString("CollapsedValue", text);
            valueWidget->setUserString("CollapsedValue", text);
        }
    }

    void StatsWindow::configureSkills(const std::vector<ESM::RefId>& major, const std::vector<ESM::RefId>& minor)
    {
        mMajorSkills = major;
        mMinorSkills = minor;

        // Update misc skills with the remaining skills not in major or minor
        std::set<ESM::RefId> skillSet;
        std::copy(major.begin(), major.end(), std::inserter(skillSet, skillSet.begin()));
        std::copy(minor.begin(), minor.end(), std::inserter(skillSet, skillSet.begin()));
        mMiscSkills.clear();
        const auto& store = MWBase::Environment::get().getWorld()->getStore().get<ESM::Skill>();
        for (const auto& skill : store)
        {
            if (!skillSet.contains(skill.mId))
                mMiscSkills.push_back(skill.mId);
        }

        updateSkillArea();
    }

    void StatsWindow::onFrame(float dt)
    {
        NoDrop::onFrame(dt);

        if (mPendingControllerFocusRefresh && mActiveControllerWindow && Settings::gui().mControllerMenus
            && !mControllerItems.empty())
        {
            mPendingControllerFocusRefresh = false;
            updateControllerFocus(mControllerItems.size(), mControllerFocus);
        }

        updateCustomSkillsFromLua();

        MWWorld::Ptr player = MWMechanics::getPlayer();
        const MWMechanics::NpcStats& playerStats = player.getClass().getNpcStats(player);
        const auto& store = MWBase::Environment::get().getESMStore();

        std::stringstream detail;
        bool first = true;
        for (const auto& attribute : store->get<ESM::Attribute>())
        {
            int mult = playerStats.getLevelupAttributeMultiplier(attribute.mId);
            mult = std::min(mult, static_cast<int>(100 - playerStats.getAttribute(attribute.mId).getBase()));
            if (mult > 1)
            {
                if (!first)
                    detail << '\n';
                detail << attribute.mName << " x" << MyGUI::utility::toString(mult);
                first = false;
            }
        }
        std::string detailText = detail.str();
        const std::string levelProgressLabel = MyGUI::LanguageManager::getInstance().replaceTags("#{sLevelProgress}");
        const auto levelOverrideIt = mTranslatedVanillaLineOverrides.find("level");
        const VanillaLineOverride* levelOverride
            = levelOverrideIt != mTranslatedVanillaLineOverrides.end() ? &levelOverrideIt->second : nullptr;

        // level progress
        MyGUI::Widget* levelWidget;
        for (int i = 0; i < 2; ++i)
        {
            int max = store->get<ESM::GameSetting>().find("iLevelUpTotal")->mValue.getInteger();
            int pos = playerStats.getLevelProgress();
            std::string progressText = MyGUI::utility::toString(pos) + "/" + MyGUI::utility::toString(max);
            std::string effectiveDetailText = detailText;
            std::vector<VanillaLineOverride::TooltipProgressBar> structuredBars;

            if (levelOverride)
            {
                effectiveDetailText = levelOverride->mDescription;
                if (!levelOverride->mTooltipProgressBars.empty())
                {
                    const auto& bar = levelOverride->mTooltipProgressBars.front();
                    max = std::max(1, static_cast<int>(std::lround(bar.mMaxValue)));
                    pos = std::clamp(static_cast<int>(std::lround(bar.mValue)), 0, max);
                    progressText = MyGUI::utility::toString(pos) + "/" + MyGUI::utility::toString(max);
                    structuredBars = levelOverride->mTooltipProgressBars;
                }
            }
            if (structuredBars.empty())
            {
                VanillaLineOverride::TooltipProgressBar bar;
                bar.mLabel = levelProgressLabel;
                bar.mValue = static_cast<float>(pos);
                bar.mMaxValue = static_cast<float>(max);
                structuredBars.push_back(std::move(bar));
            }

            getWidget(levelWidget, i == 0 ? "Level_str" : "LevelText");

            levelWidget->setUserString("RangePosition_LevelProgress", MyGUI::utility::toString(pos));
            levelWidget->setUserString("Range_LevelProgress", MyGUI::utility::toString(max));
            levelWidget->setUserString("Caption_LevelProgressText", progressText);
            levelWidget->setUserString("Caption_LevelDetailText", effectiveDetailText);
            configureStructuredStatsTooltip(levelWidget, "LevelToolTip", levelProgressLabel, {}, effectiveDetailText);
            setStructuredStatsTooltipProgressBars(levelWidget, structuredBars);
        }

        setFactions(playerStats.getFactionRanks());
        setExpelled(playerStats.getExpelled());

        const auto& signId = MWBase::Environment::get().getWorld()->getPlayer().getBirthSign();

        setBirthSign(signId);
        setReputation(playerStats.getReputation());
        setBounty(playerStats.getBounty());

        if (mChanged)
            updateSkillArea();
    }

    void StatsWindow::updateCustomSkillsFromLua(bool force)
    {
        MWBase::LuaManager* luaManager = MWBase::Environment::get().getLuaManager();
        if (!luaManager)
            return;

        const std::uint64_t revision = luaManager->getCustomSkillsForStatsWindowRevision();
        if (!force && mHasSeenCustomSkillsRevision && revision == mLastCustomSkillsRevision)
            return;

        mHasSeenCustomSkillsRevision = true;
        mLastCustomSkillsRevision = revision;

        std::vector<MWBase::LuaManager::CustomSkillForStatsWindow> skills = luaManager->getCustomSkillsForStatsWindow();
        skills.erase(std::remove_if(skills.begin(), skills.end(),
                         [](const MWBase::LuaManager::CustomSkillForStatsWindow& s) {
                             return !s.mVisible || s.mId.empty() || s.mName.empty();
                         }),
            skills.end());

        std::vector<MWBase::LuaManager::CustomSkillForStatsWindow> translatedRows;
        translatedRows.reserve(skills.size());
        for (const MWBase::LuaManager::CustomSkillForStatsWindow& skill : skills)
        {
            if (!skill.mSectionId.empty() || isLikelyLegacyTranslatedRow(skill))
                translatedRows.push_back(skill);
        }

        const std::string translatedSignature = buildTranslatedRowsSignature(std::move(translatedRows));
        if (translatedSignature != mTranslatedCustomRowsSignature)
        {
            mTranslatedCustomRowsSignature = translatedSignature;
            mChanged = true;
        }

        skills.erase(std::remove_if(skills.begin(), skills.end(),
                         [](const MWBase::LuaManager::CustomSkillForStatsWindow& s) {
                             return !s.mSectionId.empty() || isLikelyLegacyTranslatedRow(s);
                         }),
            skills.end());

        if (skills.empty())
        {
            if (!mCustomSkillWidgetMap.empty())
                mChanged = true;
            mCustomSkillsUseSubsections = false;
            return;
        }

        const bool useSubsections = std::any_of(skills.begin(), skills.end(),
            [](const MWBase::LuaManager::CustomSkillForStatsWindow& s) { return !s.mSubsection.empty(); });
        if (useSubsections != mCustomSkillsUseSubsections)
        {
            mChanged = true;
            return;
        }

        if (skills.size() != mCustomSkillWidgetMap.size())
        {
            mChanged = true;
            return;
        }

        for (const MWBase::LuaManager::CustomSkillForStatsWindow& skill : skills)
        {
            if (mCustomSkillWidgetMap.find(skill.mId) == mCustomSkillWidgetMap.end())
            {
                mChanged = true;
                return;
            }
        }

        for (const MWBase::LuaManager::CustomSkillForStatsWindow& skill : skills)
        {
            const auto it = mCustomSkillWidgetMap.find(skill.mId);
            if (it == mCustomSkillWidgetMap.end())
                continue;

            MyGUI::TextBox* nameWidget = it->second.first;
            MyGUI::TextBox* valueWidget = it->second.second;
            if (!nameWidget || !valueWidget)
                continue;

            nameWidget->setCaptionWithReplacing(formatLabelWithColor(skill.mName, skill.mLabelColor));

            const std::string defaultSubsection = "Misc";
            const std::string& subsection = skill.mSubsection.empty() ? defaultSubsection : skill.mSubsection;
            configureCustomSkillTooltipWidget(nameWidget, skill);
            configureCustomSkillTooltipWidget(valueWidget, skill);

            if (nameWidget->isUserString("UserData^CustomSkillSubsection")
                && nameWidget->getUserString("UserData^CustomSkillSubsection") != subsection)
            {
                mChanged = true;
                return;
            }
            nameWidget->setUserString("UserData^CustomSkillSubsection", subsection);
            valueWidget->setUserString("UserData^CustomSkillSubsection", subsection);

            const int modified = skill.mModified;
            const int base = skill.mBase;
            const bool hasDisplayValue = !skill.mDisplayValue.empty();
            std::string text = hasDisplayValue ? skill.mDisplayValue : MyGUI::utility::toString(modified);
            std::string state = "normal";
            if (!hasDisplayValue)
            {
                if (modified > base)
                    state = "increased";
                else if (modified < base)
                    state = "decreased";
            }

            const int widthBefore = valueWidget->getTextSize().width;

            valueWidget->setCaption(text);
            valueWidget->_setWidgetState(state);
            setControllerWidgetBaseState(valueWidget, state);

            const int widthAfter = valueWidget->getTextSize().width;
            if (widthBefore != widthAfter)
            {
                valueWidget->setCoord(valueWidget->getLeft() - (widthAfter - widthBefore), valueWidget->getTop(),
                    valueWidget->getWidth() + (widthAfter - widthBefore), valueWidget->getHeight());
                nameWidget->setSize(nameWidget->getWidth() - (widthAfter - widthBefore), nameWidget->getHeight());
            }

            if (!skill.mShowProgress)
            {
                nameWidget->setUserString("Visible_SkillMaxed", "false");
                nameWidget->setUserString("UserData^Hidden_SkillMaxed", "true");
                nameWidget->setUserString("Visible_SkillProgressVBox", "false");
                nameWidget->setUserString("UserData^Hidden_SkillProgressVBox", "true");

                valueWidget->setUserString("Visible_SkillMaxed", "false");
                valueWidget->setUserString("UserData^Hidden_SkillMaxed", "true");
                valueWidget->setUserString("Visible_SkillProgressVBox", "false");
                valueWidget->setUserString("UserData^Hidden_SkillProgressVBox", "true");
            }
            else
            {
                const bool hasMax = skill.mMaxLevel > 0;
                const bool isMaxed = hasMax && base >= skill.mMaxLevel;
                if (!isMaxed)
                {
                    nameWidget->setUserString("Visible_SkillMaxed", "false");
                    nameWidget->setUserString("UserData^Hidden_SkillMaxed", "true");
                    nameWidget->setUserString("Visible_SkillProgressVBox", "true");
                    nameWidget->setUserString("UserData^Hidden_SkillProgressVBox", "false");

                    valueWidget->setUserString("Visible_SkillMaxed", "false");
                    valueWidget->setUserString("UserData^Hidden_SkillMaxed", "true");
                    valueWidget->setUserString("Visible_SkillProgressVBox", "true");
                    valueWidget->setUserString("UserData^Hidden_SkillProgressVBox", "false");

                    setCustomSkillProgress(nameWidget, std::clamp(skill.mProgress, 0.f, 1.f));
                    setCustomSkillProgress(valueWidget, std::clamp(skill.mProgress, 0.f, 1.f));
                }
                else
                {
                    nameWidget->setUserString("Visible_SkillMaxed", "true");
                    nameWidget->setUserString("UserData^Hidden_SkillMaxed", "false");
                    nameWidget->setUserString("Visible_SkillProgressVBox", "false");
                    nameWidget->setUserString("UserData^Hidden_SkillProgressVBox", "true");

                    valueWidget->setUserString("Visible_SkillMaxed", "true");
                    valueWidget->setUserString("UserData^Hidden_SkillMaxed", "false");
                    valueWidget->setUserString("Visible_SkillProgressVBox", "false");
                    valueWidget->setUserString("UserData^Hidden_SkillProgressVBox", "true");
                }
            }

            const std::string label = nameWidget->isUserString("Caption_SkillName")
                ? std::string(nameWidget->getUserString("Caption_SkillName"))
                : nameWidget->getCaption().asUTF8();
            nameWidget->setUserString("CollapsedLabel", label);
            valueWidget->setUserString("CollapsedLabel", label);
            nameWidget->setUserString("CollapsedValue", text);
            valueWidget->setUserString("CollapsedValue", text);
        }
    }

    void StatsWindow::setFactions(const FactionList& factions)
    {
        if (mFactions != factions)
        {
            mFactions = factions;
            mChanged = true;
        }
    }

    void StatsWindow::setExpelled(const std::set<ESM::RefId>& expelled)
    {
        if (mExpelled != expelled)
        {
            mExpelled = expelled;
            mChanged = true;
        }
    }

    void StatsWindow::setBirthSign(const ESM::RefId& signId)
    {
        if (signId != mBirthSignId)
        {
            mBirthSignId = signId;
            mChanged = true;
        }
    }

    void StatsWindow::attachTranslatedSectionMouseWheel(MyGUI::Widget* widget, bool rightPane)
    {
        if (!widget)
            return;
        if (rightPane)
            widget->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onMouseWheel);
        else
            widget->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
    }

    MyGUI::TextBox* StatsWindow::renderTranslatedSectionHeader(
        std::string_view label, const TranslatedSectionHost& host, int& top)
    {
        if (!host.mParent || !host.mWidgetStore || label.empty())
            return nullptr;

        const int headerLeft = host.mRightPane ? 0 : host.mRowLeft;
        const int headerWidth = host.mRightPane ? std::max(0, host.mRowWidth) : std::max(0, host.mRowWidth);
        MyGUI::TextBox* header = host.mParent->createWidget<MyGUI::TextBox>("SandBrightText",
            MyGUI::IntCoord(headerLeft, top, headerWidth, getStatsLineHeight()),
            MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
        header->setCaption(MyGUI::UString(label));
        attachTranslatedSectionMouseWheel(header, host.mRightPane);
        host.mWidgetStore->push_back(header);
        top += getStatsLineHeight();
        return header;
    }

    void StatsWindow::renderTranslatedSectionLine(
        const CustomSectionLine& line, const TranslatedSectionHost& host, int& top, MyGUI::Widget* groupHeader)
    {
        if (!host.mParent || !host.mWidgetStore)
            return;

        const int lineHeight = getStatsLineHeight();
        const bool isFactionRegionHeader = isFactionRegionHeaderSourceId(line.mSourceId);
        const bool isRightPaneHeaderlessBounty
            = host.mRightPane && groupHeader == nullptr && sourceIdEndsWith(line.mSourceId, "bounty");
        const int rowLeft = isRightPaneHeaderlessBounty ? 0 : host.mRowLeft;
        const int rowWidth
            = isRightPaneHeaderlessBounty ? std::max(0, host.mRowLeft + host.mRowWidth) : std::max(0, host.mRowWidth);
        const int minLabelWidth = 20;
        const int clampedIndent = std::min(std::max(0, line.mIndent), std::max(0, rowWidth - minLabelWidth));
        const char* labelSkin = isFactionRegionHeader ? "SandBrightText" : "SandTextController";

        MyGUI::TextBox* label = host.mParent->createWidget<MyGUI::TextBox>(labelSkin,
            MyGUI::IntCoord(rowLeft + clampedIndent, top, std::max(0, rowWidth - clampedIndent), lineHeight),
            MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
        label->setCaptionWithReplacing(formatLabelWithColor(line.mName, line.mLabelColor));
        attachTranslatedSectionMouseWheel(label, host.mRightPane);
        host.mWidgetStore->push_back(label);

        const bool isBirthSignLine = line.mIsBirthSign && !mBirthSignId.empty();
        const ESM::RefId nativeFactionId = factionIdFromCustomStatsSourceId(line.mSourceId);
        const auto configureTooltip = [this, &line, isBirthSignLine, &nativeFactionId](MyGUI::TextBox* widget) {
            if (!widget)
                return;
            if (isBirthSignLine)
            {
                ToolTips::createBirthsignToolTip(widget, mBirthSignId);
                widget->setUserString("ToolTipDynamic", "Stats");
            }
            else if (!applyNativeFactionTooltip(widget, nativeFactionId, mShowFactionRepInTooltip))
            {
                applyCustomSectionTooltip(widget, line.mName, line.mDescription, line.mIconPath,
                    line.mIconBackgroundPath, line.mIconColor, line.mIconBackgroundColor, line.mTooltipTitle,
                    line.mTooltipSubtitle, line.mTooltipProgressBars);
            }
            widget->setUserString("CollapsedLabel", line.mName);
            widget->setUserString("CollapsedValue", line.mValue);
        };

        if (!isFactionRegionHeader)
            configureTooltip(label);

        MyGUI::TextBox* value = nullptr;
        MyGUI::Widget* highlight = nullptr;
        if (!isFactionRegionHeader)
        {
            value = host.mParent->createWidget<MyGUI::TextBox>("SandTextRightController",
                MyGUI::IntCoord(rowLeft, top, rowWidth, lineHeight), MyGUI::Align::Right | MyGUI::Align::Top);
            value->setCaption(line.mValue);
            const int valueTextWidth = value->getTextSize().width + 12;
            const int maxValueWidth = std::max(0, rowWidth - clampedIndent - minLabelWidth);
            const int valueWidth = std::clamp(valueTextWidth, 0, maxValueWidth);
            const int valueX = std::max(0, rowWidth - valueWidth);
            value->setCoord(rowLeft + valueX, top, valueWidth, lineHeight);
            attachTranslatedSectionMouseWheel(value, host.mRightPane);
            host.mWidgetStore->push_back(value);
            configureTooltip(value);

            if (useControllerSelectionHighlight())
            {
                highlight = host.mParent->createWidget<MyGUI::Widget>("ControllerHighlight",
                    MyGUI::IntCoord(rowLeft, top, rowWidth, lineHeight),
                    MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
                highlight->setNeedMouseFocus(false);
                highlight->setDepth(1);
                highlight->setVisible(false);
                host.mWidgetStore->push_back(highlight);
            }

            addControllerItem(host.mRightPane, label, { label, value }, highlight, false, groupHeader);
        }

        top += lineHeight;
    }

    void StatsWindow::addSeparator(MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2)
    {
        MyGUI::ImageBox* separator = mSkillView->createWidget<MyGUI::ImageBox>("MW_HLine",
            MyGUI::IntCoord(10, coord1.top, coord1.width + coord2.width - 4, 18),
            MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
        separator->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onMouseWheel);
        mSkillWidgets.push_back(separator);

        coord1.top += separator->getHeight();
        coord2.top += separator->getHeight();
    }

    MyGUI::Widget* StatsWindow::addGroup(std::string_view label, MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2)
    {
        MyGUI::TextBox* groupWidget = mSkillView->createWidget<MyGUI::TextBox>("SandBrightText",
            MyGUI::IntCoord(0, coord1.top, coord1.width + coord2.width, coord1.height),
            MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
        groupWidget->setCaption(MyGUI::UString(label));
        groupWidget->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onMouseWheel);
        mSkillWidgets.push_back(groupWidget);

        const int lineHeight = Settings::gui().mFontSize + 2;
        coord1.top += lineHeight;
        coord2.top += lineHeight;
        return groupWidget;
    }

    std::pair<MyGUI::TextBox*, MyGUI::TextBox*> StatsWindow::addValueItem(std::string_view text,
        const std::string& value, const std::string& state, MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2,
        MyGUI::Widget* groupHeader)
    {
        MyGUI::TextBox *skillNameWidget, *skillValueWidget;

        skillNameWidget = mSkillView->createWidget<MyGUI::TextBox>(
            "SandTextController", coord1, MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
        skillNameWidget->setCaption(MyGUI::UString(text));
        skillNameWidget->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onMouseWheel);

        skillValueWidget = mSkillView->createWidget<MyGUI::TextBox>(
            "SandTextRightController", coord2, MyGUI::Align::Right | MyGUI::Align::Top);
        skillValueWidget->setCaption(value);
        skillValueWidget->_setWidgetState(state);
        skillValueWidget->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onMouseWheel);

        MyGUI::Widget* highlight = nullptr;
        if (useControllerSelectionHighlight())
        {
            highlight = mSkillView->createWidget<MyGUI::Widget>(getControllerHighlightSkin(),
                MyGUI::IntCoord(coord1.left, coord1.top, coord1.width + coord2.width, coord1.height),
                MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
            highlight->setNeedMouseFocus(false);
            highlight->setDepth(1);
            highlight->setVisible(false);
        }

        // resize dynamically according to text size
        int textWidthPlusMargin = skillValueWidget->getTextSize().width + 12;
        skillValueWidget->setCoord(
            coord2.left + coord2.width - textWidthPlusMargin, coord2.top, textWidthPlusMargin, coord2.height);
        skillNameWidget->setSize(skillNameWidget->getSize() + MyGUI::IntSize(coord2.width - textWidthPlusMargin, 0));

        if (highlight)
            mSkillWidgets.push_back(highlight);
        mSkillWidgets.push_back(skillNameWidget);
        mSkillWidgets.push_back(skillValueWidget);
        addControllerItem(true, skillNameWidget, { skillNameWidget, skillValueWidget }, highlight, false, groupHeader);

        const int lineHeight = Settings::gui().mFontSize + 2;
        coord1.top += lineHeight;
        coord2.top += lineHeight;

        return std::make_pair(skillNameWidget, skillValueWidget);
    }

    MyGUI::Widget* StatsWindow::addItem(
        const std::string& text, MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2, MyGUI::Widget* groupHeader)
    {
        MyGUI::TextBox* skillNameWidget;

        skillNameWidget = mSkillView->createWidget<MyGUI::TextBox>("SandTextController", coord1, MyGUI::Align::Default);

        skillNameWidget->setCaption(text);
        skillNameWidget->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onMouseWheel);

        int textWidth = skillNameWidget->getTextSize().width;
        skillNameWidget->setSize(textWidth, skillNameWidget->getHeight());

        mSkillWidgets.push_back(skillNameWidget);
        MyGUI::Widget* highlight = nullptr;
        if (useControllerSelectionHighlight())
        {
            highlight = mSkillView->createWidget<MyGUI::Widget>(getControllerHighlightSkin(),
                MyGUI::IntCoord(coord1.left, coord1.top, coord1.width + coord2.width, coord1.height),
                MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
            highlight->setNeedMouseFocus(false);
            highlight->setDepth(1);
            highlight->setVisible(false);
        }

        if (highlight)
            mSkillWidgets.push_back(highlight);
        addControllerItem(true, skillNameWidget, { skillNameWidget }, highlight, false, groupHeader);

        const int lineHeight = Settings::gui().mFontSize + 2;
        coord1.top += lineHeight;
        coord2.top += lineHeight;

        return skillNameWidget;
    }

    void StatsWindow::addSkills(const std::vector<ESM::RefId>& skills, const std::string& titleId,
        const std::string& titleDefault, MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2)
    {
        // Add a line separator if there are items above
        if (!mSkillWidgets.empty())
        {
            addSeparator(coord1, coord2);
        }

        MyGUI::Widget* groupWidget = addGroup(
            MWBase::Environment::get().getWindowManager()->getGameSettingString(titleId, titleDefault), coord1, coord2);

        const MWWorld::ESMStore& esmStore = *MWBase::Environment::get().getESMStore();
        for (const ESM::RefId& skillId : skills)
        {
            const ESM::Skill* skill = esmStore.get<ESM::Skill>().search(skillId);
            if (!skill) // Skip unknown skills
                continue;

            auto skillValue = mSkillValues.find(skill->mId);
            if (skillValue == mSkillValues.end())
            {
                Log(Debug::Error) << "Failed to update stats window: can not find value for skill " << skill->mId;
                continue;
            }

            const ESM::Attribute* attr = esmStore.get<ESM::Attribute>().find(skill->mData.mAttribute);

            std::pair<MyGUI::TextBox*, MyGUI::TextBox*> widgets
                = addValueItem(skill->mName, {}, "normal", coord1, coord2, groupWidget);
            mSkillWidgetMap[skill->mId] = std::move(widgets);

            for (int i = 0; i < 2; ++i)
            {
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("ToolTipDynamic", "Stats");
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("ToolTipType", "Layout");
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("ToolTipLayout", "SkillToolTip");
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString(
                    "Caption_SkillName", MyGUI::TextIterator::toTagsString(skill->mName));
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString(
                    "Caption_SkillDescription", skill->mDescription);
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("Caption_SkillAttribute",
                    "#{sGoverningAttribute}: " + MyGUI::TextIterator::toTagsString(attr->mName));
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("ImageTexture_SkillImage", skill->mIcon);
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("Range_SkillProgress", "100");
            }

            setValue(skill->mId, skillValue->second);
        }
    }

    void StatsWindow::addCustomSkills(MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2)
    {
        mCustomSkillsUseSubsections = false;
        mUseExtendedAttributesContainer = false;
        mMoveFactionsAndReputationLeft = false;
        mSuppressNativeBounty = false;
        mShowFactionRepInTooltip = false;
        mCustomSections.clear();
        mTranslatedVanillaLineOverrides.clear();

        MWBase::LuaManager* luaManager = MWBase::Environment::get().getLuaManager();
        if (!luaManager)
            return;

        BridgeStatsModel model = buildBridgeStatsModel(luaManager->getCustomSkillsForStatsWindow());
        mCustomSections = std::move(model.mSections);
        mTranslatedVanillaLineOverrides = std::move(model.mVanillaOverrides);
        mUseExtendedAttributesContainer = model.mUseExtendedAttributesContainer;
        mMoveFactionsAndReputationLeft = model.mMoveFactionsAndReputationLeft;
        mSuppressNativeBounty = model.mSuppressNativeBounty;
        mShowFactionRepInTooltip = model.mShowFactionRepInTooltip;
        std::vector<MWBase::LuaManager::CustomSkillForStatsWindow> skills = std::move(model.mStandaloneSkills);

        if (skills.empty())
            return;

        mCustomSkillsUseSubsections = model.mUseStandaloneSkillSubsections;

        if (!mSkillWidgets.empty())
            addSeparator(coord1, coord2);

        MyGUI::Widget* groupWidget = addGroup(
            MWBase::Environment::get().getWindowManager()->getGameSettingString("sCustomSkills", "Other Skills"),
            coord1, coord2);

        constexpr int subsectionHeaderIndent = 10;
        constexpr int subsectionItemExtraIndent = 10;
        const std::string defaultSubsection = "Misc";

        const auto addIndentedGroup = [&](std::string_view label, int indent) -> MyGUI::Widget* {
            MyGUI::TextBox* groupHeader = mSkillView->createWidget<MyGUI::TextBox>("SandBrightText",
                MyGUI::IntCoord(indent, coord1.top, coord1.width + coord2.width - indent, coord1.height),
                MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
            groupHeader->setCaption(MyGUI::UString(label));
            groupHeader->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onMouseWheel);
            mSkillWidgets.push_back(groupHeader);

            const int lineHeight = Settings::gui().mFontSize + 2;
            coord1.top += lineHeight;
            coord2.top += lineHeight;
            return groupHeader;
        };

        std::sort(skills.begin(), skills.end(),
            [useSubsections = mCustomSkillsUseSubsections](const MWBase::LuaManager::CustomSkillForStatsWindow& a,
                const MWBase::LuaManager::CustomSkillForStatsWindow& b) {
                if (useSubsections)
                {
                    if (a.mSubsection != b.mSubsection)
                        return a.mSubsection < b.mSubsection;
                }
                if (a.mName != b.mName)
                    return a.mName < b.mName;
                return a.mId < b.mId;
            });

        MyGUI::Widget* currentGroupHeader = groupWidget;
        std::string currentSubsection;

        for (const MWBase::LuaManager::CustomSkillForStatsWindow& skill : skills)
        {
            const std::string& subsection = skill.mSubsection.empty() ? defaultSubsection : skill.mSubsection;
            if (mCustomSkillsUseSubsections && subsection != currentSubsection)
            {
                currentSubsection = subsection;
                currentGroupHeader = addIndentedGroup(currentSubsection, subsectionHeaderIndent);
            }

            const int originalLeft = coord1.left;
            const int originalWidth = coord1.width;
            if (mCustomSkillsUseSubsections)
            {
                coord1.left += subsectionItemExtraIndent;
                coord1.width -= subsectionItemExtraIndent;
            }

            const bool hasDisplayValue = !skill.mDisplayValue.empty();
            const std::string valueText
                = hasDisplayValue ? skill.mDisplayValue : MyGUI::utility::toString(skill.mModified);
            std::string valueState = "normal";
            if (!hasDisplayValue)
            {
                if (skill.mModified > skill.mBase)
                    valueState = "increased";
                else if (skill.mModified < skill.mBase)
                    valueState = "decreased";
            }
            std::pair<MyGUI::TextBox*, MyGUI::TextBox*> widgets
                = addValueItem(skill.mName, valueText, valueState, coord1, coord2, currentGroupHeader);
            mCustomSkillWidgetMap[skill.mId] = widgets;
            widgets.first->setCaptionWithReplacing(formatLabelWithColor(skill.mName, skill.mLabelColor));

            coord1.left = originalLeft;
            coord1.width = originalWidth;

            configureCustomSkillTooltipWidget(widgets.first, skill);
            configureCustomSkillTooltipWidget(widgets.second, skill);

            const std::string collapsedLabel = skill.mTooltipTitle.empty() ? skill.mName : skill.mTooltipTitle;
            widgets.first->setUserString("CollapsedLabel", collapsedLabel);
            widgets.second->setUserString("CollapsedLabel", collapsedLabel);
            widgets.first->setUserString("CollapsedValue", valueText);
            widgets.second->setUserString("CollapsedValue", valueText);

            widgets.first->setUserString("UserData^CustomSkillSubsection", subsection);
            widgets.second->setUserString("UserData^CustomSkillSubsection", subsection);
        }

        // The widgets were just replaced. Populate them directly even when this
        // revision was already consumed earlier in the frame.
        updateCustomSkillsFromLua(true);
    }

    void StatsWindow::addTranslatedCustomSections(MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2, bool top)
    {
        for (const CustomSection& section : mCustomSections)
        {
            if (section.mPane != CustomSectionPane::Right)
                continue;
            const bool sectionTop = section.mPlacement == CustomSectionPlacement::Top;
            if (sectionTop != top)
                continue;
            if (section.mLines.empty())
                continue;

            if (!mSkillWidgets.empty())
                addSeparator(coord1, coord2);

            int sectionRowTop = coord1.top;
            const TranslatedSectionHost host{ mSkillView, &mSkillWidgets, true, 0,
                coord1.left + coord1.width + coord2.width };
            MyGUI::Widget* groupWidget = renderTranslatedSectionHeader(section.mHeader, host, sectionRowTop);
            for (const CustomSectionLine& line : section.mLines)
                renderTranslatedSectionLine(line, host, sectionRowTop, groupWidget);
            coord1.top = sectionRowTop;
            coord2.top = sectionRowTop;
        }
    }

    void StatsWindow::resetLeftPaneLayout()
    {
        if (mLeftHealthBox)
            mLeftHealthBox->setCoord(mLeftHealthDefaultCoord);
        if (mLeftLevelBox)
            mLeftLevelBox->setCoord(mLeftLevelDefaultCoord);
        if (mLeftAttributesBox)
            mLeftAttributesBox->setCoord(mLeftAttributesDefaultCoord);
        if (mAttributeView)
        {
            if (mLeftAttributesBox && mAttributeView->getParent() != mLeftAttributesBox)
            {
                mAttributeView->detachFromWidget();
                mAttributeView->attachToWidget(mLeftAttributesBox);
            }
            mAttributeView->setCoord(mAttributeViewDefaultCoord);
        }
        if (mAttributesHeader)
            mAttributesHeader->setVisible(false);
        if (mLeftProgressBox)
            mLeftProgressBox->setVisible(false);
        if (mLeftCustomScroll)
            mLeftCustomScroll->setViewOffset(MyGUI::IntPoint(0, 0));
        mLeftCustomHasMeaningfulOverflow = false;
        if (mLeftCustomBox)
            mLeftCustomBox->setVisible(false);
    }

    void StatsWindow::clearTranslatedVanillaLeftSectionWidgets()
    {
        for (MyGUI::Widget* widget : mLeftVanillaSectionWidgets)
            MyGUI::Gui::getInstance().destroyWidget(widget);
        mLeftVanillaSectionWidgets.clear();
        mInjectedAttributeRows.clear();

        if (mAttributeView && mLeftAttributesBox && mAttributeView->getParent() != mLeftAttributesBox)
        {
            mAttributeView->detachFromWidget();
            mAttributeView->attachToWidget(mLeftAttributesBox);
            mAttributeView->setCoord(mAttributeViewDefaultCoord);
        }

        if (!mHasLeftVanillaBaseCoords)
            return;

        if (mLeftHealthBox)
            mLeftHealthBox->setCoord(mLeftVanillaBaseHealthCoord);
        if (mLeftLevelBox)
            mLeftLevelBox->setCoord(mLeftVanillaBaseLevelCoord);
        if (mLeftAttributesBox)
            mLeftAttributesBox->setCoord(mLeftVanillaBaseAttributesCoord);
        if (mAttributeView && mAttributeView->getParent() == mLeftAttributesBox)
            mAttributeView->setCoord(mLeftVanillaBaseAttributeViewCoord);

        const auto setWidgetTop = [](MyGUI::Widget* widget, int top) {
            if (!widget)
                return;
            MyGUI::IntCoord coord = widget->getCoord();
            coord.top = top;
            widget->setCoord(coord);
        };
        setWidgetTop(mLevelRow, mLevelRowDefaultTop);
        setWidgetTop(mLevelHighlight, mLevelRowDefaultTop);
        setWidgetTop(mRaceRow, mRaceRowDefaultTop);
        setWidgetTop(mRaceHighlight, mRaceRowDefaultTop);
        setWidgetTop(mClassRow, mClassRowDefaultTop);
        setWidgetTop(mClassHighlight, mClassRowDefaultTop);

        mHasLeftVanillaBaseCoords = false;
    }

    void StatsWindow::injectTranslatedVanillaSectionsInLeftPane()
    {
        if (!mLeftHealthBox || !mLeftLevelBox || !mLeftAttributesBox)
            return;

        const CustomSection* healthSection = nullptr;
        const CustomSection* levelSection = nullptr;
        const CustomSection* attributesSection = nullptr;
        for (const CustomSection& section : mCustomSections)
        {
            if (section.mPane != CustomSectionPane::Left || section.mLines.empty())
                continue;
            if (section.mId == "healthStats")
                healthSection = &section;
            else if (section.mId == "levelStats")
                levelSection = &section;
            else if (section.mId == "attributes")
                attributesSection = &section;
        }

        if (!healthSection && !levelSection && !attributesSection)
            return;

        if (attributesSection && (!mAttributeView || mAttributeView->getParent() != mLeftAttributesBox))
            attributesSection = nullptr;

        if (!healthSection && !levelSection && !attributesSection)
            return;

        const int lineHeight = getStatsLineHeight();

        const int addedHealth = (healthSection ? static_cast<int>(healthSection->mLines.size()) : 0) * lineHeight;
        const int addedLevel = levelSection ? static_cast<int>(levelSection->mLines.size()) * lineHeight : 0;
        const int addedAttributes
            = attributesSection ? static_cast<int>(attributesSection->mLines.size()) * lineHeight : 0;
        const int topShift = addedHealth + addedLevel;

        mLeftVanillaBaseHealthCoord = mLeftHealthBox->getCoord();
        mLeftVanillaBaseLevelCoord = mLeftLevelBox->getCoord();
        mLeftVanillaBaseAttributesCoord = mLeftAttributesBox->getCoord();
        if (mAttributeView && mAttributeView->getParent() == mLeftAttributesBox)
            mLeftVanillaBaseAttributeViewCoord = mAttributeView->getCoord();
        mHasLeftVanillaBaseCoords = true;

        MyGUI::IntCoord healthCoord = mLeftVanillaBaseHealthCoord;
        healthCoord.height += addedHealth;
        mLeftHealthBox->setCoord(healthCoord);

        MyGUI::IntCoord levelCoord = mLeftVanillaBaseLevelCoord;
        levelCoord.top += addedHealth;
        levelCoord.height += addedLevel;
        mLeftLevelBox->setCoord(levelCoord);

        MyGUI::IntCoord attributesCoord = mLeftVanillaBaseAttributesCoord;
        attributesCoord.top += topShift;
        attributesCoord.height = std::max(40, attributesCoord.height - topShift + addedAttributes);
        mLeftAttributesBox->setCoord(attributesCoord);

        if (mAttributeView && mAttributeView->getParent() == mLeftAttributesBox)
        {
            MyGUI::IntCoord viewCoord = mLeftVanillaBaseAttributeViewCoord;
            viewCoord.height = std::max(0, attributesCoord.height - viewCoord.top - 4);
            mAttributeView->setCoord(viewCoord);
        }

        const auto setWidgetTop = [](MyGUI::Widget* widget, int top) {
            if (!widget)
                return;
            MyGUI::IntCoord coord = widget->getCoord();
            coord.top = top;
            widget->setCoord(coord);
        };

        const auto sectionLineOrder = [](int order) {
            const int localOrder = order % 1000;
            return localOrder > 0 ? localOrder : std::numeric_limits<int>::max();
        };

        auto addSectionLines = [this, lineHeight, &sectionLineOrder](
                                   MyGUI::Widget* parent, const CustomSection* section, int appendTop) -> int {
            if (!parent || !section)
                return appendTop;

            std::vector<const CustomSectionLine*> renderedLines;
            renderedLines.reserve(section->mLines.size());
            for (const CustomSectionLine& line : section->mLines)
            {
                if (parent != mLeftHealthBox && line.mShowProgress)
                    continue;
                renderedLines.push_back(&line);
            }
            if (renderedLines.empty())
                return appendTop;
            if (parent == mLeftLevelBox)
                std::stable_sort(renderedLines.begin(), renderedLines.end(),
                    [&sectionLineOrder](const CustomSectionLine* a, const CustomSectionLine* b) {
                        if (sectionLineOrder(a->mOrder) != sectionLineOrder(b->mOrder))
                            return sectionLineOrder(a->mOrder) < sectionLineOrder(b->mOrder);
                        return a->mOrder < b->mOrder;
                    });

            int leftPad = 4;
            int rightPad = 4;
            int rowWidth = std::max(0, parent->getWidth() - leftPad - rightPad);
            int valueColumnWidth = 200;
            int valueX = std::max(leftPad, parent->getWidth() - rightPad - valueColumnWidth);

            // Keep custom rows injected into the attributes list aligned exactly
            // with the native attribute name/value columns.
            if (parent == mAttributeView)
            {
                valueColumnWidth = getPreferredAttributeValueColumnWidth();
                valueX = std::max(0, parent->getWidth() - valueColumnWidth);
                leftPad = 0;
                rightPad = 0;
                rowWidth = std::max(0, parent->getWidth());
            }
            else if (parent == mLeftLevelBox)
            {
                // Level-container rows intentionally let the label and value occupy
                // the same padded row space, so they may collide rather than forcing
                // either column to become narrower.
                valueColumnWidth = rowWidth;
                valueX = leftPad;
            }

            int renderedBefore = 0;
            for (const CustomSectionLine* linePtr : renderedLines)
            {
                const CustomSectionLine& line = *linePtr;
                int top = appendTop + renderedBefore * lineHeight;
                if (parent == mLeftLevelBox)
                {
                    const int order = sectionLineOrder(line.mOrder);
                    if (order <= 3)
                    {
                        const int baseTops[] = {
                            mLevelRowDefaultTop,
                            mRaceRowDefaultTop,
                            mClassRowDefaultTop,
                        };
                        top = baseTops[order - 1] + renderedBefore * lineHeight;
                    }
                }

                const int minLabelWidth = 20;
                const bool fixedValueColumn = parent == mAttributeView || parent == mLeftLevelBox;
                const bool constrainLabelToValue = parent == mAttributeView;
                const int maxIndent = constrainLabelToValue ? std::max(0, rowWidth - valueColumnWidth - minLabelWidth)
                                                            : std::max(0, rowWidth - minLabelWidth);
                const int clampedIndent = std::min(std::max(0, line.mIndent), maxIndent);
                const int labelX = leftPad + clampedIndent;
                const int labelW
                    = constrainLabelToValue ? std::max(0, valueX - labelX) : std::max(0, rowWidth - clampedIndent);
                const char* labelSkin = "SandTextController";
                if (parent == mLeftHealthBox || parent == mLeftLevelBox)
                    labelSkin = "NormalTextController";

                MyGUI::TextBox* label
                    = parent->createWidget<MyGUI::TextBox>(labelSkin, MyGUI::IntCoord(labelX, top, labelW, lineHeight),
                        MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
                label->setCaptionWithReplacing(formatLabelWithColor(line.mName, line.mLabelColor));
                const bool isBirthSignLine = line.mIsBirthSign && !mBirthSignId.empty();
                const ESM::RefId nativeFactionId = factionIdFromCustomStatsSourceId(line.mSourceId);
                if (isBirthSignLine)
                {
                    ToolTips::createBirthsignToolTip(label, mBirthSignId);
                    label->setUserString("ToolTipDynamic", "Stats");
                }
                else if (applyNativeFactionTooltip(label, nativeFactionId, mShowFactionRepInTooltip))
                {
                }
                else
                {
                    applyCustomSectionTooltip(label, line.mName, line.mDescription, line.mIconPath,
                        line.mIconBackgroundPath, line.mIconColor, line.mIconBackgroundColor, line.mTooltipTitle,
                        line.mTooltipSubtitle, line.mTooltipProgressBars);
                }
                label->setUserString("CollapsedLabel", line.mName);
                label->setUserString("CollapsedValue", line.mValue);
                label->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
                mLeftVanillaSectionWidgets.push_back(label);

                MyGUI::TextBox* value = parent->createWidget<MyGUI::TextBox>("SandTextRightController",
                    MyGUI::IntCoord(valueX, top, valueColumnWidth, lineHeight),
                    MyGUI::Align::Right | MyGUI::Align::Top);
                value->setCaption(line.mValue);
                if (!fixedValueColumn)
                {
                    const int valueTextWidth = value->getTextSize().width + 12;
                    const int maxValueWidth = std::max(0, rowWidth - clampedIndent - minLabelWidth);
                    const int dynamicValueWidth = std::clamp(valueTextWidth, 0, maxValueWidth);
                    const int dynamicValueX = leftPad + std::max(0, rowWidth - dynamicValueWidth);
                    value->setCoord(dynamicValueX, top, dynamicValueWidth, lineHeight);
                }
                if (isBirthSignLine)
                {
                    ToolTips::createBirthsignToolTip(value, mBirthSignId);
                    value->setUserString("ToolTipDynamic", "Stats");
                }
                else if (applyNativeFactionTooltip(value, nativeFactionId, mShowFactionRepInTooltip))
                {
                }
                else
                {
                    applyCustomSectionTooltip(value, line.mName, line.mDescription, line.mIconPath,
                        line.mIconBackgroundPath, line.mIconColor, line.mIconBackgroundColor, line.mTooltipTitle,
                        line.mTooltipSubtitle, line.mTooltipProgressBars);
                }
                value->setUserString("CollapsedLabel", line.mName);
                value->setUserString("CollapsedValue", line.mValue);
                value->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
                mLeftVanillaSectionWidgets.push_back(value);

                MyGUI::Widget* highlight = nullptr;
                if (useControllerSelectionHighlight())
                {
                    highlight = parent->createWidget<MyGUI::Widget>("ControllerHighlight",
                        MyGUI::IntCoord(leftPad, top, std::max(0, rowWidth), lineHeight),
                        MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
                    highlight->setNeedMouseFocus(false);
                    highlight->setDepth(1);
                    highlight->setVisible(false);
                    mLeftVanillaSectionWidgets.push_back(highlight);
                }

                if (parent == mAttributeView)
                    mInjectedAttributeRows.push_back({ label, value, highlight, top, clampedIndent });

                addControllerItem(false, label, { label, value }, highlight, false);
                ++renderedBefore;
            }

            return appendTop + static_cast<int>(renderedLines.size()) * lineHeight;
        };

        addSectionLines(mLeftHealthBox, healthSection, mLeftVanillaBaseHealthCoord.height - 4);

        int insertedBeforeLevel = 0;
        int insertedBeforeRace = 0;
        int insertedBeforeClass = 0;
        if (levelSection)
        {
            for (const CustomSectionLine& line : levelSection->mLines)
            {
                if (line.mShowProgress)
                    continue;
                const int order = sectionLineOrder(line.mOrder);
                if (order <= 1)
                    ++insertedBeforeLevel;
                if (order <= 2)
                    ++insertedBeforeRace;
                if (order <= 3)
                    ++insertedBeforeClass;
            }
        }
        setWidgetTop(mLevelRow, mLevelRowDefaultTop + insertedBeforeLevel * lineHeight);
        setWidgetTop(mLevelHighlight, mLevelRowDefaultTop + insertedBeforeLevel * lineHeight);
        setWidgetTop(mRaceRow, mRaceRowDefaultTop + insertedBeforeRace * lineHeight);
        setWidgetTop(mRaceHighlight, mRaceRowDefaultTop + insertedBeforeRace * lineHeight);
        setWidgetTop(mClassRow, mClassRowDefaultTop + insertedBeforeClass * lineHeight);
        setWidgetTop(mClassHighlight, mClassRowDefaultTop + insertedBeforeClass * lineHeight);
        addSectionLines(mLeftLevelBox, levelSection, mLeftVanillaBaseLevelCoord.height - 4);

        if (attributesSection && mAttributeView)
        {
            const int attributeRows = static_cast<int>(mAttributeControllerEntries.size());
            addSectionLines(mAttributeView, attributesSection, attributeRows * lineHeight);
        }
    }

    void StatsWindow::updateLeftCustomSectionsFromLua()
    {
        for (MyGUI::Widget* widget : mLeftCustomWidgets)
            MyGUI::Gui::getInstance().destroyWidget(widget);
        mLeftCustomWidgets.clear();

        if (!mLeftCustomBox || !mLeftCustomScroll || !mLeftCustomContent || !mLeftPane || !mLeftAttributesBox
            || !mLeftProgressBox)
            return;

        std::vector<const CustomSection*> leftSections;
        std::vector<const CustomSection*> leftProgressSections;
        for (const CustomSection& section : mCustomSections)
        {
            if (section.mPane != CustomSectionPane::Left || section.mLines.empty())
                continue;
            if (section.mId == "healthStats" || section.mId == "levelStats" || section.mId == "attributes")
                continue;
            bool hasProgressLine = false;
            bool hasNonProgressLine = false;
            for (const CustomSectionLine& line : section.mLines)
            {
                if (line.mShowProgress)
                    hasProgressLine = true;
                else
                    hasNonProgressLine = true;
            }
            if (hasProgressLine)
                leftProgressSections.push_back(&section);
            if (hasNonProgressLine)
                leftSections.push_back(&section);
        }
        std::sort(leftProgressSections.begin(), leftProgressSections.end(),
            [](const CustomSection* a, const CustomSection* b) {
                if (a == nullptr || b == nullptr)
                    return a != nullptr;
                if (a->mOrder != b->mOrder)
                    return a->mOrder < b->mOrder;
                return a->mHeader < b->mHeader;
            });
        // Plain left custom rows keep the old attributes-area layout. Progress rows get their own box under health.
        const bool hasLeftSections = !leftSections.empty();
        const bool hasProgressSections = !leftProgressSections.empty();
        const bool combineIntoAttributesBox = hasLeftSections || mUseExtendedAttributesContainer;
        if (!combineIntoAttributesBox && !hasProgressSections)
        {
            mLeftCustomHasMeaningfulOverflow = false;
            if (mLeftCustomScroll)
                mLeftCustomScroll->setViewOffset(MyGUI::IntPoint(0, 0));
            if (mLeftProgressBox)
                mLeftProgressBox->setVisible(false);
            if (mLeftCustomBox)
                mLeftCustomBox->setVisible(false);
            if (mAttributeView && mLeftAttributesBox && mAttributeView->getParent() != mLeftAttributesBox)
            {
                mAttributeView->detachFromWidget();
                mAttributeView->attachToWidget(mLeftAttributesBox);
                mAttributeView->setCoord(mAttributeViewDefaultCoord);
            }
            if (mAttributeView)
            {
                const int rowTotalWidth = std::max(0, mAttributeView->getWidth());
                const int valueWidth = std::min(getPreferredAttributeValueColumnWidth(), rowTotalWidth);
                const int valueLeft = std::max(0, rowTotalWidth - valueWidth);
                const int nameWidth = std::max(0, valueLeft);
                for (size_t i = 0; i < mAttributeControllerEntries.size(); ++i)
                {
                    AttributeControllerEntry& entry = mAttributeControllerEntries[i];
                    if (!entry.mTooltipWidget || !entry.mNameWidget || !entry.mValueWidget)
                        continue;
                    const int rowTop = static_cast<int>(i) * getStatsLineHeight();
                    entry.mTooltipWidget->setCoord(0, rowTop, rowTotalWidth, getStatsLineHeight());
                    entry.mNameWidget->setCoord(0, 0, nameWidth, getStatsLineHeight());
                    entry.mValueWidget->setCoord(valueLeft, 0, valueWidth, getStatsLineHeight());
                }
            }
            if (mAttributesHeader)
                mAttributesHeader->setVisible(false);
            mHasAppliedLeftCustomLayout = false;
            updateLeftCustomMouseFocus();
            return;
        }

        if (!mHasAppliedLeftCustomLayout)
        {
            if (mLeftHealthBox)
                mLeftHealthDefaultCoord = mLeftHealthBox->getCoord();
            if (mLeftLevelBox)
                mLeftLevelDefaultCoord = mLeftLevelBox->getCoord();
            if (mLeftAttributesBox)
                mLeftAttributesDefaultCoord = mLeftAttributesBox->getCoord();
            if (mAttributeView)
                mAttributeViewDefaultCoord = mAttributeView->getCoord();
        }

        const int lineHeight = getStatsLineHeight();
        const bool showAttributesHeader = false;
        const int attributesHeaderGap = 0;
        const int attributesHeaderHeight = 0;
        const int innerPadding = 4;
        const int attributeLines = std::max(1, static_cast<int>(mAttributeControllerEntries.size()));
        const int injectedAttributeLines = static_cast<int>(mInjectedAttributeRows.size());
        const int combinedAttributeLines = attributeLines + injectedAttributeLines;
        const int attributeRowsHeight = combinedAttributeLines * lineHeight;
        const int minAttributeHeight
            = innerPadding * 2 + attributesHeaderHeight + attributesHeaderGap + attributeRowsHeight;
        int linesCount = 0;
        const bool showCombinedAttributesHeader = hasLeftSections;
        const int nativeAttributeIndent = showCombinedAttributesHeader ? 12 : 0;
        const int customSeparatorLines = hasLeftSections ? 1 : 0; // divider between attributes and additions
        if (combineIntoAttributesBox)
            linesCount += (showCombinedAttributesHeader ? 1 : 0) + combinedAttributeLines;
        linesCount += customSeparatorLines;
        int visibleLeftSectionCount = 0;
        for (const CustomSection* section : leftSections)
        {
            int visibleLineCount = 0;
            for (const CustomSectionLine& line : section->mLines)
            {
                if (!line.mShowProgress)
                    ++visibleLineCount;
            }
            if (visibleLineCount <= 0)
                continue;
            ++visibleLeftSectionCount;
            linesCount += (section->mHeader.empty() ? 0 : 1) + visibleLineCount;
        }
        if (visibleLeftSectionCount > 1)
            linesCount += visibleLeftSectionCount - 1;
        const int customContentHeight = linesCount * lineHeight;
        int customContentTopOffset = 0;

        int progressLinesCount = 0;
        for (const CustomSection* section : leftProgressSections)
        {
            bool sectionHasVisibleProgress = false;
            for (const CustomSectionLine& line : section->mLines)
            {
                if (!line.mShowProgress)
                    continue;
                ++progressLinesCount;
                sectionHasVisibleProgress = true;
            }
            if (sectionHasVisibleProgress && progressLinesCount > 0 && section != leftProgressSections.front())
                ++progressLinesCount;
        }
        const int progressBottomSlack = 2;
        const int progressBoxHeight
            = hasProgressSections ? innerPadding * 2 + progressLinesCount * lineHeight + progressBottomSlack : 0;

        MyGUI::IntCoord attrCoord = mLeftAttributesDefaultCoord;
        MyGUI::IntCoord customBoxCoord = mLeftHealthDefaultCoord;
        if (!mLeftHealthBox)
            customBoxCoord = attrCoord;
        const MyGUI::IntCoord currentHealthCoord
            = mLeftHealthBox ? mLeftHealthBox->getCoord() : mLeftHealthDefaultCoord;
        const MyGUI::IntCoord currentLevelCoord = mLeftLevelBox ? mLeftLevelBox->getCoord() : mLeftLevelDefaultCoord;

        const int paneHeight = mLeftPane->getHeight();
        const auto fitBoxToLeftPaneWidth = [this](MyGUI::IntCoord coord) {
            coord.width = std::max(0, mLeftPane->getWidth() - coord.left);
            return coord;
        };
        if (mLeftHealthBox)
        {
            MyGUI::IntCoord healthCoord = fitBoxToLeftPaneWidth(mLeftHealthDefaultCoord);
            healthCoord.height = currentHealthCoord.height;
            mLeftHealthBox->setCoord(healthCoord);
        }
        if (mLeftLevelBox)
        {
            MyGUI::IntCoord levelCoord = fitBoxToLeftPaneWidth(mLeftLevelDefaultCoord);
            levelCoord.height = currentLevelCoord.height;
            mLeftLevelBox->setCoord(levelCoord);
        }
        attrCoord = fitBoxToLeftPaneWidth(attrCoord);
        customBoxCoord = fitBoxToLeftPaneWidth(customBoxCoord);

        if (hasProgressSections)
        {
            const int offset = progressBoxHeight + 8;
            if (mLeftLevelBox)
            {
                MyGUI::IntCoord levelCoord = fitBoxToLeftPaneWidth(mLeftLevelDefaultCoord);
                levelCoord.height = currentLevelCoord.height;
                mLeftLevelBox->setCoord(
                    levelCoord.left, mLeftLevelDefaultCoord.top + offset, levelCoord.width, levelCoord.height);
            }
            attrCoord.top = mLeftAttributesDefaultCoord.top + offset;
            const int maxAttributeHeight = std::max(40, mLeftAttributesDefaultCoord.height - offset);
            attrCoord.height = std::clamp(minAttributeHeight, 40, maxAttributeHeight);

            const int customTop = mLeftHealthDefaultCoord.top + mLeftHealthDefaultCoord.height + 8;
            mLeftProgressBox->setCoord(customBoxCoord.left, customTop, customBoxCoord.width, progressBoxHeight);
            mLeftProgressBox->setVisible(progressBoxHeight > 0);
        }
        else
        {
            mLeftProgressBox->setVisible(false);
        }

        if (mLeftLevelBox)
        {
            const int defaultLevelBottom = mLeftLevelDefaultCoord.top + mLeftLevelDefaultCoord.height;
            const int levelAttributeGap = std::max(0, mLeftAttributesDefaultCoord.top - defaultLevelBottom);
            const int protectedAttributeTop = mLeftLevelBox->getTop() + mLeftLevelBox->getHeight() + levelAttributeGap;
            if (attrCoord.top < protectedAttributeTop)
                attrCoord.top = protectedAttributeTop;
        }

        if (combineIntoAttributesBox)
        {
            // In combined mode, keep one unified container and fill the left pane down to the bottom.
            const int maxVisibleAttributeHeight = std::max(40, paneHeight - 8 - attrCoord.top);
            attrCoord.height = maxVisibleAttributeHeight;
            mLeftCustomBox->setCoord(attrCoord.left, attrCoord.top, attrCoord.width, attrCoord.height);
        }
        else
        {
            mLeftCustomBox->setVisible(false);
        }
        if (!combineIntoAttributesBox)
        {
            const int maxVisibleAttributeHeight = std::max(40, paneHeight - 8 - attrCoord.top);
            attrCoord.height = maxVisibleAttributeHeight;
        }
        const int attributeAreaHeight = attrCoord.height;

        mLeftAttributesBox->setCoord(attrCoord);
        if (mAttributesHeader)
        {
            mAttributesHeader->setCoord(
                4, 4, std::max(0, mLeftAttributesBox->getWidth() - 8), std::max(0, attributesHeaderHeight));
            mAttributesHeader->setVisible(showAttributesHeader);
        }
        if (mAttributeView)
        {
            const int bottomPad = std::max(0,
                mLeftAttributesDefaultCoord.height
                    - (mAttributeViewDefaultCoord.top + mAttributeViewDefaultCoord.height));
            const int attributeViewTop = mAttributeViewDefaultCoord.top;
            const int attributeViewHeight = std::max(0, attributeAreaHeight - attributeViewTop - bottomPad);
            if (!combineIntoAttributesBox)
            {
                if (mAttributeView->getParent() != mLeftAttributesBox)
                {
                    mAttributeView->detachFromWidget();
                    mAttributeView->attachToWidget(mLeftAttributesBox);
                }
                const int attributeViewRightPad = std::max(0,
                    mLeftAttributesDefaultCoord.width
                        - (mAttributeViewDefaultCoord.left + mAttributeViewDefaultCoord.width));
                const int attributeViewWidth
                    = std::max(0, attrCoord.width - mAttributeViewDefaultCoord.left - attributeViewRightPad);
                mAttributeView->setCoord(
                    mAttributeViewDefaultCoord.left, attributeViewTop, attributeViewWidth, attributeViewHeight);
            }
        }
        if (!combineIntoAttributesBox)
        {
            if (mLeftCustomScroll)
                mLeftCustomScroll->setViewOffset(MyGUI::IntPoint(0, 0));
            mLeftCustomHasMeaningfulOverflow = false;
            mLeftCustomBox->setVisible(false);
            updateLeftCustomMouseFocus();
        }

        if (combineIntoAttributesBox)
            mLeftCustomBox->setVisible(true);
        const int scrollMarginX = 4;
        const int scrollMarginY = combineIntoAttributesBox ? 2 : 4;
        const int contentPadLeft = 0;
        const int contentPadRightNoScroll = 4;
        const int contentPadRightWithScroll = 2;
        const int contentPadTop = 0;
        const int contentPadBottom = 0;
        const int attributeValueColumnWidth = getPreferredAttributeValueColumnWidth();
        const int combinedScrollTop = 0;
        const int scrollWidth = std::max(0, mLeftCustomBox->getWidth() - 4);
        const int scrollHeight = std::max(0, mLeftCustomBox->getHeight() - 7);
        const int totalContentHeight = contentPadTop + customContentTopOffset + customContentHeight + contentPadBottom;
        const int scrollBarReserve = 18;
        mLeftCustomScroll->setCoord(scrollMarginX, scrollMarginY + combinedScrollTop, scrollWidth, scrollHeight);
        mLeftCustomScroll->setVisibleVScroll(false);
        const int canvasHeight = std::max(scrollHeight, totalContentHeight);
        mLeftCustomScroll->setCanvasSize(scrollWidth, canvasHeight);
        mLeftCustomScroll->setVisibleVScroll(true);
        const bool needsScrollBar = canvasHeight > scrollHeight;
        mLeftCustomHasMeaningfulOverflow = needsScrollBar;
        const int minOffset = std::min(0, scrollHeight - canvasHeight);
        const int clampedOffset = needsScrollBar ? std::clamp(mLeftCustomScroll->getViewOffset().top, minOffset, 0) : 0;
        mLeftCustomScroll->setViewOffset(MyGUI::IntPoint(0, clampedOffset));

        const int attributesScrollRightPadding = combineIntoAttributesBox && needsScrollBar ? 2 : 0;
        const int contentPadRight
            = (needsScrollBar ? contentPadRightWithScroll : contentPadRightNoScroll) + attributesScrollRightPadding;
        const int contentScrollReserve = needsScrollBar ? scrollBarReserve : 0;
        const int contentInnerWidth
            = std::max(0, scrollWidth - contentScrollReserve - contentPadLeft - contentPadRight);
        mLeftCustomContent->setCoord(
            contentPadLeft, contentPadTop, contentInnerWidth, customContentTopOffset + customContentHeight);

        if (combineIntoAttributesBox && mAttributeView)
        {
            if (mAttributeView->getParent() != mLeftCustomContent)
            {
                mAttributeView->detachFromWidget();
                mAttributeView->attachToWidget(mLeftCustomContent);
            }

            const int attributeViewWidth = std::max(0, mLeftCustomContent->getWidth());
            const int rowTotalWidth = std::max(0, attributeViewWidth);
            const int rowValueWidth = std::min(attributeValueColumnWidth, rowTotalWidth);
            const int rowValueLeft = std::max(0, rowTotalWidth - rowValueWidth);
            const int rowNameWidth = std::max(0, rowValueLeft);
            mAttributeView->setCoord(0, 0, attributeViewWidth, std::max(0, mAttributeView->getHeight()));

            int rowTop = showCombinedAttributesHeader ? lineHeight : 0;
            for (AttributeControllerEntry& entry : mAttributeControllerEntries)
            {
                if (!entry.mTooltipWidget || !entry.mNameWidget || !entry.mValueWidget)
                    continue;

                const int clampedIndent = std::min(nativeAttributeIndent, std::max(0, rowNameWidth - 20));
                entry.mTooltipWidget->setCoord(0, rowTop, rowTotalWidth, lineHeight);
                entry.mNameWidget->setCoord(clampedIndent, 0, std::max(0, rowNameWidth - clampedIndent), lineHeight);
                entry.mValueWidget->setCoord(rowValueLeft, 0, rowValueWidth, lineHeight);
                rowTop += lineHeight;
            }
            int attributeViewHeight = rowTop;

            for (InjectedAttributeRow& row : mInjectedAttributeRows)
            {
                if (!row.mNameWidget || !row.mValueWidget)
                    continue;

                const int clampedIndent = std::min(std::max(0, row.mIndent), std::max(0, rowNameWidth - 20));
                row.mNameWidget->setCoord(
                    clampedIndent, row.mTop, std::max(0, rowValueLeft - clampedIndent), lineHeight);
                row.mValueWidget->setCoord(rowValueLeft, row.mTop, rowValueWidth, lineHeight);
                if (row.mHighlight)
                    row.mHighlight->setCoord(0, row.mTop, rowTotalWidth, lineHeight);
                attributeViewHeight = std::max(attributeViewHeight, row.mTop + lineHeight);
            }
            mAttributeView->setCoord(0, 0, attributeViewWidth, std::max(0, attributeViewHeight));
        }
        else if (mAttributeView)
        {
            // Restore default attribute row geometry when not using the combined container.
            const int rowTotalWidth = std::max(0, mAttributeView->getWidth());
            const int valueWidth = std::min(getPreferredAttributeValueColumnWidth(), rowTotalWidth);
            const int valueLeft = std::max(0, rowTotalWidth - valueWidth);
            const int nameWidth = std::max(0, valueLeft);
            for (size_t i = 0; i < mAttributeControllerEntries.size(); ++i)
            {
                AttributeControllerEntry& entry = mAttributeControllerEntries[i];
                if (!entry.mTooltipWidget || !entry.mNameWidget || !entry.mValueWidget)
                    continue;
                const int rowTop = static_cast<int>(i) * lineHeight;
                const int clampedIndent = std::min(nativeAttributeIndent, std::max(0, nameWidth - 20));
                entry.mTooltipWidget->setCoord(0, rowTop, rowTotalWidth, lineHeight);
                entry.mNameWidget->setCoord(clampedIndent, 0, std::max(0, nameWidth - clampedIndent), lineHeight);
                entry.mValueWidget->setCoord(valueLeft, 0, valueWidth, lineHeight);
            }
        }

        int top = customContentTopOffset;
        if (combineIntoAttributesBox)
        {
            if (showCombinedAttributesHeader)
            {
                const int combinedRowWidth = std::max(0, mLeftCustomContent->getWidth());
                MyGUI::TextBox* attributesHeader = mLeftCustomContent->createWidget<MyGUI::TextBox>("SandBrightText",
                    MyGUI::IntCoord(0, top, combinedRowWidth, lineHeight),
                    MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
                attributesHeader->setCaption("Attributes");
                attributesHeader->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
                mLeftCustomWidgets.push_back(attributesHeader);
                top += lineHeight;
            }
            top += attributeRowsHeight;

            if (hasLeftSections)
            {
                const int separatorInset = 10;
                const int separatorCenterAdjust = contentPadRight / 2;
                MyGUI::ImageBox* separator = mLeftCustomContent->createWidget<MyGUI::ImageBox>("MW_HLine",
                    MyGUI::IntCoord(separatorInset + separatorCenterAdjust - 2, top,
                        std::max(0, mLeftCustomContent->getWidth() - separatorInset * 2), lineHeight),
                    MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
                separator->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
                mLeftCustomWidgets.push_back(separator);
                top += lineHeight;
            }
        }

        const auto addProgressStyleRow = [&](MyGUI::Widget* parentContent, const CustomSectionLine& line, int rowTop) {
            const int rowLeft = 4;
            const int rowWidth = std::max(0, parentContent->getWidth() - 8);
            const int barWidth = 130;
            const int barLeft = std::max(74, rowWidth - barWidth);
            std::string progressTexture = line.mProgressBarTexture;

            MyGUI::Widget* rowWidget
                = parentContent->createWidget<MyGUI::Widget>("", MyGUI::IntCoord(rowLeft, rowTop, rowWidth, lineHeight),
                    MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
            rowWidget->setNeedMouseFocus(true);
            applyCustomSectionTooltip(rowWidget, line.mName, line.mDescription, line.mIconPath,
                line.mIconBackgroundPath, line.mIconColor, line.mIconBackgroundColor, line.mTooltipTitle,
                line.mTooltipSubtitle, line.mTooltipProgressBars);
            rowWidget->setUserString("CollapsedLabel", line.mName);
            rowWidget->setUserString("CollapsedValue",
                line.mShowProgress ? progressDisplayText(line.mValue, line.mBase, line.mMaxLevel) : line.mValue);
            rowWidget->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
            mLeftCustomWidgets.push_back(rowWidget);

            MyGUI::TextBox* label = rowWidget->createWidget<MyGUI::TextBox>("NormalTextController",
                MyGUI::IntCoord(0, 0, rowWidth, lineHeight),
                MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
            label->setNeedMouseFocus(false);
            label->setDepth(1);
            const std::string normalizedLabelColor = normalizeLabelColorToken(line.mLabelColor);
            if (normalizedLabelColor.empty() || normalizedLabelColor == "normal" || normalizedLabelColor == "header")
                label->setCaption(MyGUI::UString(line.mName));
            else
                label->setCaptionWithReplacing(formatLabelWithColor(line.mName, line.mLabelColor));

            MyGUI::TextBox* valueText = nullptr;
            if (line.mShowProgress)
            {
                MyGUI::Widget* valueBox = rowWidget->createWidget<MyGUI::Widget>("MW_Box",
                    MyGUI::IntCoord(barLeft, 0, barWidth, lineHeight), MyGUI::Align::Right | MyGUI::Align::Top);
                valueBox->setNeedMouseFocus(false);

                const int innerWidth = std::max(0, barWidth - 4);
                const int innerHeight = std::max(0, lineHeight - 4);
                if (!progressTexture.empty())
                {
                    constexpr int atlasWidth = 512;
                    constexpr int atlasHeight = 32;
                    constexpr int atlasMargin = 20;
                    constexpr int atlasMarginTop = 7;
                    constexpr int atlasMarginBottom = 6;
                    const int usableWidth = atlasWidth - atlasMargin * 2;
                    const int usableHeight = atlasHeight - atlasMarginTop - atlasMarginBottom;
                    const int centerInTexture = atlasMargin + usableWidth / 2;
                    const int centerInParent = innerWidth / 2;
                    const auto addTextureFill = [&](float progress, float alpha) {
                        const float clampedProgress = std::clamp(progress, 0.f, 1.f);
                        int renderLeft = 0;
                        int renderWidth = 0;
                        int textureLeft = centerInTexture;
                        int textureWidth = 0;
                        if (clampedProgress < 0.5f)
                        {
                            const float fillAmount = (0.5f - clampedProgress) * 2.f;
                            textureWidth = std::clamp(
                                static_cast<int>(std::lround(fillAmount * (usableWidth / 2.f))), 0, usableWidth / 2);
                            textureLeft = centerInTexture - textureWidth;
                            renderWidth = std::clamp(
                                static_cast<int>(std::lround(fillAmount * centerInParent)), 0, centerInParent);
                            renderLeft = centerInParent - renderWidth;
                        }
                        else
                        {
                            const float fillAmount = (clampedProgress - 0.5f) * 2.f;
                            textureWidth = std::clamp(
                                static_cast<int>(std::lround(fillAmount * (usableWidth / 2.f))), 0, usableWidth / 2);
                            renderLeft = centerInParent;
                            renderWidth = std::clamp(static_cast<int>(std::lround(fillAmount * centerInParent)), 0,
                                innerWidth - centerInParent);
                        }

                        if (renderWidth <= 0 || innerHeight <= 0 || textureWidth <= 0)
                            return;

                        const VFS::Path::Normalized texturePath = VFS::Path::toNormalized(progressTexture);
                        const auto* vfs = MWBase::Environment::get().getResourceSystem()->getVFS();
                        MyGUI::ImageBox* fill = valueBox->createWidget<MyGUI::ImageBox>("ImageBox",
                            MyGUI::IntCoord(2 + renderLeft, 2, renderWidth, innerHeight),
                            MyGUI::Align::Left | MyGUI::Align::Top);
                        fill->setNeedMouseFocus(false);
                        fill->setImageTexture(Misc::ResourceHelpers::correctTexturePath(texturePath, *vfs));
                        fill->setImageTile(MyGUI::IntSize(textureWidth, usableHeight));
                        fill->setImageCoord(MyGUI::IntCoord(textureLeft, atlasMarginTop, textureWidth, usableHeight));
                        fill->setAlpha(alpha);
                    };

                    const float currentProgress = std::clamp(line.mProgress, 0.f, 1.f);
                    const bool hasOverlay = line.mProgressBarOverlay >= 0.f;
                    const float overlayProgress = std::clamp(line.mProgressBarOverlay, 0.f, 1.f);
                    if (hasOverlay)
                    {
                        const bool sameSide = (currentProgress < 0.5f) == (overlayProgress < 0.5f);
                        const float overlayAlpha = line.mProgressBarOverlayAlpha >= 0.f
                            ? std::clamp(line.mProgressBarOverlayAlpha, 0.f, 1.f)
                            : 0.4f;
                        if (sameSide)
                        {
                            const float currentDistance = std::abs(currentProgress - 0.5f);
                            const float overlayDistance = std::abs(overlayProgress - 0.5f);
                            addTextureFill(currentProgress, currentDistance <= overlayDistance ? 1.f : 0.4f);
                            addTextureFill(overlayProgress, overlayDistance < currentDistance ? 1.f : overlayAlpha);
                        }
                        else
                        {
                            addTextureFill(currentProgress, overlayAlpha);
                            addTextureFill(overlayProgress, overlayAlpha);
                        }
                    }
                    else
                    {
                        addTextureFill(currentProgress, 1.f);
                    }

                    for (float marker : line.mProgressBarMarkers)
                    {
                        const float clampedMarker = std::clamp(marker, 0.f, 1.f);
                        const int markerX = std::clamp(
                            2 + static_cast<int>(std::lround(clampedMarker * innerWidth)) - 1, 2, 2 + innerWidth - 2);
                        MyGUI::ImageBox* divider = valueBox->createWidget<MyGUI::ImageBox>("ImageBox",
                            MyGUI::IntCoord(markerX, 2, 2, innerHeight), MyGUI::Align::Left | MyGUI::Align::Top);
                        divider->setNeedMouseFocus(false);
                        divider->setImageTexture("textures\\menu_thin_border_left.dds");
                        divider->setImageTile(MyGUI::IntSize(2, std::max(1, innerHeight)));
                        divider->setImageCoord(MyGUI::IntCoord(0, 0, 2, std::max(1, innerHeight)));
                        divider->setAlpha(0.5f);
                    }

                    for (const auto& overlay : line.mProgressBarBottomOverlays)
                    {
                        const int overlayWidth = std::clamp(
                            static_cast<int>(std::lround(innerWidth * std::clamp(overlay.mWidth, 0.f, 1.f))), 0,
                            innerWidth);
                        const int overlayHeight = std::clamp(
                            static_cast<int>(std::lround(innerHeight * std::clamp(overlay.mHeight, 0.f, 1.f))), 1,
                            innerHeight);
                        if (overlayWidth > 0)
                        {
                            const int overlayTop = 2 + std::max(0, innerHeight - overlayHeight);
                            const int overlayLeft = 2
                                + std::clamp(
                                    static_cast<int>(std::lround(innerWidth * std::clamp(overlay.mPositionX, 0.f, 1.f)
                                        - overlayWidth * std::clamp(overlay.mAnchorX, 0.f, 1.f))),
                                    0, std::max(0, innerWidth - overlayWidth));
                            if (!overlay.mTexture.empty() && !Misc::StringUtils::ciEqual(overlay.mTexture, "white"))
                            {
                                const VFS::Path::Normalized overlayTexturePath
                                    = VFS::Path::toNormalized(overlay.mTexture);
                                const auto* vfs = MWBase::Environment::get().getResourceSystem()->getVFS();
                                MyGUI::ImageBox* overlayWidget = valueBox->createWidget<MyGUI::ImageBox>("ImageBox",
                                    MyGUI::IntCoord(overlayLeft, overlayTop, overlayWidth, overlayHeight),
                                    MyGUI::Align::Left | MyGUI::Align::Top);
                                overlayWidget->setNeedMouseFocus(false);
                                overlayWidget->setImageTexture(
                                    Misc::ResourceHelpers::correctTexturePath(overlayTexturePath, *vfs));
                                overlayWidget->setImageTile(
                                    MyGUI::IntSize(std::max(1, overlayWidth), std::max(1, overlayHeight)));
                                overlayWidget->setImageCoord(
                                    MyGUI::IntCoord(0, 0, std::max(1, overlayWidth), std::max(1, overlayHeight)));
                                overlayWidget->setAlpha(std::clamp(overlay.mAlpha, 0.f, 1.f));
                            }
                            else
                            {
                                MyGUI::Widget* overlayWidget = valueBox->createWidget<MyGUI::Widget>("MW_Track_Blue",
                                    MyGUI::IntCoord(overlayLeft, overlayTop, overlayWidth, overlayHeight),
                                    MyGUI::Align::Left | MyGUI::Align::Top);
                                overlayWidget->setNeedMouseFocus(false);
                                overlayWidget->setAlpha(std::clamp(overlay.mAlpha, 0.f, 1.f));
                                overlayWidget->setColour(parseProgressColourString(overlay.mColor, "MW_Progress_Blue"));
                            }
                        }
                    }

                    if (!line.mProgressBarArrow.mTexture.empty())
                    {
                        const int arrowWidth
                            = std::max(1, static_cast<int>(std::lround(line.mProgressBarArrow.mSizeX)));
                        const int arrowHeight
                            = std::max(1, static_cast<int>(std::lround(line.mProgressBarArrow.mSizeY)));
                        const int arrowLeft = 2
                            + std::clamp(static_cast<int>(std::lround(line.mProgressBarArrow.mPositionX
                                             - line.mProgressBarArrow.mSizeX * line.mProgressBarArrow.mAnchorX)),
                                0, std::max(0, innerWidth - arrowWidth));
                        const int arrowTop = 2
                            + std::clamp(static_cast<int>(std::lround(line.mProgressBarArrow.mPositionY
                                             - line.mProgressBarArrow.mSizeY * line.mProgressBarArrow.mAnchorY)),
                                0, std::max(0, innerHeight - arrowHeight));
                        const VFS::Path::Normalized arrowTexturePath
                            = VFS::Path::toNormalized(line.mProgressBarArrow.mTexture);
                        const auto* vfs = MWBase::Environment::get().getResourceSystem()->getVFS();
                        MyGUI::ImageBox* arrowWidget = valueBox->createWidget<MyGUI::ImageBox>("ImageBox",
                            MyGUI::IntCoord(arrowLeft, arrowTop, arrowWidth, arrowHeight),
                            MyGUI::Align::Left | MyGUI::Align::Top);
                        arrowWidget->setNeedMouseFocus(false);
                        arrowWidget->setImageTexture(Misc::ResourceHelpers::correctTexturePath(arrowTexturePath, *vfs));
                        if (!line.mProgressBarArrow.mColor.empty())
                            arrowWidget->setColour(
                                parseProgressColourString(line.mProgressBarArrow.mColor, "MW_Progress_Red"));
                        arrowWidget->setAlpha(std::clamp(line.mProgressBarArrow.mAlpha, 0.f, 1.f));
                    }
                }
                else
                {
                    const int fillWidth
                        = std::clamp(static_cast<int>(std::lround(innerWidth * line.mProgress)), 0, innerWidth);
                    if (fillWidth > 0 && innerHeight > 0)
                    {
                        MyGUI::Widget* fill = valueBox->createWidget<MyGUI::Widget>("MW_Track_Red",
                            MyGUI::IntCoord(2, 2, fillWidth, innerHeight), MyGUI::Align::Left | MyGUI::Align::Top);
                        fill->setNeedMouseFocus(false);
                        const std::string progressSkin
                            = line.mProgressBarSkin.empty() ? std::string("MW_Progress_Red") : line.mProgressBarSkin;
                        fill->setColour(parseProgressColourString(line.mProgressBarColor, progressSkin));
                    }
                }

                valueText = valueBox->createWidget<MyGUI::TextBox>("ProgressTextController",
                    MyGUI::IntCoord(0, 3, barWidth, 16), MyGUI::Align::Right | MyGUI::Align::VCenter);
                valueText->setNeedMouseFocus(false);
                valueText->setDepth(2);
                valueText->setCaption(progressDisplayText(line.mValue, line.mBase, line.mMaxLevel));
            }
            else
            {
                MyGUI::Widget* valueBox = rowWidget->createWidget<MyGUI::Widget>("MW_Box",
                    MyGUI::IntCoord(barLeft, 0, barWidth, lineHeight), MyGUI::Align::Right | MyGUI::Align::Top);
                valueBox->setNeedMouseFocus(false);
                valueText = valueBox->createWidget<MyGUI::TextBox>("ProgressTextController",
                    MyGUI::IntCoord(0, 3, barWidth, 16), MyGUI::Align::Right | MyGUI::Align::VCenter);
                valueText->setNeedMouseFocus(false);
                valueText->setDepth(2);
                valueText->setCaption(line.mValue);
            }

            MyGUI::Widget* highlight = nullptr;
            if (useControllerSelectionHighlight())
            {
                highlight = parentContent->createWidget<MyGUI::Widget>("ControllerHighlight",
                    MyGUI::IntCoord(rowLeft, rowTop, rowWidth, lineHeight),
                    MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
                highlight->setNeedMouseFocus(false);
                highlight->setDepth(1);
                highlight->setVisible(false);
                mLeftCustomWidgets.push_back(highlight);
            }

            addControllerItem(false, rowWidget, { label }, highlight, false);
        };

        if (!leftProgressSections.empty())
        {
            int progressTop = innerPadding;
            bool firstProgressSection = true;
            for (const CustomSection* section : leftProgressSections)
            {
                if (!section)
                    continue;

                if (!firstProgressSection)
                {
                    const int separatorInset = 10;
                    MyGUI::ImageBox* separator = mLeftProgressBox->createWidget<MyGUI::ImageBox>("MW_HLine",
                        MyGUI::IntCoord(separatorInset - 2, progressTop,
                            std::max(0, mLeftProgressBox->getWidth() - separatorInset * 2), lineHeight),
                        MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
                    separator->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
                    mLeftCustomWidgets.push_back(separator);
                    progressTop += lineHeight;
                }

                for (const CustomSectionLine& line : section->mLines)
                {
                    if (!line.mShowProgress)
                        continue;
                    addProgressStyleRow(mLeftProgressBox, line, progressTop);
                    progressTop += lineHeight;
                }

                firstProgressSection = false;
            }
        }

        if (!combineIntoAttributesBox)
        {
            mHasAppliedLeftCustomLayout = true;
            if (mAttributeView && mLeftAttributesBox && mAttributeView->getParent() != mLeftAttributesBox)
            {
                mAttributeView->detachFromWidget();
                mAttributeView->attachToWidget(mLeftAttributesBox);
                mAttributeView->setCoord(mAttributeViewDefaultCoord);
            }
            updateLeftCustomMouseFocus();
            return;
        }

        bool firstCustomSection = true;
        const TranslatedSectionHost leftCustomHost{ mLeftCustomContent, &mLeftCustomWidgets, false, 0,
            std::max(0, mLeftCustomContent->getWidth()) };
        for (const CustomSection* section : leftSections)
        {
            std::size_t visibleLineCount = 0;
            for (const CustomSectionLine& line : section->mLines)
            {
                if (!line.mShowProgress)
                    ++visibleLineCount;
            }
            if (visibleLineCount == 0)
                continue;

            if (!firstCustomSection)
            {
                const int separatorInset = 10;
                const int separatorCenterAdjust = contentPadRight / 2;
                MyGUI::ImageBox* sectionSeparator = mLeftCustomContent->createWidget<MyGUI::ImageBox>("MW_HLine",
                    MyGUI::IntCoord(separatorInset + separatorCenterAdjust - 2, top,
                        std::max(0, mLeftCustomContent->getWidth() - separatorInset * 2), lineHeight),
                    MyGUI::Align::Left | MyGUI::Align::Top | MyGUI::Align::HStretch);
                sectionSeparator->eventMouseWheel += MyGUI::newDelegate(this, &StatsWindow::onLeftCustomMouseWheel);
                mLeftCustomWidgets.push_back(sectionSeparator);
                top += lineHeight;
            }

            MyGUI::Widget* header = renderTranslatedSectionHeader(section->mHeader, leftCustomHost, top);

            for (const CustomSectionLine& line : section->mLines)
            {
                if (line.mShowProgress)
                    continue;
                renderTranslatedSectionLine(line, leftCustomHost, top, header);
            }

            firstCustomSection = false;
        }

        mHasAppliedLeftCustomLayout = true;
        updateLeftCustomMouseFocus();
    }

    void StatsWindow::updateSkillArea()
    {
        mChanged = false;
        mHasSeenCustomSkillsRevision = false;

        resetControllerItems();
        clearTranslatedVanillaLeftSectionWidgets();

        for (MyGUI::Widget* widget : mSkillWidgets)
        {
            MyGUI::Gui::getInstance().destroyWidget(widget);
        }
        mSkillWidgets.clear();
        mCustomSkillWidgetMap.clear();

        const int valueSize = 40;
        MyGUI::IntCoord coord1(10, 0, mSkillView->getWidth() - (10 + valueSize) - 24, 18);
        MyGUI::IntCoord coord2(coord1.left + coord1.width, coord1.top, valueSize, coord1.height);

        if (!mMajorSkills.empty())
            addSkills(mMajorSkills, "sSkillClassMajor", "Major Skills", coord1, coord2);

        if (!mMinorSkills.empty())
            addSkills(mMinorSkills, "sSkillClassMinor", "Minor Skills", coord1, coord2);

        if (!mMiscSkills.empty())
            addSkills(mMiscSkills, "sSkillClassMisc", "Misc Skills", coord1, coord2);

        addCustomSkills(coord1, coord2);
        addTranslatedCustomSections(coord1, coord2, true);
        injectTranslatedVanillaSectionsInLeftPane();
        updateLeftCustomSectionsFromLua();
        sortControllerPaneItemsByVisualTop(mControllerLeftItems);
        sortControllerPaneItemsByVisualTop(mControllerRightItems);

        bool suppressFaction = false;
        bool suppressBirthSign = false;
        bool suppressReputation = false;
        bool suppressBounty = mSuppressNativeBounty;
        if (mMoveFactionsAndReputationLeft)
        {
            suppressFaction = true;
            suppressReputation = true;
        }
        for (const CustomSection& section : mCustomSections)
        {
            if (section.mLines.empty())
                continue;

            if (section.mId == "faction")
                suppressFaction = true;
            else if (section.mId == "birthSign")
                suppressBirthSign = true;
            else if (section.mId == "reputation")
                suppressReputation = true;
            else if (section.mId == "bounty")
                suppressBounty = true;

            for (const CustomSectionLine& line : section.mLines)
            {
                if (!suppressBirthSign && sourceIdEndsWith(line.mSourceId, "birthSign"))
                    suppressBirthSign = true;
                if (!suppressReputation && sourceIdEndsWith(line.mSourceId, "reputation"))
                    suppressReputation = true;
                if (!suppressBounty && sourceIdEndsWith(line.mSourceId, "bounty"))
                    suppressBounty = true;
            }
        }

        MWBase::World* world = MWBase::Environment::get().getWorld();
        const MWWorld::ESMStore& store = world->getStore();
        const ESM::NPC* player = world->getPlayerPtr().get<ESM::NPC>()->mBase;

        // race tooltip
        const ESM::Race* playerRace = store.get<ESM::Race>().find(player->mRace);

        MyGUI::Widget* raceWidget;
        getWidget(raceWidget, "RaceText");
        ToolTips::createRaceToolTip(raceWidget, playerRace);
        getWidget(raceWidget, "Race_str");
        ToolTips::createRaceToolTip(raceWidget, playerRace);

        // class tooltip
        MyGUI::Widget* classWidget;

        const ESM::Class* playerClass = store.get<ESM::Class>().find(player->mClass);

        getWidget(classWidget, "ClassText");
        ToolTips::createClassToolTip(classWidget, *playerClass);
        getWidget(classWidget, "Class_str");
        ToolTips::createClassToolTip(classWidget, *playerClass);

        for (const auto& [attrId, valueWidget] : mAttributeWidgets)
        {
            if (!valueWidget)
                continue;
            MyGUI::Widget* tooltipWidget = valueWidget->getParent();
            if (!tooltipWidget)
                continue;

            std::string description;
            std::string attributeName;
            if (const ESM::Attribute* attr = store.get<ESM::Attribute>().search(attrId))
            {
                description = attr->mDescription;
                attributeName = attr->mName;
            }

            if (const auto it = mTranslatedVanillaLineOverrides.find(attrId.serializeText());
                it != mTranslatedVanillaLineOverrides.end() && !it->second.mDescription.empty())
            {
                description = it->second.mDescription;
            }

            if (!description.empty())
                tooltipWidget->setUserString("Caption_AttributeDescription", description);
            configureStructuredStatsTooltip(tooltipWidget, "AttributeToolTip", attributeName, {}, description);

            int progressCount = 0;
            if (const auto it = mTranslatedVanillaLineOverrides.find(attrId.serializeText());
                it != mTranslatedVanillaLineOverrides.end())
            {
                setStructuredStatsTooltipProgressBars(tooltipWidget, it->second.mTooltipProgressBars);
                progressCount = static_cast<int>(it->second.mTooltipProgressBars.size());
                for (int i = 0; i < progressCount; ++i)
                {
                    const auto& bar = it->second.mTooltipProgressBars[static_cast<std::size_t>(i)];
                    const std::string suffix = std::to_string(i + 1);
                    tooltipWidget->setUserString(
                        "Range_TranslatedAttributeProgress" + suffix, MyGUI::utility::toString(bar.mMaxValue));
                    tooltipWidget->setUserString(
                        "RangePosition_TranslatedAttributeProgress" + suffix, MyGUI::utility::toString(bar.mValue));
                    tooltipWidget->setUserString("Caption_TranslatedAttributeProgressLabel" + suffix, bar.mLabel);
                }
            }
            else
                setStructuredStatsTooltipProgressBars(tooltipWidget, {});
            tooltipWidget->setUserString(
                "Range_TranslatedAttributeProgressCount", MyGUI::utility::toString(progressCount));
        }
        updateLeftCustomMouseFocus();

        if (!suppressFaction && !mFactions.empty())
        {
            bool firstFaction = true;
            for (const auto& [factionId, factionRank] : mFactions)
            {
                (void)factionRank;
                const ESM::Faction* faction = store.get<ESM::Faction>().find(factionId);
                if (faction->mData.mFlags & ESM::Faction::Hidden)
                    continue;

                if (firstFaction)
                {
                    // Add a line separator if there are items above
                    if (!mSkillWidgets.empty())
                        addSeparator(coord1, coord2);

                    addGroup(MWBase::Environment::get().getWindowManager()->getGameSettingString("sFaction", "Faction"),
                        coord1, coord2);

                    firstFaction = false;
                }

                MyGUI::Widget* w = addItem(faction->mName, coord1, coord2);

                applyNativeFactionTooltip(w, factionId, mShowFactionRepInTooltip);
                w->setUserString("CollapsedLabel", faction->mName);
                w->setUserString("CollapsedValue", "");
            }
        }

        if (!suppressBirthSign && !mBirthSignId.empty())
        {
            // Add a line separator if there are items above
            if (!mSkillWidgets.empty())
                addSeparator(coord1, coord2);

            addGroup(MWBase::Environment::get().getWindowManager()->getGameSettingString("sBirthSign", "Sign"), coord1,
                coord2);
            const ESM::BirthSign* sign = store.get<ESM::BirthSign>().find(mBirthSignId);
            MyGUI::Widget* w = addItem(sign->mName, coord1, coord2);

            ToolTips::createBirthsignToolTip(w, mBirthSignId);
            w->setUserString("ToolTipDynamic", "Stats");
            w->setUserString("CollapsedLabel", sign->mName);
            w->setUserString("CollapsedValue", "");
        }

        if (!suppressReputation || !suppressBounty)
        {
            // Add a line separator if there are items above
            if (!mSkillWidgets.empty())
                addSeparator(coord1, coord2);
        }

        if (!suppressReputation)
        {
            const std::string reputationLabel = std::string(
                MWBase::Environment::get().getWindowManager()->getGameSettingString("sReputation", "Reputation"));
            const std::string reputationValue = MyGUI::utility::toString(static_cast<int>(mReputation));
            const auto reputationWidgets = addValueItem(reputationLabel, reputationValue, "normal", coord1, coord2);
            const std::string reputationCollapsedLabel
                = "#{fontcolourhtml=header}" + reputationLabel + "#{fontcolourhtml=normal}";
            for (MyGUI::TextBox* widget : { reputationWidgets.first, reputationWidgets.second })
            {
                if (!widget)
                    continue;
                widget->setUserString("CollapsedLabel", reputationCollapsedLabel);
                widget->setUserString("CollapsedValue", reputationValue);
            }

            for (int i = 0; i < 2; ++i)
            {
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("ToolTipType", "Layout");
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("ToolTipLayout", "TextToolTipOneLine");
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString(
                    "Caption_TextOneLine", "Your fame rating in the world of Morrowind.");
            }
        }

        if (!suppressBounty)
        {
            const std::string bountyLabel
                = std::string(MWBase::Environment::get().getWindowManager()->getGameSettingString("sBounty", "Bounty"));
            const std::string bountyValue = MyGUI::utility::toString(static_cast<int>(mBounty));
            const auto bountyWidgets = addValueItem(bountyLabel, bountyValue, "normal", coord1, coord2);
            const std::string bountyCollapsedLabel
                = "#{fontcolourhtml=header}" + bountyLabel + "#{fontcolourhtml=normal}";
            for (MyGUI::TextBox* widget : { bountyWidgets.first, bountyWidgets.second })
            {
                if (!widget)
                    continue;
                widget->setUserString("CollapsedLabel", bountyCollapsedLabel);
                widget->setUserString("CollapsedValue", bountyValue);
            }

            for (int i = 0; i < 2; ++i)
            {
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("ToolTipType", "Layout");
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString("ToolTipLayout", "TextToolTipOneLine");
                mSkillWidgets[mSkillWidgets.size() - 1 - i]->setUserString(
                    "Caption_TextOneLine", "The penalty you must pay for your crimes, if caught.");
            }
        }

        addTranslatedCustomSections(coord1, coord2, false);

        // Canvas size must be expressed with VScroll disabled, otherwise MyGUI would expand the scroll area when the
        // scrollbar is hidden
        mSkillView->setVisibleVScroll(false);
        mSkillView->setCanvasSize(mSkillView->getWidth(), std::max(mSkillView->getHeight(), coord1.top));
        mSkillView->setVisibleVScroll(true);
        mLastSkillViewSize = mSkillView->getSize();

        if (Settings::gui().mControllerMenus && mActiveControllerWindow && !mControllerItems.empty())
        {
            mControllerFocus = std::min(mControllerFocus, mControllerItems.size() - 1);
            updateControllerFocus(mControllerItems.size(), mControllerFocus);
        }
    }

    void StatsWindow::resetFixedWindowGeometry()
    {
        if (MyGUI::Window* window = mMainWidget->castType<MyGUI::Window>(false))
        {
            MyGUI::IntSize viewSize = MyGUI::RenderManager::getInstance().getViewSize();
            window->setCoord(getFixedWindowCoord(viewSize));
        }
    }

    void StatsWindow::onPinToggled()
    {
        Settings::windows().mStatsPin.set(mPinned);

        MWBase::Environment::get().getWindowManager()->setHMSVisibility(!mPinned);
    }

    void StatsWindow::onTitleDoubleClicked()
    {
        if (Settings::gui().mControllerMenus)
            return;
        else if (MyGUI::InputManager::getInstance().isShiftPressed())
        {
            MWBase::Environment::get().getWindowManager()->toggleMaximized(this);
            MyGUI::Window* t = mMainWidget->castType<MyGUI::Window>();
            onWindowResize(t);
        }
        else if (!mPinned)
            MWBase::Environment::get().getWindowManager()->toggleVisible(GW_Stats);
    }

    bool StatsWindow::onControllerButtonEvent(const SDL_ControllerButtonEvent& arg)
    {
        if (arg.button == SDL_CONTROLLER_BUTTON_B)
            MWBase::Environment::get().getWindowManager()->exitCurrentGuiMode();
        else if (arg.button == SDL_CONTROLLER_BUTTON_DPAD_UP || arg.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
        {
            if (mControllerItems.empty())
                return true;

            const bool rightPane = mControllerItems[mControllerFocus].mRightPane;
            MWBase::Environment::get().getWindowManager()->restoreControllerTooltips();
            const std::vector<size_t>& list = rightPane ? mControllerRightItems : mControllerLeftItems;
            if (list.empty())
                return true;

            const auto it = std::find(list.begin(), list.end(), mControllerFocus);
            size_t index = 0;
            if (it != list.end())
                index = static_cast<size_t>(std::distance(list.begin(), it));

            const int delta = (arg.button == SDL_CONTROLLER_BUTTON_DPAD_UP) ? -1 : 1;
            const size_t prevIndex = index;
            index = wrap(index, list.size(), delta);
            setControllerFocus(list[index]);
            if (!rightPane && delta > 0 && index < prevIndex && mLeftCustomScroll != nullptr)
                mLeftCustomScroll->setViewOffset(MyGUI::IntPoint(0, 0));
            if (rightPane)
                mLastLeftFocus = mControllerItems.size();
            else
                mLastRightFocus = mControllerItems.size();
        }
        else if (arg.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || arg.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
        {
            if (mControllerItems.empty())
                return true;

            const bool targetRightPane = (arg.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
            MWBase::Environment::get().getWindowManager()->restoreControllerTooltips();
            if (targetRightPane == mControllerItems[mControllerFocus].mRightPane)
                return true;

            const std::vector<size_t>& list = targetRightPane ? mControllerRightItems : mControllerLeftItems;
            size_t newFocus = mControllerItems.size();
            if (!list.empty())
            {
                const size_t remembered = targetRightPane ? mLastRightFocus : mLastLeftFocus;
                if (remembered < mControllerItems.size() && mControllerItems[remembered].mRightPane == targetRightPane
                    && std::find(list.begin(), list.end(), remembered) != list.end())
                {
                    newFocus = remembered;
                }
                else
                {
                    newFocus
                        = findClosestControllerItem(targetRightPane, mControllerItems[mControllerFocus].mTooltipWidget);
                }
            }
            if (newFocus < mControllerItems.size())
                setControllerFocus(newFocus);
        }

        return true;
    }

    void StatsWindow::setActiveControllerWindow(bool active)
    {
        MWBase::WindowManager* winMgr = MWBase::Environment::get().getWindowManager();
        if (winMgr->getMode() == MWGui::GM_Inventory)
        {
            MyGUI::IntSize viewSize = MyGUI::RenderManager::getInstance().getViewSize();
            const MyGUI::IntCoord coord = getFixedWindowCoord(viewSize);

            MyGUI::Window* window = mMainWidget->castType<MyGUI::Window>();
            window->setCoord(coord.left, active ? coord.top : viewSize.height + 1, coord.width, coord.height);

            if (active)
                onWindowResize(window);
        }

        WindowBase::setActiveControllerWindow(active);

        if (Settings::gui().mControllerMenus)
        {
            winMgr->setControllerTooltipVisible(active && Settings::gui().mControllerTooltips);

            if (active && !mControllerItems.empty())
            {
                mControllerFocus = std::min(mControllerFocus, mControllerItems.size() - 1);
                updateControllerFocus(mControllerItems.size(), mControllerFocus);
                mPendingControllerFocusRefresh = true;
            }
            else if (!active && !mControllerItems.empty())
            {
                updateControllerFocus(mControllerFocus, mControllerItems.size());
            }
        }
    }

    void StatsWindow::resetControllerItems()
    {
        if (mActiveControllerWindow && !mControllerItems.empty())
            updateControllerFocus(mControllerFocus, mControllerItems.size());

        const auto previousStates = mControllerBaseStates;

        for (const ControllerItem& item : mControllerItems)
        {
            if (item.mOwnsHighlight && item.mHighlight)
                MyGUI::Gui::getInstance().destroyWidget(item.mHighlight);
        }

        mControllerItems.clear();
        mControllerLeftItems.clear();
        mControllerRightItems.clear();
        mControllerBaseStates.clear();

        for (const StaticControllerEntry& entry : mStaticControllerEntries)
            addControllerItem(
                false, entry.mTooltipWidget, entry.mTextWidgets, entry.mHighlight, entry.mHighlightFollowsTooltip);

        for (const AttributeControllerEntry& entry : mAttributeControllerEntries)
        {
            if (auto it = previousStates.find(entry.mNameWidget); it != previousStates.end())
                mControllerBaseStates[entry.mNameWidget] = it->second;
            if (auto it = previousStates.find(entry.mValueWidget); it != previousStates.end())
                mControllerBaseStates[entry.mValueWidget] = it->second;

            addControllerItem(false, entry.mTooltipWidget, { entry.mNameWidget, entry.mValueWidget });
        }
    }

    void StatsWindow::addStaticControllerEntry(MyGUI::Widget* tooltipWidget,
        const std::initializer_list<MyGUI::TextBox*>& textWidgets, MyGUI::Widget* highlight,
        bool highlightFollowsTooltip)
    {
        StaticControllerEntry entry;
        entry.mTooltipWidget = tooltipWidget;
        entry.mHighlight = highlight;
        entry.mHighlightFollowsTooltip = highlightFollowsTooltip;
        entry.mTextWidgets.assign(textWidgets.begin(), textWidgets.end());
        mStaticControllerEntries.push_back(std::move(entry));
    }

    void StatsWindow::addControllerItem(bool rightPane, MyGUI::Widget* tooltipWidget,
        const std::vector<MyGUI::TextBox*>& textWidgets, MyGUI::Widget* highlight, bool highlightFollowsTooltip,
        MyGUI::Widget* groupHeader)
    {
        ControllerItem item;
        item.mTooltipWidget = tooltipWidget;
        item.mHighlight = highlight;
        item.mHighlightFollowsTooltip = highlight == nullptr ? true : highlightFollowsTooltip;
        item.mGroupHeader = groupHeader;
        item.mRightPane = rightPane;
        item.mTextWidgets = textWidgets;

        const size_t index = mControllerItems.size();
        mControllerItems.push_back(item);
        (rightPane ? mControllerRightItems : mControllerLeftItems).push_back(index);

        for (MyGUI::TextBox* widget : item.mTextWidgets)
        {
            if (widget == nullptr)
                continue;
            if (mControllerBaseStates.find(widget) == mControllerBaseStates.end())
                mControllerBaseStates.emplace(widget, "normal");
        }

        if (item.mHighlight == nullptr && useControllerSelectionHighlight() && item.mTooltipWidget != nullptr)
        {
            if (MyGUI::Widget* parent = item.mTooltipWidget->getParent())
            {
                item.mHighlight = parent->createWidget<MyGUI::Widget>(
                    getControllerHighlightSkin(), item.mTooltipWidget->getCoord(), MyGUI::Align::Default);
                item.mHighlight->setNeedMouseFocus(false);
                item.mHighlight->setDepth(1);
                item.mHighlight->setVisible(false);
                item.mHighlightFollowsTooltip = true;
                item.mOwnsHighlight = true;
                mControllerItems[index].mHighlight = item.mHighlight;
                mControllerItems[index].mHighlightFollowsTooltip = item.mHighlightFollowsTooltip;
                mControllerItems[index].mOwnsHighlight = item.mOwnsHighlight;
            }
        }

        if (item.mTooltipWidget != nullptr)
            item.mTooltipWidget->setNeedMouseFocus(true);
    }

    void StatsWindow::addControllerItem(bool rightPane, MyGUI::Widget* tooltipWidget,
        const std::initializer_list<MyGUI::TextBox*>& textWidgets, MyGUI::Widget* highlight,
        bool highlightFollowsTooltip, MyGUI::Widget* groupHeader)
    {
        ControllerItem item;
        item.mTooltipWidget = tooltipWidget;
        item.mHighlight = highlight;
        item.mHighlightFollowsTooltip = highlight == nullptr ? true : highlightFollowsTooltip;
        item.mGroupHeader = groupHeader;
        item.mRightPane = rightPane;
        item.mTextWidgets.assign(textWidgets.begin(), textWidgets.end());

        const size_t index = mControllerItems.size();
        mControllerItems.push_back(item);
        (rightPane ? mControllerRightItems : mControllerLeftItems).push_back(index);

        for (MyGUI::TextBox* widget : item.mTextWidgets)
        {
            if (widget == nullptr)
                continue;
            if (mControllerBaseStates.find(widget) == mControllerBaseStates.end())
                mControllerBaseStates.emplace(widget, "normal");
        }

        if (item.mHighlight == nullptr && useControllerSelectionHighlight() && item.mTooltipWidget != nullptr)
        {
            if (MyGUI::Widget* parent = item.mTooltipWidget->getParent())
            {
                item.mHighlight = parent->createWidget<MyGUI::Widget>(
                    getControllerHighlightSkin(), item.mTooltipWidget->getCoord(), MyGUI::Align::Default);
                item.mHighlight->setNeedMouseFocus(false);
                item.mHighlight->setDepth(1);
                item.mHighlight->setVisible(false);
                item.mHighlightFollowsTooltip = true;
                item.mOwnsHighlight = true;
                mControllerItems[index].mHighlight = item.mHighlight;
                mControllerItems[index].mHighlightFollowsTooltip = item.mHighlightFollowsTooltip;
                mControllerItems[index].mOwnsHighlight = item.mOwnsHighlight;
            }
        }

        if (item.mTooltipWidget != nullptr)
            item.mTooltipWidget->setNeedMouseFocus(true);
    }

    void StatsWindow::sortControllerPaneItemsByVisualTop(std::vector<size_t>& items)
    {
        const auto getScrollIndependentTop = [](MyGUI::Widget* widget) -> int {
            if (widget == nullptr)
                return 0;

            int top = widget->getAbsoluteCoord().top;
            for (MyGUI::Widget* current = widget; current != nullptr; current = current->getParent())
            {
                if (MyGUI::ScrollView* scroll = current->castType<MyGUI::ScrollView>(false))
                    top -= scroll->getViewOffset().top;
            }
            return top;
        };

        std::stable_sort(items.begin(), items.end(), [this, &getScrollIndependentTop](size_t lhs, size_t rhs) {
            const ControllerItem& leftItem = mControllerItems[lhs];
            const ControllerItem& rightItem = mControllerItems[rhs];

            MyGUI::Widget* leftTooltip = leftItem.mTooltipWidget;
            MyGUI::Widget* rightTooltip = rightItem.mTooltipWidget;
            if (leftTooltip == nullptr || rightTooltip == nullptr)
                return leftTooltip != nullptr;

            const int leftTop = getScrollIndependentTop(leftTooltip);
            const int rightTop = getScrollIndependentTop(rightTooltip);
            if (leftTop != rightTop)
                return leftTop < rightTop;

            const MyGUI::IntCoord leftCoord = leftTooltip->getAbsoluteCoord();
            const MyGUI::IntCoord rightCoord = rightTooltip->getAbsoluteCoord();
            if (leftCoord.left != rightCoord.left)
                return leftCoord.left < rightCoord.left;
            return lhs < rhs;
        });
    }

    void StatsWindow::setControllerWidgetBaseState(MyGUI::TextBox* widget, std::string_view state)
    {
        if (widget == nullptr)
            return;

        auto it = mControllerBaseStates.find(widget);
        if (it != mControllerBaseStates.end())
            it->second = std::string(state);
        else
            mControllerBaseStates.emplace(widget, std::string(state));

        if (useControllerSelectionHighlight() && isControllerWidgetFocused(widget))
            widget->_setWidgetState("highlighted");
    }

    MyGUI::IntCoord StatsWindow::getFixedWindowCoord(const MyGUI::IntSize& viewSize) const
    {
        const float scale = 0.85f;
        float width = viewSize.width * scale;
        float height = width * 10.f / 16.f;
        const float maxHeight = viewSize.height * scale;
        if (height > maxHeight)
        {
            height = maxHeight;
            width = height * 16.f / 10.f;
        }

        const int w = static_cast<int>(width);
        const int h = static_cast<int>(height);
        const int x = (viewSize.width - w) / 2;
        const int y = (viewSize.height - h) / 2;
        return { x, y, w, h };
    }

    MyGUI::Widget* StatsWindow::getControllerFocusTooltipWidget() const
    {
        if (!mActiveControllerWindow || mControllerItems.empty())
            return nullptr;
        if (mControllerFocus >= mControllerItems.size())
            return nullptr;
        return mControllerItems[mControllerFocus].mTooltipWidget;
    }

    void StatsWindow::updateControllerFocus(size_t prevFocus, size_t newFocus)
    {
        MWBase::WindowManager* winMgr = MWBase::Environment::get().getWindowManager();

        if (prevFocus < mControllerItems.size())
        {
            for (MyGUI::TextBox* widget : mControllerItems[prevFocus].mTextWidgets)
            {
                if (widget == nullptr)
                    continue;
                const auto it = mControllerBaseStates.find(widget);
                widget->_setWidgetState(it != mControllerBaseStates.end() ? it->second : "normal");
            }

            if (MyGUI::Widget* highlight = mControllerItems[prevFocus].mHighlight)
                highlight->setVisible(false);
        }

        if (!mActiveControllerWindow || newFocus >= mControllerItems.size())
            return;

        const ControllerItem& item = mControllerItems[newFocus];

        if (useControllerSelectionHighlight())
        {
            for (MyGUI::TextBox* widget : item.mTextWidgets)
            {
                if (widget != nullptr)
                    widget->_setWidgetState("highlighted");
            }

            if (item.mHighlight != nullptr)
            {
                if (item.mHighlightFollowsTooltip && item.mTooltipWidget != nullptr)
                    item.mHighlight->setCoord(item.mTooltipWidget->getCoord());
                item.mHighlight->setVisible(true);
            }
        }

        if (item.mRightPane && item.mTooltipWidget != nullptr)
            scrollSkillViewToWidget(item.mTooltipWidget, item.mGroupHeader);
        else if (!item.mRightPane && item.mTooltipWidget != nullptr)
            scrollLeftCustomViewToWidget(item.mTooltipWidget, item.mGroupHeader);

        winMgr->restoreControllerTooltips();
    }

    bool StatsWindow::isControllerWidgetFocused(MyGUI::TextBox* widget) const
    {
        if (widget == nullptr || mControllerItems.empty())
            return false;
        if (mControllerFocus >= mControllerItems.size())
            return false;
        const ControllerItem& item = mControllerItems[mControllerFocus];
        return std::find(item.mTextWidgets.begin(), item.mTextWidgets.end(), widget) != item.mTextWidgets.end();
    }

    void StatsWindow::scrollSkillViewToWidget(MyGUI::Widget* widget, MyGUI::Widget* headerWidget)
    {
        if (widget == nullptr || mSkillView == nullptr)
            return;

        const MyGUI::IntCoord itemCoord = widget->getAbsoluteCoord();
        const MyGUI::IntCoord viewCoord = mSkillView->getAbsoluteCoord();
        const MyGUI::IntCoord headerCoord = headerWidget ? headerWidget->getAbsoluteCoord() : itemCoord;

        const bool itemAboveView = itemCoord.top < viewCoord.top;
        const bool itemBelowView = itemCoord.top + itemCoord.height > viewCoord.top + viewCoord.height;

        int newOffset = mSkillView->getViewOffset().top;
        if (itemAboveView && headerWidget != nullptr && headerCoord.top < viewCoord.top)
        {
            newOffset += viewCoord.top - headerCoord.top;
        }
        else if (itemAboveView)
        {
            newOffset += viewCoord.top - itemCoord.top;
        }
        else if (itemBelowView)
        {
            newOffset -= (itemCoord.top + itemCoord.height) - (viewCoord.top + viewCoord.height);
        }
        else
            return;

        const int minOffset = std::min(0, mSkillView->getHeight() - mSkillView->getCanvasSize().height);
        newOffset = std::clamp(newOffset, minOffset, 0);
        mSkillView->setViewOffset(MyGUI::IntPoint(0, newOffset));
    }

    void StatsWindow::scrollLeftCustomViewToWidget(MyGUI::Widget* widget, MyGUI::Widget* headerWidget)
    {
        if (widget == nullptr || mLeftCustomScroll == nullptr || mLeftCustomContent == nullptr)
            return;

        const auto getCoordInContent = [this](MyGUI::Widget* target, MyGUI::IntCoord& out) {
            if (target == nullptr)
                return false;

            MyGUI::Widget* current = target;
            int left = 0;
            int top = 0;
            while (current != nullptr && current != mLeftCustomContent)
            {
                const MyGUI::IntCoord coord = current->getCoord();
                left += coord.left;
                top += coord.top;
                current = current->getParent();
            }

            if (current != mLeftCustomContent)
                return false;

            const MyGUI::IntCoord targetCoord = target->getCoord();
            out = MyGUI::IntCoord(left, top, targetCoord.width, targetCoord.height);
            return true;
        };

        MyGUI::IntCoord itemCoord;
        if (!getCoordInContent(widget, itemCoord))
            return;
        if (!mLeftCustomHasMeaningfulOverflow)
        {
            mLeftCustomScroll->setViewOffset(MyGUI::IntPoint(0, 0));
            updateLeftCustomMouseFocus();
            return;
        }

        bool insideAttributeView = false;
        for (MyGUI::Widget* current = widget; current != nullptr; current = current->getParent())
        {
            if (current == mAttributeView)
            {
                insideAttributeView = true;
                break;
            }
        }

        MyGUI::IntCoord anchorCoord = itemCoord;
        if (!insideAttributeView)
        {
            MyGUI::IntCoord headerCoord;
            if (getCoordInContent(headerWidget, headerCoord))
                anchorCoord = headerCoord;
        }

        const int viewTop = -mLeftCustomScroll->getViewOffset().top;
        const int viewBottom = viewTop + mLeftCustomScroll->getHeight();
        const bool itemAboveView = itemCoord.top < viewTop;
        const bool itemBelowView = itemCoord.top + itemCoord.height > viewBottom;
        const int lineHeight = getStatsLineHeight();
        const bool attributeFitsWithHeader = itemCoord.top + itemCoord.height <= mLeftCustomScroll->getHeight();
        const bool firstAttributeRow = insideAttributeView && itemCoord.top <= lineHeight;
        const bool attributeHeaderAboveView = firstAttributeRow && viewTop > 0 && attributeFitsWithHeader;
        if (!itemAboveView && !itemBelowView && !attributeHeaderAboveView)
            return;

        int newOffset = mLeftCustomScroll->getViewOffset().top;
        if (attributeHeaderAboveView)
            newOffset = 0;
        else if (itemAboveView)
            newOffset = -anchorCoord.top;
        else
            newOffset -= (itemCoord.top + itemCoord.height) - viewBottom;

        const int minOffset = std::min(0, mLeftCustomScroll->getHeight() - mLeftCustomScroll->getCanvasSize().height);
        newOffset = std::clamp(newOffset, minOffset, 0);
        mLeftCustomScroll->setViewOffset(MyGUI::IntPoint(0, newOffset));
        updateLeftCustomMouseFocus();
    }

    bool StatsWindow::isInsideLeftCustomScrollContent(MyGUI::Widget* widget) const
    {
        if (widget == nullptr || mLeftCustomContent == nullptr)
            return false;

        for (MyGUI::Widget* current = widget; current != nullptr; current = current->getParent())
        {
            if (current == mLeftCustomContent)
                return true;
        }

        return false;
    }

    bool StatsWindow::isVisibleInLeftCustomScroll(MyGUI::Widget* widget) const
    {
        if (widget == nullptr || mLeftCustomScroll == nullptr || !isInsideLeftCustomScrollContent(widget))
            return true;

        const MyGUI::IntCoord itemCoord = widget->getAbsoluteCoord();
        const MyGUI::IntCoord viewCoord = mLeftCustomScroll->getAbsoluteCoord();
        const bool overlapsVertically
            = itemCoord.top < viewCoord.top + viewCoord.height && itemCoord.top + itemCoord.height > viewCoord.top;
        const bool overlapsHorizontally
            = itemCoord.left < viewCoord.left + viewCoord.width && itemCoord.left + itemCoord.width > viewCoord.left;
        return overlapsVertically && overlapsHorizontally;
    }

    void StatsWindow::updateLeftCustomMouseFocus()
    {
        const auto updateWidget = [this](MyGUI::Widget* widget) {
            if (widget == nullptr || !isInsideLeftCustomScrollContent(widget) || !widget->isUserString("ToolTipType"))
                return;
            widget->setNeedMouseFocus(isVisibleInLeftCustomScroll(widget));
        };

        for (const AttributeControllerEntry& entry : mAttributeControllerEntries)
            updateWidget(entry.mTooltipWidget);

        for (const InjectedAttributeRow& row : mInjectedAttributeRows)
        {
            updateWidget(row.mNameWidget);
            updateWidget(row.mValueWidget);
        }

        for (MyGUI::Widget* widget : mLeftCustomWidgets)
            updateWidget(widget);
    }

    size_t StatsWindow::findClosestControllerItem(bool rightPane, MyGUI::Widget* widget) const
    {
        const std::vector<size_t>& list = rightPane ? mControllerRightItems : mControllerLeftItems;
        if (list.empty() || widget == nullptr)
            return mControllerFocus;

        const int targetTop = widget->getAbsoluteCoord().top;
        size_t bestIndex = list.front();
        int bestDistance = std::numeric_limits<int>::max();

        for (size_t index : list)
        {
            const ControllerItem& item = mControllerItems[index];
            if (item.mTooltipWidget == nullptr)
                continue;

            const int itemTop = item.mTooltipWidget->getAbsoluteCoord().top;
            const int distance = std::abs(itemTop - targetTop);
            if (distance < bestDistance)
            {
                bestDistance = distance;
                bestIndex = index;
            }
        }

        return bestIndex;
    }

    void StatsWindow::setControllerFocus(size_t newFocus)
    {
        if (newFocus >= mControllerItems.size())
            return;

        const size_t prevFocus = mControllerFocus;
        mControllerFocus = newFocus;
        updateControllerFocus(prevFocus, mControllerFocus);
        if (mControllerItems[mControllerFocus].mRightPane)
            mLastRightFocus = mControllerFocus;
        else
            mLastLeftFocus = mControllerFocus;
    }
}
