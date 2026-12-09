/**
@copyright Evgeny Sidorov 2021

This software is dual-licensed. Choose the appropriate license for your project.

1. The GNU GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-GPLv3.md](LICENSE-GPLv3.md) or copy at https://www.gnu.org/licenses/gpl-3.0.txt)
    
2. The GNU LESSER GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-LGPLv3.md](LICENSE-LGPLv3.md) or copy at https://www.gnu.org/licenses/lgpl-3.0.txt).

You may select, at your option, one of the above-listed licenses.

*/

/****************************************************************************/

/** @file uise/desktop/flyweightlistview.hpp
*
*  Defines FlyWeightListView.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_FLYWEIGHTLISTVIEW_HPP
#define UISE_DESKTOP_FLYWEIGHTLISTVIEW_HPP

#include <vector>
#include <memory>
#include <functional>
#include <optional>

#include <QFrame>

#include <uise/desktop/uisedesktop.hpp>
#include <uise/desktop/utils/enums.hpp>

class QScrollBar;

UISE_DESKTOP_NAMESPACE_BEGIN

class JumpEdge;

namespace detail
{
    template <typename ItemT, typename OrderComparer, typename IdComparer>
    class FlyweightListView_p;
}

struct ComparerWithOrder
{
    ComparerWithOrder(Order order=Order::ASC) : order(order)
    {}

    template <typename T1, typename T2>
    bool operator()(const T1& l, const T2& r) const
    {
        if (order==Order::ASC)
        {
            return std::less<>{}(l,r);
        }
        if (order==Order::DESC)
        {
            return std::less<>{}(r,l);
        }

        return false;
    }

    Order order;
};

enum class FlyweightListViewAlignment
{
    Center,
    Begin,
    End
};

/**
 * @brief Flyweight list of widgets.
 *
 *  Flyweight list view is intended for use with large number of list elements. The view loads and presents only a limited subset of items at a moment.
 *  Thus, it consumes less memory and provides better performance compared to using ordinary Qt layouts.
 *  The list can handle any types of widges and does not require connection to a Qt model in contrast with Qt Model-View-Controller and Graphics View frameworks.
 *
 *  @note Widget items must be centered in layout.
 */
template <typename ItemT, typename OrderComparer=ComparerWithOrder, typename IdComparer=ComparerWithOrder>
class FlyweightListView : public QFrame
{
    public:

        inline static size_t PrefetchItemWindowHint=20;
        inline static double PrefetchScreensCountHint=2.0;
        inline static double PrefetchThresholdRatio=0.75;
        inline static double MaxHiddenRatio=5;
        inline static size_t DefaultPageStep=10;

        inline static size_t DefaultJumpEdgeXOffset=10;
        inline static size_t DefaultJumpEdgeYOffset=10;
        inline static size_t DefaultJumpInvisibleItemCount=3;

        inline static int DefaultSmoothFollowDurationMs=250;
        inline static double SmoothFollowMinSpeed=0.1; // px per ms

        using RequestItemsCb=std::function<void (const ItemT*,size_t,Direction)>;
        using ItemRangeCb=std::function<void (const ItemT*,const ItemT*)>;
        using RequestJumpCb=std::function<void (bool,Qt::KeyboardModifiers)>;

        using InsertItemCb=std::function<void (ItemT*)>;
        using RemoveItemCb=std::function<void (typename ItemT::WidgetType*)>;

        using ScrollCb=std::function<void ()>;

        //! Returns true when the JumpEdge click was fully handled by the interceptor, in which
        //! case the built-in jump to the edge is skipped.
        using JumpEdgeClickInterceptor=std::function<bool ()>;

        using EachItemHandler=std::function<bool (const ItemT*)>;

        /**
         * @brief Constructor.
         * @param parent Parent widget.
         * @param prefetchItemWindowHint Hint for number of items above/before the viewport to prefetch in advance. See also setPrefetchItemWindowHint().
         */
        explicit FlyweightListView(QWidget* parent, size_t prefetchItemWindowHint=PrefetchItemWindowHint, OrderComparer orderComparer={}, IdComparer idComparer={});

