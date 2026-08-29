#ifndef MWGUI_STATS_WINDOW_H
#define MWGUI_STATS_WINDOW_H

#include "../mwbase/luamanager.hpp"
#include "statswatcher.hpp"
#include "windowpinnablebase.hpp"
#include <components/esm/attr.hpp>
#include <components/esm/refid.hpp>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace MWGui
{
    class StatsWindow : public WindowPinnableBase, public NoDrop, public StatsListener
    {
    public:
        typedef std::map<ESM::RefId, int> FactionList;

        /// It would be nice to measure these, but for now they're hardcoded.
        static int getIdealHeight() { return 750; }
        static int getIdealWidth() { return 600; }

        StatsWindow(DragAndDrop* drag);

        /// automatically updates all the data in the stats window, but only if it has changed.
        void onFrame(float dt) override;

        void setBar(const std::string& name, const std::string& tname, int val, int max);
        void setPlayerName(const std::string& playerName);

        /// Set value for the given ID.
        void setAttribute(ESM::RefId id, const MWMechanics::AttributeValue& value) override;
        void setValue(std::string_view id, const MWMechanics::DynamicStat<float>& value) override;
        void setValue(std::string_view id, const std::string& value) override;
        void setValue(std::string_view id, int value) override;
        void setValue(ESM::RefId id, const MWMechanics::SkillValue& value) override;
        void configureSkills(const std::vector<ESM::RefId>& major, const std::vector<ESM::RefId>& minor) override;

        void setReputation(int reputation)
        {
            if (reputation != mReputation)
                mChanged = true;
            this->mReputation = reputation;
        }
        void setBounty(int bounty)
        {
            if (bounty != mBounty)
                mChanged = true;
            this->mBounty = bounty;
        }
        void updateSkillArea();

        void onOpen() override;

        std::string_view getWindowIdForLua() const override { return "Stats"; }
        MyGUI::Widget* getControllerFocusTooltipWidget() const;
        ControllerButtons* getControllerButtons() override;

    protected:
        bool onControllerButtonEvent(const SDL_ControllerButtonEvent& arg) override;
        void setActiveControllerWindow(bool active) override;

    private:
        struct CustomSectionLine;
        struct ControllerItem
        {
            MyGUI::Widget* mTooltipWidget = nullptr;
            MyGUI::Widget* mHighlight = nullptr;
            bool mHighlightFollowsTooltip = true;
            bool mOwnsHighlight = false;
            MyGUI::Widget* mGroupHeader = nullptr;
            std::vector<MyGUI::TextBox*> mTextWidgets;
            bool mRightPane = false;
        };

        struct AttributeControllerEntry
        {
            MyGUI::Widget* mTooltipWidget = nullptr;
            MyGUI::TextBox* mNameWidget = nullptr;
            MyGUI::TextBox* mValueWidget = nullptr;
        };

        struct InjectedAttributeRow
        {
            MyGUI::TextBox* mNameWidget = nullptr;
            MyGUI::TextBox* mValueWidget = nullptr;
            MyGUI::Widget* mHighlight = nullptr;
            int mTop = 0;
            int mIndent = 0;
        };

        struct StaticControllerEntry
        {
            MyGUI::Widget* mTooltipWidget = nullptr;
            MyGUI::Widget* mHighlight = nullptr;
            bool mHighlightFollowsTooltip = true;
            std::vector<MyGUI::TextBox*> mTextWidgets;
        };

        void addSkills(const std::vector<ESM::RefId>& skills, const std::string& titleId,
            const std::string& titleDefault, MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2);
        void addCustomSkills(MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2);
        void addTranslatedCustomSections(MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2, bool top);
        void clearTranslatedVanillaLeftSectionWidgets();
        void injectTranslatedVanillaSectionsInLeftPane();
        void updateLeftCustomSectionsFromLua();
        struct TranslatedSectionHost
        {
            MyGUI::Widget* mParent = nullptr;
            std::vector<MyGUI::Widget*>* mWidgetStore = nullptr;
            bool mRightPane = false;
            int mRowLeft = 0;
            int mRowWidth = 0;
        };
        void attachTranslatedSectionMouseWheel(MyGUI::Widget* widget, bool rightPane);
        MyGUI::TextBox* renderTranslatedSectionHeader(
            std::string_view label, const TranslatedSectionHost& host, int& top);
        void renderTranslatedSectionLine(
            const CustomSectionLine& line, const TranslatedSectionHost& host, int& top, MyGUI::Widget* groupHeader);
        void addSeparator(MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2);
        MyGUI::Widget* addGroup(std::string_view label, MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2);
        std::pair<MyGUI::TextBox*, MyGUI::TextBox*> addValueItem(std::string_view text, const std::string& value,
            const std::string& state, MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2,
            MyGUI::Widget* groupHeader = nullptr);
        MyGUI::Widget* addItem(const std::string& text, MyGUI::IntCoord& coord1, MyGUI::IntCoord& coord2,
            MyGUI::Widget* groupHeader = nullptr);

        void updateCustomSkillsFromLua(bool force = false);

        void setFactions(const FactionList& factions);
        void setExpelled(const std::set<ESM::RefId>& expelled);
        void setBirthSign(const ESM::RefId& signId);

        void onWindowResize(MyGUI::Window* window);
        void onMouseWheel(MyGUI::Widget* sender, int rel);
        void onLeftCustomMouseWheel(MyGUI::Widget* sender, int rel);
        void resetControllerItems();
        void addStaticControllerEntry(MyGUI::Widget* tooltipWidget,
            const std::initializer_list<MyGUI::TextBox*>& textWidgets, MyGUI::Widget* highlight = nullptr,
            bool highlightFollowsTooltip = true);
        void addControllerItem(bool rightPane, MyGUI::Widget* tooltipWidget,
            const std::initializer_list<MyGUI::TextBox*>& textWidgets, MyGUI::Widget* highlight = nullptr,
            bool highlightFollowsTooltip = true, MyGUI::Widget* groupHeader = nullptr);
        void addControllerItem(bool rightPane, MyGUI::Widget* tooltipWidget,
            const std::vector<MyGUI::TextBox*>& textWidgets, MyGUI::Widget* highlight = nullptr,
            bool highlightFollowsTooltip = true, MyGUI::Widget* groupHeader = nullptr);
        void sortControllerPaneItemsByVisualTop(std::vector<size_t>& items);
        void setControllerWidgetBaseState(MyGUI::TextBox* widget, std::string_view state);
        void updateControllerFocus(size_t prevFocus, size_t newFocus);
        bool isControllerWidgetFocused(MyGUI::TextBox* widget) const;
        int getStatsLineHeight() const;
        int getPreferredAttributeValueColumnWidth() const;
        int getMinLeftPaneWidthForAttributeLabels() const;
        void scrollSkillViewToWidget(MyGUI::Widget* widget, MyGUI::Widget* headerWidget);
        void scrollLeftCustomViewToWidget(MyGUI::Widget* widget, MyGUI::Widget* headerWidget);
        bool isInsideLeftCustomScrollContent(MyGUI::Widget* widget) const;
        bool isVisibleInLeftCustomScroll(MyGUI::Widget* widget) const;
        void updateLeftCustomMouseFocus();
        size_t findClosestControllerItem(bool rightPane, MyGUI::Widget* widget) const;
        void setControllerFocus(size_t newFocus);
        void updateStaticHighlights();
        void resetLeftPaneLayout();
        MyGUI::Widget* mLeftPane;
        MyGUI::Widget* mRightPane;
        MyGUI::Widget* mLeftHealthBox = nullptr;
        MyGUI::Widget* mLeftLevelBox = nullptr;
        MyGUI::Widget* mLeftAttributesBox = nullptr;
        MyGUI::Widget* mAttributeView = nullptr;
        MyGUI::TextBox* mAttributesHeader = nullptr;
        MyGUI::Widget* mLeftProgressBox = nullptr;
        MyGUI::Widget* mLeftCustomBox = nullptr;
        MyGUI::ScrollView* mLeftCustomScroll = nullptr;
        MyGUI::Widget* mLeftCustomContent = nullptr;
        bool mLeftCustomHasMeaningfulOverflow = false;

        MyGUI::ScrollView* mSkillView;

        enum class CustomSectionPane
        {
            Left,
            Right,
        };

        enum class CustomSectionPlacement
        {
            Top,
            Middle,
            Bottom,
        };

        struct CustomSectionLine
        {
            std::string mSourceId;
            std::string mName;
            std::string mValue;
            std::string mDescription;
            std::string mTooltipTitle;
            std::string mTooltipSubtitle;
            std::string mLabelColor;
            std::string mIconPath;
            std::string mIconBackgroundPath;
            std::string mIconColor;
            std::string mIconBackgroundColor;
            std::string mProgressBarSkin;
            std::string mProgressBarColor;
            std::string mProgressBarTexture;
            float mProgressBarOverlay = -1.f;
            float mProgressBarOverlayAlpha = -1.f;
            struct ProgressBarArrow
            {
                std::string mTexture;
                std::string mColor;
                float mAlpha = 1.f;
                float mSizeX = 0.f;
                float mSizeY = 0.f;
                float mPositionX = 0.f;
                float mPositionY = 0.f;
                float mAnchorX = 0.f;
                float mAnchorY = 0.f;
            };
            ProgressBarArrow mProgressBarArrow;
            std::vector<float> mProgressBarMarkers;
            struct ProgressBarBottomOverlay
            {
                float mWidth = 0.f;
                float mHeight = 0.f;
                float mPositionX = 0.f;
                float mAnchorX = 0.f;
                std::string mColor;
                std::string mTexture;
                float mAlpha = 1.f;
            };
            std::vector<ProgressBarBottomOverlay> mProgressBarBottomOverlays;
            std::vector<MWBase::LuaManager::CustomSkillForStatsWindow::TooltipProgressBar> mTooltipProgressBars;
            int mIndent = 0;
            int mBase = 0;
            int mModified = 0;
            float mProgress = 0.f;
            int mMaxLevel = -1;
            bool mShowProgress = false;
            bool mIsBirthSign = false;
            int mOrder = 0;
        };
        struct CustomSection
        {
            std::string mKey;
            std::string mId;
            std::string mHeader;
            CustomSectionPane mPane = CustomSectionPane::Right;
            CustomSectionPlacement mPlacement = CustomSectionPlacement::Bottom;
            int mOrder = 0;
            std::vector<CustomSectionLine> mLines;
        };
        std::vector<CustomSection> mCustomSections;
        struct VanillaLineOverride
        {
            struct TooltipProgressBar
            {
                float mValue = 0.f;
                float mMaxValue = 0.f;
                std::string mLabel;
            };

            std::string mDescription;
            std::string mLabelColor;
            std::vector<TooltipProgressBar> mTooltipProgressBars;
        };
        std::unordered_map<std::string, VanillaLineOverride> mTranslatedVanillaLineOverrides;
        struct BridgeStatsModel
        {
            std::vector<CustomSection> mSections;
            std::vector<MWBase::LuaManager::CustomSkillForStatsWindow> mStandaloneSkills;
            std::unordered_map<std::string, VanillaLineOverride> mVanillaOverrides;
            bool mUseStandaloneSkillSubsections = false;
            bool mUseExtendedAttributesContainer = false;
            bool mMoveFactionsAndReputationLeft = false;
            bool mSuppressNativeBounty = false;
            bool mShowFactionRepInTooltip = false;
        };
        BridgeStatsModel buildBridgeStatsModel(std::vector<MWBase::LuaManager::CustomSkillForStatsWindow> raw) const;
        void clearStructuredStatsTooltip(MyGUI::Widget* widget) const;
        void configureStructuredStatsTooltip(MyGUI::Widget* widget, std::string_view layout, std::string_view title,
            std::string_view subtitle, std::string_view description, std::string_view iconPath = {},
            std::string_view iconBackgroundPath = {}, std::string_view iconColor = {},
            std::string_view iconBackgroundColor = {}) const;
        void setStructuredStatsTooltipProgressBars(
            MyGUI::Widget* widget, const std::vector<VanillaLineOverride::TooltipProgressBar>& bars) const;
        std::string getSkillAttributeTooltipText(std::string_view attributeId) const;
        void configureCustomSkillTooltipWidget(
            MyGUI::Widget* widget, const MWBase::LuaManager::CustomSkillForStatsWindow& skill) const;

        std::vector<ESM::RefId> mMajorSkills, mMinorSkills, mMiscSkills;
        std::map<ESM::RefId, MWMechanics::SkillValue> mSkillValues;
        std::map<ESM::RefId, MyGUI::TextBox*> mAttributeWidgets;
        std::map<ESM::RefId, std::pair<MyGUI::TextBox*, MyGUI::TextBox*>> mSkillWidgetMap;
        std::map<std::string, std::pair<MyGUI::TextBox*, MyGUI::TextBox*>> mCustomSkillWidgetMap;
        std::map<std::string, MyGUI::Widget*> mFactionWidgetMap;
        FactionList mFactions; ///< Stores a list of factions and the current rank
        ESM::RefId mBirthSignId;
        int mReputation, mBounty;
        std::vector<MyGUI::Widget*> mSkillWidgets; //< Skills and other information
        std::vector<MyGUI::Widget*> mLeftCustomWidgets;
        std::vector<MyGUI::Widget*> mLeftVanillaSectionWidgets;
        std::vector<InjectedAttributeRow> mInjectedAttributeRows;
        bool mHasLeftVanillaBaseCoords = false;
        MyGUI::IntCoord mLeftVanillaBaseHealthCoord;
        MyGUI::IntCoord mLeftVanillaBaseLevelCoord;
        MyGUI::IntCoord mLeftVanillaBaseAttributesCoord;
        MyGUI::IntCoord mLeftVanillaBaseAttributeViewCoord;
        bool mHasAppliedLeftCustomLayout = false;
        std::set<ESM::RefId> mExpelled;

        bool mChanged;
        bool mCustomSkillsUseSubsections = false;
        bool mUseExtendedAttributesContainer = false;
        bool mMoveFactionsAndReputationLeft = false;
        bool mSuppressNativeBounty = false;
        bool mShowFactionRepInTooltip = false;
        std::string mTranslatedCustomRowsSignature;
        bool mHasSeenCustomSkillsRevision = false;
        std::uint64_t mLastCustomSkillsRevision = 0;
        const int mMinFullWidth;
        size_t mControllerFocus = 0;
        std::vector<ControllerItem> mControllerItems;
        std::vector<size_t> mControllerLeftItems;
        std::vector<size_t> mControllerRightItems;
        size_t mLastLeftFocus = 0;
        size_t mLastRightFocus = 0;
        std::unordered_map<MyGUI::TextBox*, std::string> mControllerBaseStates;
        std::vector<AttributeControllerEntry> mAttributeControllerEntries;
        std::vector<StaticControllerEntry> mStaticControllerEntries;
        bool mPendingControllerFocusRefresh = false;
        MyGUI::Widget* mLevelHighlight = nullptr;
        MyGUI::Widget* mRaceHighlight = nullptr;
        MyGUI::Widget* mClassHighlight = nullptr;
        MyGUI::Widget* mNameHighlight = nullptr;
        MyGUI::Widget* mLevelRow = nullptr;
        MyGUI::Widget* mRaceRow = nullptr;
        MyGUI::Widget* mClassRow = nullptr;
        MyGUI::Widget* mNameRow = nullptr;
        int mLevelRowDefaultTop = 0;
        int mRaceRowDefaultTop = 0;
        int mClassRowDefaultTop = 0;
        MyGUI::IntSize mLastSkillViewSize = MyGUI::IntSize(0, 0);
        MyGUI::IntCoord mLeftHealthDefaultCoord;
        MyGUI::IntCoord mLeftLevelDefaultCoord;
        MyGUI::IntCoord mLeftAttributesDefaultCoord;
        MyGUI::IntCoord mAttributeViewDefaultCoord;

    protected:
        void onPinToggled() override;
        void onTitleDoubleClicked() override;
        void resetFixedWindowGeometry();
        MyGUI::IntCoord getFixedWindowCoord(const MyGUI::IntSize& viewSize) const;
    };
}
#endif