        /**
         * @brief Default constructor.
         * @param prefetchItemWindowHint Hint for number of items above/before the viewport to prefetch in advance. See also setPrefetchItemWindowHint().
         */
        explicit FlyweightListView(size_t prefetchItemWindow=PrefetchItemWindowHint, OrderComparer orderComparer={}, IdComparer idComparer={});

        explicit FlyweightListView(QWidget* parent, OrderComparer orderComparer, IdComparer idComparer={}, size_t prefetchItemWindowHint=PrefetchItemWindowHint)
            : FlyweightListView(parent,prefetchItemWindowHint,std::move(orderComparer),std::move(idComparer))
        {}

        //! Destructor.
        ~FlyweightListView();

        FlyweightListView(const FlyweightListView&)=delete;
        FlyweightListView(FlyweightListView&&)=delete;
        FlyweightListView& operator=(const FlyweightListView&)=delete;
        FlyweightListView& operator=(FlyweightListView&&)=delete;

        /**
         * @brief Insert an item into the list.
         * @param item Item to insert.
         *
         * This method must be called within beginUpdate() and endUpdate() section.
         * Inserted item will be auto sorted.
         */
        void insertItem(const ItemT& item, bool adjustMinMax=true);

        /**
         * @brief Insert items into the list.
         * @param item Items to insert.
         * @param autoUpdate The list it auto updated when items are inserted.
         *
         * Inserted items will be auto sorted.
         */
        void insertItems(const std::vector<ItemT>& items, bool autoUpdate=true);

        void reorderItem(const ItemT& item, bool adjustMinMax=true);

        void reorderItem(const typename ItemT::IdType& id, bool adjustMinMax=true)
        {
            const auto* itm=item(id);
            if (itm!=nullptr)
            {
                reorderItem(*itm, adjustMinMax);
            }
        }

        /**
         * @brief Insert continuous set of items into the list.
         * @param item Items to insert.
         * @param autoUpdate The list it auto updated when items are inserted.
         *
         * Items must be pre-sorted before insertion.
         */
        void insertContinuousItems(const std::vector<ItemT>& items, bool autoUpdate=true);

        /**
         * @brief Populate lists with the items.
         * @param items Items to load.
         * @param autoUpdate The list it auto updated when items are loaded.
         *
         * The list is auto cleared before loading the items.
         */
        void loadItems(const std::vector<ItemT>& items, bool autoUpdate=true);

        /**
         * @brief Begin list updating.
         *
         * This method must be called before single item operations such as insertItem() and removeItem().
         */
        void beginUpdate();

        /**
         * @brief End list updating.
         *
         * This method must close section opened with beginUpdate().
         */
        void endUpdate();

        /**
         * @brief Remove single item from the list.
         * @param id Item ID.
         *
         *  This method must be called within beginUpdate() and endUpdate() section.
         */
        void removeItem(const typename ItemT::IdType& id);

        /**
         * @brief Remove multiple items from the list.
         * @param ids IDs of the items to remove.
         */
        void removeItems(const std::vector<typename ItemT::IdType>& ids);

        /**
         * @brief Set hint for number of items above/before the viewport to prefetch in advance.
         * @param val Value to set.
         *
         * This is a hint for number of items to prefetch. Hint is used as a default value for number of prefetched items.
         * Actual number of prefetched number is calculated dynamically and depends on sizes of item widgets and the view.
         */
        void setPrefetchItemWindowHint(size_t val) noexcept;

        /**
         * @brief Get hint for number of items above/before the viewport to prefetch in advance.
         * @return Hint value.
         *
         * See also setPrefetchItemWindowHint().
         */
        size_t prefetchItemWindowHint() const noexcept;

        /**
         * @brief Get actual number of items above/before the viewport to prefetch in advance.
         * @return Actual value.
         *
         * See also setPrefetchItemWindowHint().
         */
        size_t prefetchItemWindow() const noexcept;

        /**
         * @brief Get number of items in viewport.
         * @return Actual value.
         */
        size_t visibleItemCount() const noexcept;

        /**
         * @brief Get maximum number of hidden items before/after the viewport.
         * @return Actual value.
         */
        size_t maxHiddenItemCount() const noexcept;

        /**
         * @brief Set callback function used to request items for inserting into the view.
         * @param cb Callback function.
         */
        void setRequestItemsCb(RequestItemsCb cb) noexcept;

        /**
         * @brief Set callback function used to report that viewport state was changed.
         * @param cb Callback function.
         */
        void setViewportChangedCb(ItemRangeCb cb) noexcept;

        /**
         * @brief Set callback function invoked when the user scrolled the view (wheel, keyboard or scrollbar)
         * and the content actually moved.
         *
         * Programmatic scrolling and jumps (e.g. scrollToEdge(), scrollToItem(), sticking to an edge
         * after inserting items) do not invoke this callback.
         *
         * @param cb Callback function.
         */
        void setUserScrolledCb(ScrollCb cb) noexcept;

        /**
         * @brief Set callback function used to report that range of items loaded to the view was changed.
         * @param cb Callback function.
         */
        void setItemRangeChangedCb(ItemRangeCb cb) noexcept;

        /**
         * @brief Set callback function used to report that user requested jumping to beginning of the view.
         * @param cb Callback function.
         */
        void setRequestHomeCb(RequestJumpCb cb) noexcept;

        /**
         * @brief Set callback function used to report that user requested jumping to end of the view.
         * @param cb Callback function.
         */
        void setRequestEndCb(RequestJumpCb cb) noexcept;

        /**
         * @brief Set callback function used to notify listener that an item was inserted into the list.
         * @param cb Callback function.
         */
        void setInsertItemCb(InsertItemCb cb) noexcept;

        /**
         * @brief Set callback function used to notify listener that an item was removed from the list.
         * @param cb Callback function.
         */
        void setRemoveItemCb(RemoveItemCb cb) noexcept;

        /**
         * @brief Scroll to an item.
         * @param id Id of the item.
         * @param offset Offest in pixels from the item's edge to scroll to.
         * @return True if item exists in the view, false otherwise.
         */
        bool scrollToItem(const typename ItemT::IdType& id, int offset=0);

        /**
         * @brief Get the scrollToItem() offset that reproduces the item's CURRENT position.
         * @param id Id of the item.
         * @return Offset in pixels, or std::nullopt if the item is not in the view or has no widget.
         *
         * Inverse of scrollToItem(): scrollToItem(id,*itemViewOffset(id)) leaves the item exactly
         * where it is on screen now (negative when the item's own top is below the viewport top,
         * positive when it is scrolled partly above it). Meant for "remember where I was, come
         * back later" navigation. Does not scroll.
         */
        std::optional<int> itemViewOffset(const typename ItemT::IdType& id) const;

        /**
         * @brief Scroll so that one edge of an item aligns with the corresponding edge of the
         * viewport -- the item's own top for Direction::HOME, its own bottom for Direction::END.
         * @param id Id of the item.
         * @param direction Which edge of the item to align.
         * @return True if item exists in the view, false otherwise.
         *
         * Unlike scrollToItem(id,offset), which takes a raw pixel offset, this needs no manual
         * offset arithmetic from the caller -- meant for "go to message beginning/end" style
         * navigation on an item that may be taller than the viewport.
         */
        bool scrollToItemEdge(const typename ItemT::IdType& id, Direction direction);

        /**
         * @brief Check whether an item's own widget is no taller than the viewport.
         * @param id Id of the item.
         * @return True if the item fits entirely within the viewport height (width, if
         * horizontal), false if it is taller or the item does not exist in the view.
         */
        bool itemFitsViewport(const typename ItemT::IdType& id) const;

        /**
         * @brief Scroll only as much as needed to bring an item fully into the viewport.
         * @param id Id of the item.
         * @param centerIfHidden If the item is currently completely outside the viewport,
         * center it instead of aligning it with the nearer edge.
         * @return True if item exists in the view, false otherwise. Never fetches -- the item
         * must already be loaded.
         *
         * If the item is already fully visible, the view does not move. If it is only partially
         * clipped, it is aligned with whichever edge it is clipped against -- the minimal move
         * that makes it fully visible. If it is not visible at all, it is aligned with the
         * nearer edge, or centered when \p centerIfHidden is true (clamped at the list's own
         * scroll range either way, same as scrollToItem()). Meant for "reveal the selected row"
         * style navigation, where scrollToItem()'s unconditional top-alignment would move an
         * already-visible item unnecessarily.
         */
        bool ensureItemVisible(const typename ItemT::IdType& id, bool centerIfHidden=false);

        /**
         * @brief Scroll to beginning or end of the view.
         * @param direction Dericetion to scroll.
         */
        void scrollToEdge(Direction direction);

        /**
         * @brief Check if the view is currently at at the view's edge.
         * @param direction Direction to check.
         * @return True if the view is at the requested edge.
         */
        bool isScrollAtEdge(Direction direction) const noexcept;

        /**
         * @brief Limit how far automatic following of the end may scroll.
         * @param id Id of the limit item.
         *
         * Only affects stickMode()==Direction::END. While a limit is set, the automatic
         * "stick to the end" scroll (item insertion/resizing while the view is at the end)
         * never scrolls the limit item's top above the top of the viewport: following stops as
         * soon as the limit item's top reaches the viewport top, and items appended further
         * stay below the viewport without scrolling. A limit item that is already above the
         * viewport top does not limit anything. The limit is dropped by clear().
         */
        void setFollowLimit(const typename ItemT::IdType& id);

        /**
         * @brief Remove the limit set with setFollowLimit().
         */
        void clearFollowLimit();

        /**
         * @brief Get the limit set with setFollowLimit().
         * @return Id of the limit item or std::nullopt if no limit is set.
         */
        std::optional<typename ItemT::IdType> followLimit() const;

        /**
         * @brief Scroll as the automatic sticking would, honouring the limit.
         *
         * Identical to scrollToEdge(stickMode()) when no limit is set or stickMode() is not
         * Direction::END. Use it instead of scrollToEdge() when re-asserting the sticking.
         * Does nothing while a smooth following animation is running, see isSmoothFollowActive().
         */
        void followStickEdge();

        /**
         * @brief Check if the view is at the edge it sticks to, or pinned at the follow limit.
         * @return True if automatic following has nothing more to scroll, or a smooth following
         *  animation is on its way to the edge (see setSmoothFollowEnabled()).
         */
        bool isFollowingStickEdge() const;

        /**
         * @brief Enable or disable smooth following of appended items.
         * @param enable Enable if true, disable otherwise. Disabled by default.
         *
         * Only affects stickMode()==Direction::END. When enabled, an item appended after the last
         * item while the view is following the end (see isFollowingStickEdge()) is laid out
         * below the viewport and the list is then scrolled up to reveal it with a short
         * animation instead of snapping. Further items appended during the animation add to the
         * remaining distance, so the scrolling continues until the end is reached. The remaining
         * distance is capped at one viewport size, any excess snaps at once.
         *
         * Only appends are animated. Resizing of items or of the view, loading, clearing and
         * jumping stay instant. Any explicit positioning (user scrolling, scrollToItem(),
         * scrollToEdge(), etc.) cancels the animation in place. Disabling the feature finishes a
         * running animation at once.
         */
        void setSmoothFollowEnabled(bool enable);

        /**
         * @brief Check if smooth following of appended items is enabled.
         */
        bool isSmoothFollowEnabled() const noexcept;

        /**
         * @brief Set nominal duration of the smooth following animation.
         * @param milliseconds Duration, the animation decays exponentially with a time constant of a quarter of it.
         */
        void setSmoothFollowDuration(int milliseconds);

        /**
         * @brief Get nominal duration of the smooth following animation.
         */
        int smoothFollowDuration() const noexcept;

        /**
         * @brief Check if a smooth following animation is running now.
         *
         * While it runs isFollowingStickEdge() is true, followStickEdge() does nothing, and
         * jumpToEdge(Direction::END) lets the animation continue to the very end instead of snapping.
         */
        bool isSmoothFollowActive() const noexcept;

        /**
         * @brief Enable or disable horisontal scrolling with the mouse wheel.
         * @param enable Enable id true, disabke otherwise.
         */
        void setWheelHorizontalScrollEnabled(bool enable) noexcept;

        /**
         * @brief Check if horisontal scrolling with the mouse wheel is enabled.
         * @return Treu if enabled, false otherwise.
         */
        bool isWheelHorizontaScrollEnabled() const noexcept;

        /**
         * @brief Clear the view.
         */
        void clear();

        /**
         * @brief Get number of items currently loaded into the view.
         * @return Actual value.
         */
        size_t itemCount() const noexcept;

        /**
         * @brief Check if the view contains an item with certain ID.
         * @param id ID of the item.
         * @return Query result.
         */
        bool hasItem(const typename ItemT::IdType& id) const noexcept;

        /**
         * @brief Find item by ID.
         * @param id ID of the item.
         * @return Found item or nullptr if the view does not contain the item.
         */
        const ItemT* item(const typename ItemT::IdType& id) const noexcept;

        /**
         * @brief Get the first item in the view.
         * @return First item or nullptr if the view is empty.
         */
        const ItemT* firstItem() const noexcept;

        /**
         * @brief Get the last item in the view.
         * @return Last item or nullptr if the view is empty.
         */
        const ItemT* lastItem() const noexcept;

        /**
         * @brief Jump to an edge of the list, fetching beyond the loaded window if needed.
         * @param direction Which edge.
         * @param forceLongJump Ask for a real fetch when the loaded window's own edge is not yet
         *  the true data edge. True (the default) is what the JumpEdge control's own click
         *  handler uses; false leaves the request to the RequestHomeCb/RequestEndCb consumer's
         *  own discretion (the Home/End keys pass false, so only Ctrl+Home/Ctrl+End fetch).
         * @param modifiers Forwarded to the RequestHomeCb/RequestEndCb consumer as-is.
         *
         * This is exactly what clicking the JumpEdge control does -- unlike scrollToEdge(), which
         * is purely visual within whatever is already loaded, this first checks whether the
         * loaded window's own edge IS the true data edge (maxSortValue()/minSortValue()) and only
         * falls back to a fetch through RequestEndCb/RequestHomeCb when it isn't. Exposed so a
         * host can trigger the same behaviour programmatically (e.g. "go to the latest message
         * after sending one") without reimplementing that decision or reaching into internals.
         *
         * While a smooth following animation (see setSmoothFollowEnabled()) is running, a jump to
         * Direction::END that would be a plain local scroll does not snap: the animation carries
         * on to the very end, ignoring the follow limit like scrollToEdge() does. So an item
         * inserted and then jumped to scrolls in the same way as an item that was just inserted.
         */
        void jumpToEdge(Direction direction, bool forceLongJump=true, Qt::KeyboardModifiers modifiers={});

        /**
         * @brief Get the first visible item in the viewport.
         * @return First visible item or nullptr if the view is empty.
         */
        const ItemT* firstViewportItem() const noexcept;

        /**
         * @brief Get the lastvisible item in the viewport.
         * @return Last visible item or nullptr if the view is empty.
         */
        const ItemT* lastViewportItem() const noexcept;

        /**
         * @brief Get orientation of the view.
         * @return Query result.
         */
        Qt::Orientation orientation() const noexcept;

        /**
         * @brief Set orientation of the view.
         * @param orientation Value to set.
         */
        void setOrientation(Qt::Orientation orientation);

        /**
         * @brief Check if view is of horizontal orientation.
         * @return Query result.
         */
        bool isHorizontal() const noexcept
        {
            return orientation()==Qt::Horizontal;
        }

        /**
         * @brief Check if view is of vertical orientation.
         * @return Query result.
         */
        bool isVertical() const noexcept
        {
            return orientation()==Qt::Vertical;
        }

        /**
         * @brief Set flyweight mode enabled (default).
         * @param enable Mode to set.
         *
         * If flyweight mode is disabled then the view keeps all loaded items "as is" and dynamical items requesting/removing is disabled.
         */
        void setFlyweightEnabled(bool enable) noexcept;

        /**
         * @brief Check if flyweight mode is enabled.
         * @return Query result.
         */
        bool isFlyweightEnabled() const noexcept;

        /**
         * @brief Set stick mode.
         * @param mode Direction for sticking. If Direction::NONE then sticking is disabled.
         *
         * Sticking means that after items inserting or removing the viewport will be automatically scrolled to the first/last item loaded to the view.
         * Note that automatic scrolling is invoked only if the view was already scrolled to the corresponding edge before updating.
         */
        void setStickMode(Direction mode) noexcept;

        /**
         * @brief Get stick mode.
         * @return Query mode.
         */
        Direction stickMode() const noexcept;

        /**
         * @brief Scroll the viewport by delta pixels.
         * @param delta Pixels to scroll by.
         */
        void scroll(int delta);

        /**
         * @brief Set number of pixels to scroll by as single scrolling step when arrow keys are pressed by user.
         * @param value Value to set.
         */
        void setSingleScrollStep(size_t value) noexcept;

        /**
         * @brief Get single scrolling step.
         * @return Query result.
         *
         * See elso setSingleScrollStep().
         */
        size_t singleScrollStep() const noexcept;

        /**
         * @brief Set minimal number of pixels to scroll by as page scrolling step when PgUp/PgDown keys are pressed by user.
         * @param value Value to set.
         *
         * Actual page scrolling step is calculated dynamically depending on size of the view and item widgets.
         */
        void setMinPageScrollStep(size_t value) noexcept;

        /**
         * @brief Get page scrolling step.
         * @return Query value.
         *
         * See also setMinPageScrollStep().
         */
        size_t minPageScrollStep() const noexcept;

        /**
         * @brief Get actual page scroll step.
         * @return Query value.
         *
         * See also setMinPageScrollStep().
         */
        size_t pageScrollStep() const noexcept;

        /**
         * @brief Set maximal item's sorting value.
         * @param value Value to set.
         *
         * Item's sorting value ItemT::sortValue() is used for automatical items sorting after inserting to the view.
         * For correct sorting the min and max sorting values must be set before populating the view with items.
         */
        void setMaxSortValue(const typename ItemT::SortValueType& value) noexcept;

        /**
         * @brief Get maximal item's sorting value.
         * @return Query result.
         *
         * See also setMaxSortValue().
         */
        typename ItemT::SortValueType maxSortValue() const noexcept;

        /**
         * @brief Set minimal item's sorting value.
         * @param value Value to set.
         *
         * See also setMaxSortValue().
         */
        void setMinSortValue(const typename ItemT::SortValueType& value) noexcept;

        /**
         * @brief Get minimal item's sorting value.
         * @return Query result.
         *
         * See also setMaxSortValue().
         */
        typename ItemT::SortValueType minSortValue() const noexcept;

        /**
         * @brief Check if the loaded window already reaches the true beginning of the data.
         * @return True if the min sorting value was set by the owner and the first item is not
         *  past it, i.e. no prefetch to the HOME side can bring more items.
         *
         * Same predicate that stops the scroll-driven prefetch and lets jumpToEdge(HOME) scroll
         * locally. False for an empty list.
         *
         * See also setMinSortValue().
         */
        bool isBeginLoaded() const noexcept;

        /**
         * @brief Check if the loaded window already reaches the true end of the data.
         * @return True if the max sorting value was set by the owner and the last item is not
         *  before it, i.e. no prefetch to the END side can bring more items.
         *
         * Mirror of isBeginLoaded(); the same predicate that stops the scroll-driven prefetch and
         * lets jumpToEdge(END) scroll locally. False for an empty list.
         *
         * See also setMaxSortValue().
         */
        bool isEndLoaded() const noexcept;

        /**
         * @brief Forget the max sorting value, so that the end of the loaded window is open again.
         *
         * After this isEndLoaded() is false, the scroll-driven prefetch may fetch after the last
         * item, and jumpToEdge(END) asks the owner for items instead of scrolling locally. For an
         * owner that pinned the max too early, e.g. from a load snapshot taken before newer items
         * arrived.
         *
         * See also setMaxSortValue().
         */
        void resetMaxSortValue() noexcept;

        /**
         * @brief Check if the max sorting value is set.
         * @return True after setMaxSortValue() (or an insert that raised it), false after clear()
         *  or resetMaxSortValue(). While it is false, maxSortValue() returns a stale value.
         */
        bool hasMaxSortValue() const noexcept;

        /**
         * @brief Check the structure of the list.
         * @return False if some items are indexed but not drawn: part of the linked list is
         *  unreachable from its head, or the list widget is smaller than its own size hint.
         *
         * O(n) in the number of loaded items, no output. A view that fails this should be
         * reloaded rather than scrolled locally.
         */
        bool isStructurallyConsistent() const;

        /**
         * @brief Get vertical scrollbar.
         * @return Query result.
         */
        QScrollBar* verticalScrollBar() const noexcept;

        /**
         * @brief Get horizontal scrollbar.
         * @return Query result.
         */
        QScrollBar* horizontalScrollBar() const noexcept;

        /**
         * @brief Set policy for horizontal scrollbar.
         * @param policy Value to set.
         *
         * Qt::ScrollBarAlwaysOff also stops the list from growing wider than the viewport in a
         * vertical list (taller, for a horizontal one and setVerticalScrollBarPolicy()): items are
         * laid out at the viewport's width and must fit it, instead of the list widening to the
         * widest item's size hint and leaving the far edge of every row outside the viewport.
         */
        void setHorizontalScrollBarPolicy(Qt::ScrollBarPolicy policy);

        /**
         * @brief Get policy for horizontal scrollbar.
         * @return Query result.
         */
        Qt::ScrollBarPolicy horizontalScrollBarPolicy() const noexcept;

        /**
         * @brief Set policy for vertical scrollbar.
         * @param policy Value to set.
         *
         * See setHorizontalScrollBarPolicy() for what Qt::ScrollBarAlwaysOff implies for sizing.
         */
        void setVerticalScrollBarPolicy(Qt::ScrollBarPolicy policy);

        /**
         * @brief Get policy for vertical scrollbar.
         * @return Query result.
         */
        Qt::ScrollBarPolicy verticalScrollBarPolicy() const noexcept;

        /**
         * @brief Enable or disable auto-hiding of the scrollbar handles (enabled by default).
         * @param enable Mode to set.
         *
         * When enabled, a scrollbar that is needed (content overflows) still keeps its place in
         * the layout, but its handle is drawn fully transparent unless the mouse is over the
         * view or the user just scrolled (wheel, keys, dragging the handle, or clicking the jump-
         * edge control) -- in which case it fades to opaque and, once the mouse leaves and
         * scrolling stops, fades back out. Programmatic scrolling (e.g. scrollToItem(),
         * scrollToEdge(), sticking to an edge on new items) does not trigger the fade-in, same as
         * it does not trigger setUserScrolledCb()'s callback.
         */
        void setScrollBarsAutoHide(bool enable);

        /**
         * @brief Check if auto-hiding of the scrollbar handles is enabled.
         * @return Query result.
         */
        bool isScrollBarsAutoHide() const;

        /**
         * @brief Get viewport size.
         * @return Query value.
         */
        QSize viewportSize() const noexcept;

        /**
         * @brief Get the viewport frame that hosts the scrolling content.
         *
         * Useful as a parent for overlay widgets that must be positioned over the actually
         * visible/scrolling area rather than over the whole FlyweightListView (which may include
         * scrollbars and padding).
         *
         * @return Viewport frame.
         */
        QFrame* viewportFrame() const noexcept;

        /**
         * @brief Get the widget that item widgets are parented to once inserted into the list.
         *
         * Item widgets are NOT children of the FlyweightListView itself nor of \ref viewportFrame()
         * -- they end up as children of the inner LinkedListView. Item builders should create
         * their widgets with this as parent: otherwise insertion has to reparent every widget,
         * and with an app-wide stylesheet in effect each reparent triggers
         * QWidgetPrivate::inheritStyle(), which unpolishes and re-polishes the whole descendant
         * subtree against the QSS. Building under the final parent also means any polish the
         * builder performs itself (e.g. ensurePolished() before measuring a size hint) resolves
         * QSS rules against the ancestor chain the widget will actually live in.
         *
         * @return Parent widget for item widgets.
         */
        QWidget* itemsParentWidget() const noexcept;

        void resetCallbacks();

        void setSortOrder(Order order) noexcept;
        Order sortOrder() const noexcept;

        void setPrefetchScreensCount(double value);
        double prefetchScreensCount() const noexcept;

        void setPrefetchThresholdRatio(double value);
        double prefetchThresholdRatio() const noexcept;

        void setPrefetchItemCount(size_t value);
        void resetPrefetchItemCount();
        size_t prefetchItemCount() const noexcept;
        size_t prefetchItemCountAuto() noexcept;
        size_t prefetchItemCountEffective() noexcept;

        void setJumpEdgeControlEnabled(bool value);
        bool isJumpEdgeControlEnabled() const;

        void setJumpEdgeInvisibleItemCount(size_t value);
        size_t jumpEdgeInvisibleItemCount() const;

        /**
         * @brief Set the hidden-height (in pixels) past the edge that alone is enough to show
         * the JumpEdge control, regardless of how few items that height happens to be.
         * @param value Threshold in pixels.
         *
         * Complements jumpEdgeInvisibleItemCount(): the control shows once EITHER threshold is
         * met. Without this, a single message taller than the viewport never shows the control,
         * since it only ever counts as one item no matter how many screenfuls of it are hidden.
         */
        void setJumpEdgeInvisibleSize(int value);
        void resetJumpEdgeInvisibleSize();
        int jumpEdgeInvisibleSize() const;
        int jumpEdgeInvisibleSizeAuto() const;
        int jumpEdgeInvisibleSizeEffective() const;

        void updateJumpEdgeVisibility();

        /**
         * @brief Set interceptor invoked when the user clicks the JumpEdge control.
         * @param cb Interceptor; when it returns true the click is considered handled and the
         * built-in jump to the edge is skipped. Pass an empty function to remove it.
         *
         * Only the control's own click goes through this: the Home/End keys and programmatic
         * jumpToEdge() calls are unaffected.
         */
        void setJumpEdgeClickInterceptor(JumpEdgeClickInterceptor cb);

        /**
         * @brief Keep the JumpEdge control visible regardless of the invisible-items/size
         * thresholds, e.g. while its click is intercepted to mean something other than "jump to
         * the edge". Has no effect while the control is disabled by setJumpEdgeControlEnabled().
         */
        void setJumpEdgeForceVisible(bool value);
        bool isJumpEdgeForceVisible() const;

        JumpEdge* jumpEdgeControl() const;

        bool eachItem(EachItemHandler handler);
        bool rEachItem(EachItemHandler handler);

        void setItemsAlignment(FlyweightListViewAlignment value) noexcept;
        FlyweightListViewAlignment itemsAlignment() const noexcept;

        void setVerticalScrollBarPlaceHolder(bool enable);
        bool isVerticalScrollBarPlaceHolder() const;

    protected:

        void resizeEvent(QResizeEvent *event) override;
        void showEvent(QShowEvent *event) override;
        void hideEvent(QHideEvent *event) override;
        void keyPressEvent(QKeyEvent* event) override;
        void wheelEvent(QWheelEvent *event) override;

        bool eventFilter(QObject *watched, QEvent *event) override;

    private:

        std::unique_ptr<detail::FlyweightListView_p<ItemT,OrderComparer,IdComparer>> pimpl;
};

/**
 * @brief Widget containing FlyweightListView.
 */
template <typename ItemT, typename BaseT=QFrame, typename OrderComparer=ComparerWithOrder, typename IdComparer=ComparerWithOrder>
class WithFlyweightListView : public BaseT
{
    public:

        using ListView=FlyweightListView<ItemT,OrderComparer,IdComparer>;

        using BaseT::BaseT;

        ListView* listView() const noexcept
        {
            return m_listView;
        }

        void reload()
        {
            doReload();
        }

    protected:

        void setListView(ListView* listView) noexcept
        {
            m_listView=listView;
        }

        virtual void doReload()=0;

    private:

        ListView* m_listView=nullptr;
};

UISE_DESKTOP_NAMESPACE_END

#endif // UISE_DESKTOP_FLYWEIGHTLISTVIEW_HPP
